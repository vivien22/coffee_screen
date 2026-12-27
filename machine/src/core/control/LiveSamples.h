/*
  LiveSamples: the measures of an AUTO extraction, told while it runs, one sample every LIVE_SAMPLE_MS, for the bridge that
  keeps them (its curves are finer than the one of the journal). Here is decided WHEN one is due; how it travels is MachineEvents'
  (a line "S ..." of the console: console/ConsoleEvents.h). Nothing is kept here: a sample is sent when it is due or never.

  The first sample has the ms 0, whenever it is due: a new extraction. The ms do not count the pauses.
  The end of the samples is said by ExtractionJournal (MachineEvents::samplesOver()).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/MachineEvents.h"

class LiveSamples {
  public:
    explicit LiveSamples(MachineEvents &events) : events_(events) {}

    void begin(uint32_t now) { startAt_ = now; nextMs_ = 0; }
    void skip(uint32_t ms) { startAt_ += ms; }   // a pause of the extraction: its time does not count

    // Call on every pass of an extraction, with the values FlowRecorder::update() gets (nullptr: no such value now).
    // consoleFree: false while another text is sent over many passes (the journal): the samples due meanwhile are lost
    void update(uint32_t now, bool consoleFree, float inMl, float outMl, const float *weightG, const float *bar, uint8_t pumpLevel,
                const float *setpointBar, const float *celsius, uint8_t heaterPercent);

  private:
    MachineEvents &events_;
    uint32_t startAt_ = 0;   // the start of the extraction, moved by its pauses
    uint32_t nextMs_ = 0;    // when the next sample is due, since startAt_ (0: the first one)
};
