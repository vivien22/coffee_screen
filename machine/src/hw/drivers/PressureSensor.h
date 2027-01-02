/*
  PressureSensor: the pressure transducer on PIN_PRESSURE (between the pump and the boiler), in bar.

  The readings are taken by a timer interrupt (platform/Platform.h, platformPressure*): every 20 ms (one period of the mains) the
  average of 20 readings makes one WINDOW (on the XIAO ESP32-S3: a task, 8 readings, see xiao_s3/PressureWindows.h). update() takes the windows that came since the last pass, in order, and for each:
    - converts it: ratio of the 5 V -> bar, with the zero (the ratio at 0 bar: nominal 0.5 V, later measured by the calibration)
    - checks it: a window out of 0.2..4.8 V is a fault (unplugged, cut, short); PRESSURE_FAULT_WINDOWS in a row = faulty, the
      pressure reads 0 until good windows come back (then the filter starts again)
    - filters it (drivers/PressureFilter.h, a two-state Kalman filter): bar() and rate()
  Each window has the same length (the timer is exact), so the filter always works with dt = 20 ms, even after a slow pass.

  It knows nothing about the pump: what to do with the pressure is decided elsewhere. Tested on the host (test_pressure_sensor),
  through addWindow().
*/

#pragma once
#include <Arduino.h>
#include "PressureFilter.h"
#include "../../common/config/Config.h"

class PressureSensor {
  public:
    PressureSensor();

    // Starts the timer that reads the ADC (false: PRESSURE_SENSOR is off in Config.h, or no timer free: nothing will be read, the
    // pressure stays 0)
    bool begin();

    // Call on every loop pass: takes the windows read since the last pass (returns how many)
    uint8_t update();

    // One window: the average reading as a ratio of the 5 V (0..1), dtSeconds after the previous one. update() calls it; public
    // for the test.
    void addWindow(float ratio, float dtSeconds);

    // The ratio of the 5 V at 0 bar (PRESSURE_ZERO_RATIO until a calibration gives the real one). The pressure is not valid until the
    // next window: the filtered one was made with the old zero.
    void setZeroRatio(float ratio);
    float zeroRatio() const { return zeroRatio_; }

    float bar() const { return faulty_ ? 0.0f : filter_.pressure(); }   // filtered
    float rate() const { return faulty_ ? 0.0f : filter_.rate(); }      // bar/s, filtered
    float windowBar() const { return faulty_ ? 0.0f : windowBar_; }     // the last window, not filtered (20 ms average)
    float ratio() const { return ratio_; }                               // the last window, as a ratio of the 5 V (read by the tests only)

    bool present() const { return started_; }   // the timer runs
    bool faulty() const { return faulty_; }     // out of range now (see above) (read by the tests only)
    // The pressure can be trusted: read, not faulty, and filtered since the last good window (what the regulation of the pump and the
    // pressure targets of the profiles need)
    bool valid() const { return started_ && !faulty_ && filtered_; }
    // It was good since the start, and is faulty now
    bool lost() const { return faulty_ && wasGood_; }
    // It is fitted (PRESSURE_SENSOR) and is known to have given nothing good since the start: a fault before the first good window, or nothing to
    // read it with. False until that is known (PRESSURE_FAULT_WINDOWS windows), and for good after one good window: a later fault is lost().
    bool neverGood() const { return !wasGood_ && (faulty_ || unread_); }
    // Either of them: no pressure to trust now, and that is known (not the moment before the first verdict, nor after a new zero)
    bool gone() const { return lost() || neverGood(); }

    // PRESSURE_MAX_WINDOWS windows in a row at or over PRESSURE_MAX_BAR (never while faulty): the machine stops the pump for good
    bool overLimit() const { return overWindows_ >= PRESSURE_MAX_WINDOWS; }
    // PRESSURE_MAX_WINDOWS windows in a row over the top of the range (PRESSURE_FAULT_HIGH_RATIO, about 12.9 bar): a short to the 5 V
    // OR a pressure beyond what the transducer can read. The sensor cannot tell them apart: the machine treats it as an overpressure
    // while the pump runs (a pressure that jumped over the range in less than PRESSURE_MAX_WINDOWS windows), as a fault otherwise.
    bool saturated() const { return highWindows_ >= PRESSURE_MAX_WINDOWS; }
    float peakBar() const { return peakBar_; }   // the highest window since the start (the line b prints it; this accessor is read by the tests only)
    uint32_t windows() const { return windows_; }

    // One line for the console (command b), then starts the min / max again:
    // "PRESSURE 9.12 bar | rate 0.4 bar/s | window 9.05 bar (0.7032 = 3.516 V) | min 8.80 max 9.31 bar | zero 0.1000 |
    //  windows 1234 lost 0 | faults 0 now no"
    void takeStatus(char *text, size_t size);

  private:
    float toBar(float ratio) const;

    PressureFilter filter_;
    bool wasGood_ = false;      // a good window came since the start
    bool started_ = false;
    bool unread_ = false;       // fitted, but begin() could not start its readings: no window will ever say it
    float zeroRatio_;

    float ratio_ = 0.0f;
    float windowBar_ = 0.0f;
    uint8_t outOfRange_ = 0;     // windows out of range in a row
    uint8_t overWindows_ = 0;    // windows at or over PRESSURE_MAX_BAR in a row
    uint8_t highWindows_ = 0;    // windows over PRESSURE_FAULT_HIGH_RATIO in a row
    float peakBar_ = 0.0f;
    bool faulty_ = false;
    bool filtered_ = false;      // a good window went through the filter since the start, the last fault or the last zero

    uint32_t windows_ = 0;
    uint16_t faults_ = 0;        // times it became faulty (since the start)
    float minBar_ = 0.0f, maxBar_ = 0.0f;   // of the windows since the last takeStatus()
    bool minMaxSet_ = false;
};
