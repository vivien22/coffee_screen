/*
  PressureCalibration: the measurements that tune the pressure regulation on the machine (asked by the user 2026-12-06, the "wizard"),
  driven from the serial console (line "c <step>", answered by lines "CAL ..."). Plain logic, tested on the computer
  (test_pressure_calibration): the machine gives it the time, the pressure and the water counted by the In sensor, and applies the pump
  level and the valve it asks for.

  The steps (one at a time, each started by the user, the machine at rest; "filter" is the last, below):
    - zero   (not here, no pump: ConsoleCommands::calibratePressureZero()): the transducer reads 0 bar now -> its zero ratio, kept in the EEPROM.
    - opv    valve CLOSED (the grouphead is shut: the water can only go back through the OPV), pump at 100 %: the pressure where the OPV
             opens, and the flow through it. Stopped at PRESSURE_CAL_STOP_BAR: the overpressure safety would lock the machine until a reboot.
             The plateau
             counts only while In still counts water and the pressure holds (a tank that runs dry on it fails the measurement).
             With a count ("c opv 5", asked by the user 2026-12-22: one measurement is light) as many measurements in a row, one line each,
             then their mean, min and max. Between two the pump rests until the pressure is under PRESSURE_CAL_OPV_REST_BAR, so that each
             is a new climb. The valve is OPEN during that rest (asked by the user 2026-12-22): the pressure is let out through the
             grouphead so that the OPV really closes again; with the valve closed the first measurement of a series read lower than
             the next ones (10.8 then 11.0 to 11.2 bar), as if the OPV had not closed in between. Whatever stops one measurement stops the series: the last line
             then gives the mean of the complete ones and says how many of how many.
             With the option "save" (PRESSURE_CAL_OPV_SAVE, an option asked by the user 2026-12-22) the mean of a series that is COMPLETE is
             given to the machine (takeOpvToStore()), which keeps it in the data flash beside the zero. Nothing else is ever stored, and the
             last line says it. The value is only shown (line b): no regulation and no safety uses it.
    - filter valve CLOSED like opv, the pump at one level (default PRESSURE_CAL_FILTER_LEVEL): every window of the transducer is kept raw and
             filtered for PRESSURE_CAL_FILTER_MS; the line gives the lag of the filter (the mean, over the levels of 1, 2, 3... bar, of how much later the
             filtered pressure reaches a level than the raw one), and on the end of the record the plateau, its slope (STILL RISING over
             1 bar/s: no plateau) and the noise of both (second differences: a ramp or a curve does not count as noise); a second line says when the flow of Out becomes significant (the OPV opens: at what
             pressure and when) and the flows In and Out on the end of the record (the OPV is at its plateau when Out catches In);
             then the windows themselves, every second one, raw then filtered, in hundredths of a bar (to tune the filter on the PC).
    - flow   valve CLOSED like opv, the pump at one level (default PRESSURE_CAL_FLOW_LEVEL) for PRESSURE_CAL_FLOW_MS: after
             PRESSURE_CAL_FLOW_SETTLE_MS all the water of In comes back through Out, so the two sensors count the same water. The line
             gives both volumes, their ratio and the pressure held: the sensors against each other at that flow (asked by the user
             2026-12-22: Out read more than In at low flow).
             With the option "scale" (PRESSURE_CAL_FLOW_SCALE, asked by the user 2026-12-22) the return hose of the OPV is put by the
             user into a container on the scale instead of the tank: the same water is then weighed, and the line also gives the
             weight gained over the same time, which tells WHICH sensor is wrong. No tare is needed (a difference of two weights);
             the step refuses to run, and stops, without a weight from the scale.
             With the option "open" (PRESSURE_CAL_FLOW_OPEN, asked by the user 2026-12-22) the valve is OPEN, no portafilter, and the
             container on the scale is under the grouphead: In against the weight at the flows of a coffee and above, which the
             closed valve cannot give (In read 0.16 to 0.21 ml/s too little from 0.6 to 2.2 ml/s). Out is on the line too: it
             counts what the OPV lets back, next to nothing without a portafilter.
  Any of them stops on "c stop", a button, no water (no pulse of In for PRESSURE_CAL_NO_WATER_MS at a level where the pump pumps), a
  pressure that cannot be trusted, or its own end. The overpressure safety of the machine (PRESSURE_MAX_BAR) stays in force.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../common/model/PressureCalibrationStep.h"   // PRESSURE_CAL_NONE, _OPV, _FILTER: the console names them too
#include "../../hw/platform/FormatFixed.h"                // formatFixed(): the numbers of the lines

class PressureCalibration {
  public:
    // Starts a step. inMl: the water counted by In now. value: the number of the line, 0 = the default of the step: the pump level of
    // "filter" and "flow", the number of measurements of "opv" (1; PRESSURE_CAL_OPV_COUNT_MAX at most).
    void start(PressureCalibrationStep step, uint32_t now, float inMl, uint8_t value = 0);

    // Call on every pass while active(): bar / valid from the transducer, inMl the water counted by In since the start of the machine.
    // Only "c filter" needs rawBar = the last window of the transducer (not filtered) and windows = how many came since the
    // start (a sample is taken at each new one); "c filter" and "c flow" need outMl = the water counted by Out. Only "c flow scale" needs
    // scaleGrams = the last weight of the scale and scaleFresh = it is still sending.
    void update(uint32_t now, float bar, bool valid, float inMl, float rawBar = 0.0f, uint32_t windows = 0, float outMl = 0.0f,
                float scaleGrams = 0.0f, bool scaleFresh = false);

    // Stops at once (the pump is stopped by the machine), with the reason in a line
    void abort(const char *why);

    bool active() const { return step_ != PRESSURE_CAL_NONE; }
    uint8_t pumpLevel() const { return active() ? level_ : 0; }
    bool valveOpen() const {
      if (opvResting_ && active()) {
        return true;   // between two measurements of "c opv <count>": the pressure is let out, the OPV closes again
      }
      return step_ == PRESSURE_CAL_NONE || step_ == PRESSURE_CAL_FLOW_OPEN;   // every other step pushes against the closed valve
    }

    // True once after a complete "c opv [count] save": its mean, to be kept in the data flash
    bool takeOpvToStore(float &bar) {
      if (!opvToStore_) return false;
      opvToStore_ = false;
      bar = opvSum_ / opvDone_;
      return true;
    }

    // The next line for the console, nullptr if none (one line is made at a time: the machine prints it on the same pass)
    const char *takeLine() {
      if (lineReady_) {
        lineReady_ = false;
        return line_;
      }
      if (line2Ready_) {   // a second line (c filter, the mean of c opv), taken on the next pass
        line2Ready_ = false;
        return line2_;
      }
      if (dumpLine_ < dumpLines_) {   // then the windows themselves (c filter), a few at a time
        return nextDumpLine();
      }
      return nullptr;
    }

  private:
    PressureCalibrationStep step_ = PRESSURE_CAL_NONE;
    uint8_t level_ = 0;
    uint32_t startedAt_ = 0;     // of the step ("opv": of the measurement)
    uint32_t lastPulseAt_ = 0;   // the last time the water counted by In moved
    float lastInMl_ = 0.0f;

    float inAtPeak_ = 0.0f;      // the water counted by In when the OPV plateau was reached

    // The OPV: the highest pressure and when it was reached
    float peakBar_ = 0.0f;
    uint32_t peakAt_ = 0;
    bool holdStarted_ = false;   // the end of the plateau (PRESSURE_CAL_OPV_HOLD_MS): the pressure when it began
    float holdBar_ = 0.0f;
    // Its series: how many measurements are asked and complete, what they gave, and the rest between two (the pump off)
    uint8_t opvWanted_ = 1, opvDone_ = 0;
    float opvSum_ = 0.0f, opvMin_ = 0.0f, opvMax_ = 0.0f;
    bool opvResting_ = false;
    uint32_t opvRestAt_ = 0;
    bool opvToStore_ = false;    // the mean of a complete series waits for takeOpvToStore()

    // The flow: the water of both sensors and the pressure, once the settling is over
    bool flowMeasuring_ = false;
    uint32_t flowSince_ = 0;
    float flowInStart_ = 0.0f, flowOutStart_ = 0.0f;
    float flowMinBar_ = 0.0f, flowMaxBar_ = 0.0f;
    float flowGramsStart_ = 0.0f;   // the weight of the scale then ("c flow scale")

    // The filter: every window (20 ms) of the transducer, raw and filtered, in hundredths of a bar; the water of In and Out every 5th one
    static const uint16_t DUMP_VALUES_PER_LINE = 16;
    static const uint16_t FILTER_SAMPLES = PRESSURE_CAL_FILTER_MS * PRESSURE_SAMPLE_HZ / 1000 / PRESSURE_WINDOW_SAMPLES;
    uint16_t filterCount_ = 0;
    uint32_t lastWindows_ = 0;
    float filterInStart_ = 0.0f, filterOutStart_ = 0.0f;

    // The record of "c filter". start() of any step ends the dump of the record before it is written over.
    struct FilterRecord {
      int16_t raw[FILTER_SAMPLES];             // hundredths of a bar
      int16_t filtered[FILTER_SAMPLES];
      int16_t in[FILTER_SAMPLES / 5 + 1];      // hundredths of a ml since the start of the record
      int16_t out[FILTER_SAMPLES / 5 + 1];
    };
    FilterRecord filter_ = {};

    char line_[160] = {};
    char line2_[160] = {};
    bool lineReady_ = false;
    bool line2Ready_ = false;
    uint16_t dumpLine_ = 0, dumpLines_ = 0;   // the lines of the record still to say (raw first, then filtered)
    const char *nextDumpLine();

    void say(const char *text);
    void finish(const char *text);
    void startOpvMeasurement(uint32_t now, float inMl);
    void updateOpv(uint32_t now, float bar, float inMl);
    void finishOpvSeries();
    void updateFilter(uint32_t now, float bar, float rawBar, uint32_t windows, float inMl, float outMl);
    void finishFilter(bool atLimit);
    void updateFlow(uint32_t now, float bar, float inMl, float outMl, float scaleGrams, bool scaleFresh);
};
