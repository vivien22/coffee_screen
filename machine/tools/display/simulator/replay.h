// replay: a recorded coffee in place of the water of the plant. The firmware runs it as any other: it decides the phases, the pump and the
// stop. What its sensors read is what they read that day, sample after sample (500 ms), whatever the pump is asked.
//
//   recorded:  In, Out, the pressure, the weight in the cup, the temperature shown
//   derived:   between two samples: a constant flow, a straight line for the pressure and the temperature
//              the stop: the firmware may stop a little before or after that day. Before: the samples that follow the recorded stop come at
//              once. After: the last sample with the pump on goes on until it does.
//   absent from an old curve: no pressure = 0 bar; no weight = no scale; no temperature = the boiler of the plant

#pragma once
#include "journal_text.h"

// The state of the machine for that coffee, written in the data flash as the firmware keeps it: the profile, the target, the pre-infusion and
// its wait, the loss, the delay of the stop. To call before the firmware starts.
void replayPrepare(const RecordedCoffee &coffee);
void replayCancel();   // its result is forgotten too
bool replayWaits();   // prepared, its extraction not started
bool replayRuns();

// Whether the extraction runs, after each pass. True once: the user stopped that coffee by the button, and it is that moment.
bool replayFollow(bool extractionActive);

struct ReplayedWater {
  double inMlS, outMlS, cupMlS, bar;
  double celsius;   // shown; 0: not recorded
};
// The next millisecond; false when no replay runs (the end included: `bar` and `celsius` are then the last ones)
bool replayStep(ReplayedWater &water);
double replayFirstCelsius();

// Call when the firmware has written the line of the extraction (NEWSHOT). The two coffees: the lines, then how far the pressures are.
void replayWritten();
std::string replayResult();
