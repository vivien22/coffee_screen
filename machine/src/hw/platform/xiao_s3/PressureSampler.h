/*
  PressureSampler: what is done with the ADC (ADS1115) in one slot of the task of the bus (BusSchedule.h). Every slot is accounted for
  (PressureWindows.h): the ones that went by without the task, or whose reading failed or was not taken, are readings that failed.

  THE ADC CONVERTS ALL THE TIME (continuous mode, 860 readings per second), on the pressure, and a slot reads its last result. Single conversions, one
  ordered per slot, would put the readings at exact times, but the module of the carrier takes 6.6 ms for one (measured 2027-01-02) where a chip of TI
  takes 1.2. Converting all the time it gives a new value every 1.17 to 1.30 ms, and a genuine chip every 1.06 to 1.29: less than a slot, so no value is read twice.
  The price: the age of a value goes from 0 to one conversion, so a few % of the ripple of the pump stay in a window (test/test_xiao_pressure.cpp: ripple()).

  THE EXCURSION: the 5 V rail is on another input (A1). Twice a second the ADC goes there and comes back, across two windows:

    place    4                      5   6   7                     0   1   2
    bus      write "A1", read A0    -   -   read A1, write "A0"   -   -   read A0
    reading  good                   lost    lost                  lost    good

  3 readings are lost in the first window, 2 in the second: both stay good (READINGS_MIN), and the second can lose one more. After a change of input the
  module goes on giving the OLD one for 5.5 ms (its filter spans 4 conversions; a chip of TI: 2.6 ms at most), then the new one, never a mixture: SETTLE_US.
  It is a time and not a number of slots: it holds when a slot is late or missed.

  WHAT IS WRITTEN is the input, when it changes, and the configuration of a chip that lost it. Never "to be safe": it is not known whether the module starts its
  4 conversions again. It is read back instead, once per window.

  What shows an ADC that lies:
    - the configuration read back: it restarted (it then waits for an order that never comes, and gives 0). Read at once after a reading that is too low;
    - a reading too low for a transducer that is there (PressureWindows::tooLow()) is a reading that failed: never an average with the 0 of a restart;
    - SAME_MAX readings that are equal: suspect, an excursion is made at once. A quiet chip may do it at rest: the excursion then finds nothing wrong;
    - the excursion: an ADC that converts no more, or whose input does not change, gives the pressure where the rail is expected, out of its range;
    - back on the pressure, a value at the top of the range may be the rail still, on a chip slower than SETTLE_US. It is held back: dropped if a pressure follows,
      counted in its place after GUARD_READINGS of them, so that a real pressure over the range is not seen later.

  Adc is the hardware (I2cTask.cpp) or its model (test/test_xiao_pressure.cpp):
    bool select(PressureWindows::Channel)               the whole configuration written, with this input
    bool configured(PressureWindows::Channel, bool &)   false: no answer; the bool: the configuration is the one select() wrote
    bool read(int16_t &)                                the last result
    uint64_t nowUs()
    void window(const PressureWindow &)                 a window is finished
*/

#pragma once
#include "BusSchedule.h"
#include "PressureWindows.h"

template <class Adc>
class PressureSampler {
  public:
    static const uint32_t MISSED_MAX = 5 * PressureWindows::READINGS;   // 5 windows: enough for a fault, whatever the time without the task
    static const uint32_t SETTLE_US = 6200;              // from the end of a change of input to the read: 5.5 ms measured, and 0.3 ms more in the read itself
    static const uint8_t CHECK_PLACE = 3;                // the configuration is read back there: on the pressure in every window
    static const uint8_t EXCURSION_PLACE = 4;            // the last place that leaves READINGS_MIN readings before it, itself included
    static const uint8_t SAME_MAX = 8;                   // equal readings in a row
    static const uint32_t SUSPECT_PERIOD_US = 200000;    // between two excursions for that reason
    static const uint8_t GUARD_READINGS = 3;             // 7.5 ms more than SETTLE_US

    explicit PressureSampler(Adc &adc) : adc_(adc) {}

    void slot(const BusSchedule::Slot &slot) {
      const uint32_t missed = slot.missed < MISSED_MAX ? slot.missed : MISSED_MAX;
      for (uint32_t i = 0; i < missed; i++) {
        lost();
      }
      if (!slot.onTime) {
        lost();
        return;
      }

      // ONE transaction that fails at most in a slot: two that time out would take two slots
      switch (state_) {
        case NOT_CONFIGURED: configure();    break;
        case ON_PRESSURE:    readPressure(); break;
        case TO_RAIL:
          if (settled()) readRail(); else lost();
          break;
        case TO_PRESSURE:
          if (settled()) backOnPressure(); else lost();
          break;
      }
    }

  private:
    enum State : uint8_t {
      NOT_CONFIGURED,   // at the start, after a write that failed (which input it has is not known), or a chip that restarted
      ON_PRESSURE,
      TO_RAIL,          // the input was changed at changedAt_: what is read until SETTLE_US is the one before
      TO_PRESSURE
    };

