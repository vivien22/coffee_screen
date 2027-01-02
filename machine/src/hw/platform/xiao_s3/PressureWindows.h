/*
  PressureWindows: from the readings of the ADS1115 (PressureSampler.h) to the windows of Platform.h: the ratio of the pressure (A0) to the 5 V rail
  (A1), each behind a divider (10 k / 12 k). Two dividers that differ multiply the ratio: "c zero" corrects 0 bar only, not that gain. So the
  resistors of the carrier were measured: R33_OHMS to R36_OHMS below.

  A window is 8 readings, one every 2.5 ms: one period of the mains, so that the ripple of the pump cancels out, but for what the clock of the ADC lets
  through (PressureSampler.h).

  A READING THAT IS LOST (the ADC was on the rail, a slot was missed, it failed) is replaced: a window comes every 20 ms without a hole, which the filter
  counts on (its dt is a constant) and the overpressure too (5 windows = 100 ms). It takes the value of the same place in the window before, 20 ms = one
  period earlier: the same point of the ripple, which still cancels out. To it is added what the pressure has moved by in 20 ms: the mean of the
  differences at the places read in both windows (without that, a ramp of 20 bar/s would be 0.15 bar wrong). Never twice in a row at the same place, and at least
  READINGS_MIN of the 8 must be of this window.

  THE RAIL is read every 500 ms. Its last RAIL_MEAN values are averaged: 2 s. A rail that has moved by 1 % since is 0.1 bar at 9 bar.

  A WINDOW COMES OUT EVERY 8 READINGS, GOOD OR NOT. What cannot be trusted (the ADC does not answer, the rail is out of 4.5 to 5.5 V or has not been read for
  1 s) has a ratio of 0, which PressureSensor counts as a fault.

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
    static const uint8_t RAIL_PERIOD_WINDOWS = 25;  // 500 ms
    static const uint8_t RAIL_URGENT_WINDOWS = 30;  // it was put off for 100 ms: read whatever it costs
    static const uint8_t RAIL_OLD_WINDOWS = 50;     // 1 s: it is not known any more
    static const uint8_t RAIL_MISSED_MAX = 3;       // times it could not be read in a row: the same
    static const uint8_t RAIL_MEAN = 4;

    uint8_t place() const { return place_; }        // of the next reading, 0 to 7
    uint8_t goodSoFar() const {                     // the readings of this window that are not lost
      uint8_t count = 0;
      for (uint8_t i = 0; i < place_; i++) {
        count += good_[i];
      }
      return count;
    }

    bool railGood() const { return railGood_; }
    bool railDue() const { return !railGood_ || railMissed_ > 0 || windowsSinceRail_ >= RAIL_PERIOD_WINDOWS; }
    bool railUrgent() const { return !railGood_ || windowsSinceRail_ >= RAIL_URGENT_WINDOWS; }

    // Less than the transducer ever gives (10 % of the rail): unplugged, or the 0 of an ADC that has restarted
    static bool tooLow(int16_t raw) { return raw < PRESSURE_LOW_COUNTS; }
    static bool inRailRange(int16_t raw) { return raw >= RAIL_MIN_COUNTS && raw <= RAIL_MAX_COUNTS; }
    // More than the transducer ever gives: a short, a pressure beyond its range... or the rail. Not known without the rail: false
    bool overRange(int16_t raw) const { return railCount_ > 0 && raw * ratioOfOneCount() > PRESSURE_FAULT_HIGH_RATIO; }

    // The next reading of the pressure (good false: it is lost; raw is then only kept for accept()). True: it ends a window.
    bool add(bool good, int16_t raw, PressureWindow &window) {
      now_[place_] = raw;
      good_[place_] = good;
      place_++;
      if (place_ < READINGS) {
        return false;
      }

      window.count = PRESSURE_WINDOW_SAMPLES;   // as many as on the R4: whoever takes it only divides one by the other
      window.sum = (uint32_t)(ratio() * PRESSURE_ADC_FULL * PRESSURE_WINDOW_SAMPLES + 0.5f);

      place_ = 0;
      for (uint8_t i = 0; i < READINGS; i++) {
        before_[i] = now_[i];
        beforeGood_[i] = good_[i];
      }
      windowsSinceRail_ = windowsSinceRail_ < 255 ? windowsSinceRail_ + 1 : windowsSinceRail_;
      railGood_ = railGood_ && windowsSinceRail_ < RAIL_OLD_WINDOWS;
      return true;
    }

    // The last readings given as lost were good after all (those of this window: one that is finished is gone)
    void accept(uint8_t count) {
      for (uint8_t i = 1; i <= count && i <= place_; i++) {
        good_[place_ - i] = true;
      }
    }

    // One reading of the rail (good false: the ADC did not answer)
    void addRail(bool good, int16_t raw) {
      if (!good) {
        railMissed_ = railMissed_ < 255 ? railMissed_ + 1 : railMissed_;
        railGood_ = railGood_ && railMissed_ < RAIL_MISSED_MAX;
        return;
      }
      railMissed_ = 0;
      windowsSinceRail_ = 0;
      const bool inRange = inRailRange(raw);
      if (!inRange || !railGood_) {
        railCount_ = 0;   // the mean starts again with what comes after the fault
      }
      railGood_ = inRange;
      if (inRange) {
        rails_[railNext_] = raw;
        railNext_ = (railNext_ + 1) % RAIL_MEAN;
        railCount_ = railCount_ < RAIL_MEAN ? railCount_ + 1 : RAIL_MEAN;
      }
    }

  private:
    // Measured with a multimeter on the carrier, before they were soldered (esp32_coffee_screen: hardware/board/test/src/board_config.h)
    static constexpr float R33_OHMS = 9980.0f, R34_OHMS = 12000.0f;   // the pressure: in series, to GND
    static constexpr float R35_OHMS = 9970.0f, R36_OHMS = 12000.0f;   // the 5 V rail: the same
    static constexpr float PIN_VOLTS_PER_SENSOR_VOLT = R34_OHMS / (R33_OHMS + R34_OHMS);
    static constexpr float PIN_VOLTS_PER_RAIL_VOLT = R36_OHMS / (R35_OHMS + R36_OHMS);
    static constexpr float COUNTS_PER_VOLT = 32768.0f / 4.096f;
    static constexpr float RAIL_MIN_COUNTS = 4.5f * PIN_VOLTS_PER_RAIL_VOLT * COUNTS_PER_VOLT;
    static constexpr float RAIL_MAX_COUNTS = 5.5f * PIN_VOLTS_PER_RAIL_VOLT * COUNTS_PER_VOLT;
    static constexpr float PRESSURE_LOW_COUNTS = PRESSURE_FAULT_LOW_RATIO * 5.0f * PIN_VOLTS_PER_SENSOR_VOLT * COUNTS_PER_VOLT;

    static const uint8_t PAIRS_MIN = 2;   // places read in both windows, to know what the pressure has moved by

    float railMean() const {
      int32_t sum = 0;
      for (uint8_t i = 1; i <= railCount_; i++) {
        sum += rails_[(railNext_ + RAIL_MEAN - i) % RAIL_MEAN];
      }
      return (float)sum / railCount_;
    }

    float ratioOfOneCount() const { return PIN_VOLTS_PER_RAIL_VOLT / PIN_VOLTS_PER_SENSOR_VOLT / railMean(); }

    // Of the window that ends; 0 when it cannot be trusted
    float ratio() const {
      int32_t sum = 0, moved = 0;
      uint8_t read = 0, pairs = 0, replaced = 0;
      for (uint8_t i = 0; i < READINGS; i++) {
        if (good_[i]) {
          sum += now_[i];
          read++;
          if (beforeGood_[i]) {
            moved += now_[i] - before_[i];
            pairs++;
          }
        } else if (beforeGood_[i]) {
          sum += before_[i];
          replaced++;
        }
      }
      if (!railGood_ || read < READINGS_MIN) {
        return 0.0f;
      }

      const float change = pairs >= PAIRS_MIN ? (float)moved / pairs : 0.0f;
      const float mean = (sum + change * replaced) / (read + replaced);
      return mean > 0.0f ? mean * ratioOfOneCount() : 0.0f;
    }

    uint8_t place_ = 0;
    int16_t now_[READINGS] = {};      // the readings of this window...
    bool good_[READINGS] = {};        // ...those that are not lost
    int16_t before_[READINGS] = {};   // the same of the window before
    bool beforeGood_[READINGS] = {};

    int16_t rails_[RAIL_MEAN] = {};
    uint8_t railNext_ = 0;
    uint8_t railCount_ = 0;
    uint8_t railMissed_ = 0;
    uint8_t windowsSinceRail_ = 0;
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
