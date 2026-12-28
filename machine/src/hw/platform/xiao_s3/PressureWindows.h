/*
  PressureWindows: from the readings of the ADS1115 (I2cTask.cpp) to the windows of Platform.h: the ratio of the pressure (A0) to the 5 V rail (A1),
  each behind a divider (10 k / 12 k). Two dividers that differ multiply the ratio: "c zero" corrects 0 bar only, not that gain (1.8 % at most with
  resistors of 1 %: 0.16 bar at 9 bar). So the measured values of the resistors go in R33_OHMS to R36_OHMS below.

  A window is 8 readings, one every 2.5 ms: one period of the mains, so that the ripple of the pump cancels out.

  THE RAIL takes the place of ONE reading, not of a window: a window comes every 20 ms without a hole, which the filter counts on (its
  dt is a constant) and the overpressure too (5 windows = 100 ms). The reading it replaces is the one of the same place in the window before,
  20 ms = one period earlier: the same point of the ripple, which still cancels out. (Without it, 7 readings would leave 1/7 of the ripple, up to 14 %.)
  What is left is the change of the pressure in 20 ms, divided by 8: 0.05 bar at 20 bar/s, nothing when it is held. A reading that failed is
  replaced in the same way, but never twice in a row, and at least READINGS_MIN of the 8 must be of this window.
  Every 200 ms, and each time one place further: 8 readings of the rail, whose mean is used, then cover a whole period too.

  A WINDOW COMES OUT EVERY 8 READINGS, GOOD OR NOT. What cannot be trusted (the ADC does not answer, the rail is out of 4.5 to 5.5 V) has a ratio of 0,
  which PressureSensor counts as a fault. An ADC that answers but does not convert any more is seen too: the rail then reads as the pressure does.

  WindowSilence is the net under it: no window at all, because the task itself does not run. It is asked by the loop.

  Pure logic: test/test_xiao_pressure.cpp.
*/

#pragma once
#include <stdint.h>
#include "../../../common/config/Config.h"
#include "../Platform.h"

class PressureWindows {
  public:
    enum Channel : uint8_t { CHANNEL_PRESSURE, CHANNEL_RAIL };

    static const uint8_t READINGS = 8;              // in a window
    static const uint8_t READINGS_MIN = 5;          // of this very window, for it to be trusted
    static const uint8_t RAIL_PERIOD_WINDOWS = 10;  // 200 ms
    static const uint8_t RAIL_MISSED_MAX = 3;       // readings of the rail that failed in a row: it is not known any more

    // The channel of the next conversion, in the order of the slots: to be called once per slot, also for the slots that went by without one
    Channel nextChannel() {
      if (startPlace_ == 0) {
        railWanted_ = !railGood_ || railMissed_ > 0 || windowsSinceRail_ >= RAIL_PERIOD_WINDOWS;
        windowsSinceRail_ = railWanted_ ? 1 : windowsSinceRail_ + 1;
      }
      const bool rail = railWanted_ && startPlace_ == railPlace_;
      if (rail) {
        railWanted_ = false;
        railPlace_ = (railPlace_ + 1) % READINGS;
      }
      startPlace_ = (startPlace_ + 1) % READINGS;
      return rail ? CHANNEL_RAIL : CHANNEL_PRESSURE;
    }

    // The result of the oldest slot not given yet (good false: there is none). True: it ends a window.
    bool add(Channel channel, bool good, int16_t raw, PressureWindow &window) {
      if (channel == CHANNEL_RAIL) {
        addRail(good, raw);
      }
      if (channel == CHANNEL_PRESSURE && good) {
        sum_ += raw;
        used_++;
        ofThisWindow_++;
        before_[place_] = raw;
        beforeGood_[place_] = true;
      } else if (beforeGood_[place_]) {
        sum_ += before_[place_];
        used_++;
        beforeGood_[place_] = false;
      }

      place_++;
      if (place_ < READINGS) {
        return false;
      }
      window.count = PRESSURE_WINDOW_SAMPLES;   // as many as on the R4: whoever takes it only divides one by the other
      window.sum = (uint32_t)(ratio() * PRESSURE_ADC_FULL * PRESSURE_WINDOW_SAMPLES + 0.5f);
      place_ = 0;
      sum_ = 0;
      used_ = 0;
      ofThisWindow_ = 0;
      return true;
    }

