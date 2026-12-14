/*
  PressureCalibration: the measurements that tune the pressure regulation on the machine (asked by the user 2026-12-06, the "wizard"),
  driven from the serial console (line "c <step>", answered by lines "CAL ..."). Plain logic, tested on the computer
  (test_pressure_calibration): the machine gives it the time, the pressure and the water counted by the In sensor, and applies the pump
  level and the valve it asks for.

  The steps (one at a time, each started by the user, the machine at rest; "filter" is the last, below):
    - zero   (in CoffeeMachine, no pump): the transducer reads 0 bar now -> its zero ratio, kept in the EEPROM.
    - opv    valve CLOSED (the grouphead is shut: the water can only go back through the OPV), pump at 100 %: the pressure where the OPV
             opens, and the flow through it. Stopped at PRESSURE_CAL_STOP_BAR: the overpressure safety would lock the machine until a reboot.
    - sweep  valve OPEN (the water through the grouphead: nothing in it gives the flow of each level, a blind basket or a test puck the
             pressure), the levels PRESSURE_CAL_SWEEP_FIRST..100 % by PRESSURE_CAL_SWEEP_STEP, each PRESSURE_CAL_HOLD_MS: the mean
             pressure and flow of the second half of each. Says where the pump starts to pump (PUMP_START_LEVEL is a guess).
    - step   valve OPEN, the pump stopped, then a jump to one level (default PRESSURE_CAL_STEP_LEVEL): the pressure in time gives a first
             order model with a dead time (two point method, 28 % and 63 % of the change), and from it the gains of a PI (SIMC rules,
             closed loop time = the dead time). They are printed, not applied: Config.h keeps PRESSURE_KP / PRESSURE_KI.
    - filter valve CLOSED like opv, the pump at one level (default PRESSURE_CAL_FILTER_LEVEL): every window of the transducer is kept raw and
             filtered for PRESSURE_CAL_FILTER_MS; the line gives the lag of the filter (the mean, over the levels of 1, 2, 3... bar, of how much later the
             filtered pressure reaches a level than the raw one), and on the end of the record the plateau, its slope (STILL RISING over
             1 bar/s: no plateau) and the noise of both (second differences: a ramp or a curve does not count as noise); a second line says when the flow of Out becomes significant (the OPV opens: at what
             pressure and when) and the flows In and Out on the end of the record (the OPV is at its plateau when Out catches In);
             then the windows themselves, every second one, raw then filtered, in hundredths of a bar (to tune the filter on the PC).
  Any of them stops on "c stop", a button, no water (no pulse of In for PRESSURE_CAL_NO_WATER_MS at a level where the pump pumps), a
  pressure that cannot be trusted, or its own end. The overpressure safety of the machine (PRESSURE_MAX_BAR) stays in force.
*/

#pragma once
#include <Arduino.h>
#include "../Config.h"

enum PressureCalibrationStep : uint8_t {
  PRESSURE_CAL_NONE = 0,
  PRESSURE_CAL_OPV,
  PRESSURE_CAL_SWEEP,
  PRESSURE_CAL_STEP,
  PRESSURE_CAL_FILTER
};

class PressureCalibration {
  public:
    // Starts a step (level: the level of the step, 0 = PRESSURE_CAL_STEP_LEVEL). inMl: the water counted by In now.
    void start(PressureCalibrationStep step, uint32_t now, float inMl, uint8_t level = 0);

    // Call on every pass while active(): bar / valid from the transducer, inMl the water counted by In since the start of the machine.
    // Only "c filter" needs the rest: rawBar = the last window of the transducer (not filtered), windows = how many came since the
    // start (a sample is taken at each new one), outMl = the water counted by Out.
    void update(uint32_t now, float bar, bool valid, float inMl, float rawBar = 0.0f, uint32_t windows = 0, float outMl = 0.0f);

    // Stops at once (the pump is stopped by the machine), with the reason in a line
    void abort(const char *why);

    bool active() const { return step_ != PRESSURE_CAL_NONE; }
    uint8_t pumpLevel() const { return active() ? level_ : 0; }
    bool valveOpen() const { return step_ != PRESSURE_CAL_OPV && step_ != PRESSURE_CAL_FILTER; }

