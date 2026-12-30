/*
  MachineEvents: what the control tells the world outside by itself, asked by nobody.

      the control (starts, extraction, journal, storage) ──> MachineEvents ──> whoever is outside: the scale, whoever keeps the coffees

  An order to the scale (tareScale()), and what happens to a coffee: its samples, their end, the journal that changed. The control says WHAT
  and when, never how it travels. On the R4 it is a line of text for the bridge or the phone app (console/ConsoleEvents.h); on the ESP32
  the scale is called directly (link/LinkXiao.h, through model/MachineLink.h).

  It is in model/, beside MachineRequests.h and ConsoleRequests.h, which go the other way. What is shown is not here (that is the snapshot,
  model/MachineSnapshot.h), nor the lines meant for a person who reads the console (the calibration, HELD FLOW, CAL OPV stored).

  Called in the middle of a pass, some of them while the pump runs or just before it starts: an implementation never waits longer than
  what `idle` allows (platform/ConsoleOut.h), and must not call the control back. Nothing comes back: an event nobody takes is lost
  (boilerStep() alone says whether it was taken).
*/

#pragma once
#include <stdint.h>
#include "BoilerStep.h"

// The measures of an extraction at one moment (control/LiveSamples.h). A null pointer: that value does not exist now. The pointers are
// only good during the call: whoever keeps the sample copies the values.
struct LiveSample {
  uint32_t ms;                // since the start of the extraction, without its pauses; 0 = its first sample
  float inMl, outMl;          // the water that went through each sensor since the start
  const float *bar;           // no transducer: null
  const float *weightG;       // in the cup since the start, may be negative; no recent weight: null
  uint8_t pumpLevel;          // %
  const float *setpointBar;   // no phase that regulates the pressure: null
  const float *celsius;       // no valid temperature: null
  uint8_t heaterPercent;      // the power asked of the heater
};

class MachineEvents {
  public:
    // idle, here and below: nothing runs and nothing is about to. False: the pump runs or starts in this very pass, nothing may delay it.

    // The scale is to be tared. At a start it comes BEFORE the writes of the data flash, so that the scale is being tared meanwhile.
    virtual void tareScale(bool idle) = 0;

    // A sample of the extraction that runs. It never waits at all: it goes out at once or it is lost.
    virtual void sample(const LiveSample &sample) = 0;

    // The samples of an extraction are over, once per extraction that had some. kept: it went to its end and its line is in the journal, with
    // the number `sequence`; false: they are to be dropped (`sequence` says nothing).
    virtual void samplesOver(bool kept, uint8_t sequence, bool idle) = 0;

    // The journal has changed (a new coffee, or the weight of the last one) and all of it is in the data flash: whoever keeps a copy reads
    // it now. Always at rest; after samplesOver() when both come in the same pass.
    virtual void journalChanged() = 0;

    // A step of the regulator of the boiler, while its trace is on (console line t), whatever the machine does. As a sample, it never waits.
    // false: it was not taken. The control then tells with the next one that the model had restarted meanwhile, if it had.
    virtual bool boilerStep(const BoilerStep &step) = 0;

  protected:
    ~MachineEvents() {}
};