    bool settled() { return adc_.nowUs() - changedAt_ >= SETTLE_US; }

    bool goTo(PressureWindows::Channel channel) {
      const bool written = adc_.select(channel);
      changedAt_ = adc_.nowUs();
      state_ = !written ? NOT_CONFIGURED : channel == PressureWindows::CHANNEL_RAIL ? TO_RAIL : TO_PRESSURE;
      return written;
    }

    // Nothing is known without the rail: it comes first when it is missing
    void configure() {
      railTries_ = 0;
      suspect_ = false;
      goTo(windows_.railGood() ? PressureWindows::CHANNEL_PRESSURE : PressureWindows::CHANNEL_RAIL);
      lost();
    }

    bool lostItsConfiguration(PressureWindows::Channel channel) {
      bool same = false;
      return adc_.configured(channel, same) && !same;
    }

    void readPressure() {
      // The input is changed first: the result of the conversion before is still there, and the excursion has the whole time of its slots
      const bool leaving = windows_.place() == EXCURSION_PLACE && excursionDue();
      if (leaving && !goTo(PressureWindows::CHANNEL_RAIL)) {
        lost();
        return;
      }

      int16_t raw = 0;
      if (!adc_.read(raw)) {
        lost();
        return;
      }
      const bool low = PressureWindows::tooLow(raw);
      const bool check = !leaving && (windows_.place() == CHECK_PLACE || (low && !wasLow_));
      wasLow_ = low;
      if (check && lostItsConfiguration(PressureWindows::CHANNEL_PRESSURE)) {
        state_ = NOT_CONFIGURED;   // written in the next slot: three transactions are too long for one
        lost();
        return;
      }
      if (low) {
        lost();
        return;
      }
      same_ = raw != last_ ? 1 : same_ < SAME_MAX ? same_ + 1 : SAME_MAX;
      last_ = raw;

      if (guard_ > 0 && windows_.overRange(raw)) {
        guard_--;
        if (guard_ > 0) {
          hold(raw);
          return;
        }
        windows_.accept(held_);   // it does not go away: it is the pressure
      }
      guard_ = 0;
      held_ = 0;
      add(true, raw);
    }

    void backOnPressure() {
      state_ = ON_PRESSURE;
      guard_ = GUARD_READINGS;
      held_ = 0;
      same_ = 0;
      readPressure();
    }

    // Put off while this window has lost a reading (it would not have READINGS_MIN), but not for long, nor when there is nothing to lose
    bool excursionDue() {
      suspect_ = same_ >= SAME_MAX && adc_.nowUs() - suspectedAt_ >= SUSPECT_PERIOD_US;
      if (!suspect_ && !windows_.railDue()) {
        return false;
      }
      if (windows_.goodSoFar() < EXCURSION_PLACE && !windows_.railUrgent()) {
        return false;
      }
      suspectedAt_ = suspect_ ? adc_.nowUs() : suspectedAt_;
      railTries_ = 0;
      return true;
    }

    // What is not the rail is asked once more in the next slot: a chip slower than SETTLE_US still gives the pressure. Not when it was suspect.
    void readRail() {
      int16_t raw = 0;
      const bool good = adc_.read(raw);
      const bool isRail = good && PressureWindows::inRailRange(raw);
      railTries_++;
      if (!isRail) {
        if (good && lostItsConfiguration(PressureWindows::CHANNEL_RAIL)) {
          state_ = NOT_CONFIGURED;   // it restarted: nothing is known of the rail
          lost();
          return;
        }
        if (railTries_ < 2 && !(good && suspect_)) {
          lost();
          return;
        }
      }
      windows_.addRail(good, raw);
      if (isRail) {
        goTo(PressureWindows::CHANNEL_PRESSURE);
      } else {
        state_ = NOT_CONFIGURED;   // written in the next slot (this one is full): to the pressure, or to the rail again when it is out of its range
      }
      lost();
    }

    void lost() {
      held_ = 0;   // what was held is no longer just before the next one
      add(false, 0);
    }

    // Lost for now: kept for accept()
    void hold(int16_t raw) {
      held_++;
      add(false, raw);
    }

    void add(bool good, int16_t raw) {
      PressureWindow window;
      if (windows_.add(good, raw, window)) {
        adc_.window(window);
      }
    }

    Adc &adc_;
    PressureWindows windows_;
    State state_ = NOT_CONFIGURED;
    uint64_t changedAt_ = 0;
    uint8_t railTries_ = 0;       // reads of the rail in this excursion
    bool suspect_ = false;        // it was made because the readings were equal
    uint64_t suspectedAt_ = 0;

    int16_t last_ = 0;
    uint8_t same_ = 0;            // readings equal to last_ in a row, itself included
    bool wasLow_ = false;
    uint8_t guard_ = 0;           // readings left to look at after the way back...
    uint8_t held_ = 0;            // ...and those at the top of the range, just before this one
};