    // The next line for the console, nullptr if none (one line is made at a time: the machine prints it on the same pass)
    const char *takeLine() {
      if (lineReady_) {
        lineReady_ = false;
        return line_;
      }
      if (line2Ready_) {   // a second line (c filter), taken on the next pass
        line2Ready_ = false;
        return line2_;
      }
      if (dumpLine_ < dumpLines_) {   // then the windows themselves (c filter), a few at a time
        return nextDumpLine();
      }
      return nullptr;
    }

    // The model of a step response and its PI (public for the test). One pressure (bar) every dt seconds from the jump, dDrive in % of the
    // drive (PressureControl). False if the change is too small to say anything.
    struct Model {
      float gain;       // bar per % of drive
      float deadTime;   // s
      float timeConstant;   // s
      float kp;         // % of drive per bar (the units of PRESSURE_KP)
      float ki;         // % of drive per bar and s (PRESSURE_KI)
    };
    static bool fitStep(const float *pressures, uint16_t count, float dt, float before, float after, float dDrive, Model &model);

  private:
    PressureCalibrationStep step_ = PRESSURE_CAL_NONE;
    uint8_t level_ = 0;
    uint8_t stepLevel_ = 0;      // the level of the jump of the step response
    uint32_t startedAt_ = 0;     // of the step, or of the level of the sweep
    uint32_t lastPulseAt_ = 0;   // the last time the water counted by In moved
    float lastInMl_ = 0.0f;

    // The mean of the second half of a level of the sweep (and the plateau of the OPV)
    float sumBar_ = 0.0f;
    float inAtHalf_ = 0.0f;
    uint32_t halfAt_ = 0;
    uint16_t samples_ = 0;
    uint8_t startLevel_ = 0;     // the first level of the sweep with water (0 = none yet)

    // The OPV: the highest pressure and when it was reached
    float peakBar_ = 0.0f;
    uint32_t peakAt_ = 0;

    // The step response: the pressure every PRESSURE_CAL_STEP_SAMPLE_MS, before (baseline) and after the jump
    static const uint16_t STEP_SAMPLES = PRESSURE_CAL_STEP_MS / PRESSURE_CAL_STEP_SAMPLE_MS;
    uint16_t stepCount_ = 0;
    uint32_t nextSampleAt_ = 0;
    float baseline_ = 0.0f;
    uint16_t baselineCount_ = 0;
    bool jumped_ = false;

    // The filter: every window (20 ms) of the transducer, raw and filtered, in hundredths of a bar; the water of In and Out every 5th one
    static const uint16_t DUMP_VALUES_PER_LINE = 16;
    static const uint16_t FILTER_SAMPLES = PRESSURE_CAL_FILTER_MS * PRESSURE_SAMPLE_HZ / 1000 / PRESSURE_WINDOW_SAMPLES;
    uint16_t filterCount_ = 0;
    uint32_t lastWindows_ = 0;
    float filterInStart_ = 0.0f, filterOutStart_ = 0.0f;

    // The records of the two steps that keep one. Only one step runs at a time, so they share their memory (asked by the user
    // 2026-12-14, to save RAM). start() of any step ends the dump of the filter record before it is written over.
    struct FilterRecord {
      int16_t raw[FILTER_SAMPLES];             // hundredths of a bar
      int16_t filtered[FILTER_SAMPLES];
      int16_t in[FILTER_SAMPLES / 5 + 1];      // hundredths of a ml since the start of the record
      int16_t out[FILTER_SAMPLES / 5 + 1];
    };
    union {
      FilterRecord filter_ = {};
      float stepBar_[STEP_SAMPLES];
    };

    char line_[160] = {};
    char line2_[160] = {};
    bool lineReady_ = false;
    bool line2Ready_ = false;
    uint16_t dumpLine_ = 0, dumpLines_ = 0;   // the lines of the record still to say (raw first, then filtered)
    const char *nextDumpLine();

    void say(const char *text);
    void finish(const char *text);
    void updateOpv(uint32_t now, float bar, float inMl);
    void updateSweep(uint32_t now, float bar, float inMl);
    void updateStep(uint32_t now, float bar);
    void updateFilter(uint32_t now, float bar, float rawBar, uint32_t windows, float inMl, float outMl);
    void finishFilter(bool atLimit);
};

// "9.42" (two decimals) or "9.4" (one), no float printing (the board's printf has none): used by the lines of the calibration
void formatFixed(char *out, size_t size, float value, uint8_t decimals);
