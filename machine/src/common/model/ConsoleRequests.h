/*
  ConsoleRequests: what the serial console asks of the control.

      ConsoleCommands (the lines s, c, o, t, b, p, d) ──> ConsoleRequests ──> the control (starts, stops, safeties, learned values)

  The console knows of the machine what the snapshot says (model/MachineSnapshot.h), the settings in force and the values the
  machine learned (model/LearnedValues.h), all read only. Whatever changes the state of the machine, and whatever only the modules
  of the control can say at the very moment (the status lines of its drivers, the zero of the transducer), is asked here: the console never touches a module of the control. A request that touches the pump or the valve is
  decided by the control on its REAL state and answers accepted / refused: two commands can come in the same pass, and the snapshot
  the console judged them on may be older than the first.

  It is in model/, beside MachineRequests.h (what the user interface asks), because the control and the console do not know each
  other: both only know this. On the ESP32 these calls become messages towards the control task.

  Not here: a change of the settings from the phone, which concerns the draft of the interface as much as the settings in force. The
  application answers that one (ConsoleHost, console/ConsoleCommands.h): it is the only one that sees both.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>
#include "PressureCalibrationStep.h"
#include "Settings.h"

// What came of "c zero": all the console has to say of it
struct PressureZeroAnswer {
  bool accepted;   // false: out of the range of a zero, nothing has changed
  bool stored;     // false: the data flash did not take it, it holds until the restart only
  float bar;       // what the transducer read, filtered, with the zero of before
  float before;    // the zeros, as ratios of the 5 V
  float ratio;
};

class ConsoleRequests {
  public:
    // Nothing that a long answer (or a block of the data flash) could delay is going on: no extraction, flush, warm up, cooldown or
    // calibration. It tells how long the console may wait for a reader that stalls (platform/ConsoleOut.h).
    virtual bool flashQuiet() const = 0;

    // ----- The values the machine learned: READ in model/LearnedValues.h, which the control publishes, not asked here -----
    // A learned value is set (the entry of the journal that waits is written first: it was made with the old one); it is published
    // before this returns, so that a list asked in the same pass shows it. false: it applies, but a block of the data flash could not be
    // written (its own, or the one of what was written first)
    virtual bool setLearnedValue(const char *name, uint8_t profile, float seconds) = 0;

    // ----- The pump and the valve: checked again on the real state, accepted or refused -----
    // value: the number of the line (the pump level, or the number of measurements of "c opv"), 0 = the default of the step
    virtual bool startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t value) = 0;
    virtual bool stopCalibration(const char *why) = 0;   // true if one was running (stopped)
    virtual bool openValve(bool open) = 0;               // closing is always accepted

    // ----- The zero of the pressure transducer (c zero) -----
    virtual PressureZeroAnswer zeroPressure() = 0;   // the transducer reads 0 bar now: accepted within PRESSURE_ZERO_MIN/MAX_RATIO only

    // ----- The status lines of the drivers the control owns (b, p, d): each "take" starts its counters again -----
    virtual void pressureStatus(char *text, size_t size) = 0;
    virtual void probeDiagnosis(char *text, size_t size) = 0;
    virtual bool probeOutOfRangeLine(uint8_t index, char *text, size_t size) = 0;   // false: no more line
    virtual void dimmerStatus(uint32_t now, char *text, uint16_t size) = 0;
    virtual void waterStatus(char *text, uint16_t size) = 0;   // l: starts nothing again

    // ----- The trace of the regulator of the boiler (t): each of its steps is told to the outside (MachineEvents::boilerStep()). Off at the start,
    // not kept. It only reads: at any time, a coffee included -----
    virtual void traceBoiler(bool on) = 0;
    virtual bool boilerTraced() const = 0;

  protected:
    ~ConsoleRequests() {}
};