  private:
    // TO MEASURE before they are soldered (carrier_spec.md, "ADS1115"): nominal values for now
    static constexpr float R33_OHMS = 10000.0f, R34_OHMS = 12000.0f;   // the pressure: in series, to GND
    static constexpr float R35_OHMS = 10000.0f, R36_OHMS = 12000.0f;   // the 5 V rail: the same
    static constexpr float PIN_VOLTS_PER_SENSOR_VOLT = R34_OHMS / (R33_OHMS + R34_OHMS);
    static constexpr float PIN_VOLTS_PER_RAIL_VOLT = R36_OHMS / (R35_OHMS + R36_OHMS);
    static constexpr float COUNTS_PER_VOLT = 32768.0f / 4.096f;
    static constexpr float RAIL_MIN_COUNTS = 4.5f * PIN_VOLTS_PER_RAIL_VOLT * COUNTS_PER_VOLT;
    static constexpr float RAIL_MAX_COUNTS = 5.5f * PIN_VOLTS_PER_RAIL_VOLT * COUNTS_PER_VOLT;

    void addRail(bool good, int16_t raw) {
      if (!good) {
        railMissed_ = railMissed_ < 255 ? railMissed_ + 1 : railMissed_;
        railGood_ = railGood_ && railMissed_ < RAIL_MISSED_MAX;
        return;
      }
      railMissed_ = 0;
      const bool inRange = raw >= RAIL_MIN_COUNTS && raw <= RAIL_MAX_COUNTS;
      if (!inRange || !railGood_) {
        railCount_ = 0;   // the mean starts again with what comes after the fault
      }
      railGood_ = inRange;
      if (inRange) {
        rails_[railNext_] = raw;
        railNext_ = (railNext_ + 1) % READINGS;
        railCount_ = railCount_ < READINGS ? railCount_ + 1 : READINGS;
      }
    }

    float railMean() const {
      int32_t sum = 0;
      for (uint8_t i = 1; i <= railCount_; i++) {
        sum += rails_[(railNext_ + READINGS - i) % READINGS];
      }
      return (float)sum / railCount_;
    }

    // Of the window that ends; 0 when it cannot be trusted
    float ratio() const {
      if (!railGood_ || ofThisWindow_ < READINGS_MIN || sum_ <= 0) {
        return 0.0f;
      }
      return (float)sum_ / used_ / railMean() * (PIN_VOLTS_PER_RAIL_VOLT / PIN_VOLTS_PER_SENSOR_VOLT);
    }

    uint8_t startPlace_ = 0;          // of the next conversion to start (it is one ahead of the results)
    uint8_t railPlace_ = 0;           // of the next reading of the rail
    bool railWanted_ = false;         // it is in this window
    uint8_t windowsSinceRail_ = 0;

    uint8_t place_ = 0;               // of the next result
    int32_t sum_ = 0;
    uint8_t used_ = 0;                // the readings in the sum...
    uint8_t ofThisWindow_ = 0;        // ...and of them, those that do not come from the window before
    int16_t before_[READINGS] = {};   // the last reading of each place...
    bool beforeGood_[READINGS] = {};  // ...and whether it is of the window before, not used to replace one yet

    int16_t rails_[READINGS] = {};
    uint8_t railNext_ = 0;
    uint8_t railCount_ = 0;
    uint8_t railMissed_ = 0;
    bool railGood_ = false;
};

// The task gives nothing any more (a call of the driver that does not come back, a task that is gone): a window that cannot be trusted is due every
// WINDOW_MS, from SILENCE_MS after the last one. The pressure is then a fault 120 ms after the last window (PRESSURE_FAULT_WINDOWS = 5).
class WindowSilence {
  public:
    static const uint32_t WINDOW_MS = PRESSURE_WINDOW_SAMPLES * 1000UL / PRESSURE_SAMPLE_HZ;
    static const uint32_t SILENCE_MS = 2 * WINDOW_MS;

    // Only when the queue is empty: a loop that was slow has windows that wait
    bool due(uint32_t now, uint32_t lastWindowAt) {
      if (lastWindowAt != lastWindowAt_) {
        lastWindowAt_ = lastWindowAt;
        given_ = 0;
      }
      if ((uint32_t)(now - lastWindowAt) < SILENCE_MS + given_ * WINDOW_MS) {
        return false;
      }
      given_++;
      return true;
    }

  private:
    uint32_t lastWindowAt_ = 0;
    uint32_t given_ = 0;
};
