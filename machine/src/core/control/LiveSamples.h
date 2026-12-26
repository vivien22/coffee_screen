/*
  LiveSamples: the measures of an AUTO extraction, printed on the console while it runs, one line every LIVE_SAMPLE_MS, for the bridge that
  keeps them (its curves are finer than the one of the journal). Nothing is kept here: a line is sent when it is due or never.

    S <ms> <in> <out> <bar> <g> <pump> <setpoint> <celsius> <heat>      e.g. "S 12300 5210 1874 902 184 85 90 931 40"
      ms        since the start of the extraction, without its pauses; 0 for the first sample, whenever it is due: a new extraction.
                It is lost like any other if the console is busy
      in, out   the water that went through each sensor since the start, hundredths of ml (the sensors are read every FLOW_UPDATE_MS)
      bar       hundredths of bar
      g         the weight in the cup since the start, tenths of g, may be negative
      pump      %
      setpoint  of the pressure, tenths of bar
      celsius   tenths of a degree
      heat      the power asked of the heater, %
    "-" for a value that does not exist: no recent weight, no transducer, no phase that regulates the pressure, no valid temperature.

  It NEVER waits for the USB: the line goes out whole if there is room for it, else that sample is lost and the ms of the next one jump.
  The end of the samples is said by ExtractionJournal ("S END <n>" / "S DROP").
*/

#pragma once
#include <Arduino.h>

class LiveSamples {
  public:
    void begin(uint32_t now) { startAt_ = now; nextMs_ = 0; }
    void skip(uint32_t ms) { startAt_ += ms; }   // a pause of the extraction: its time does not count

    // Call on every pass of an extraction, with the values FlowRecorder::update() gets (nullptr: no such value now).
    // consoleFree: false while another text is sent over many passes (the journal): the samples due meanwhile are lost
    void update(uint32_t now, bool consoleFree, float inMl, float outMl, const float *weightG, const float *bar, uint8_t pumpLevel,
                const float *setpointBar, const float *celsius, uint8_t heaterPercent);

  private:
    uint32_t startAt_ = 0;   // the start of the extraction, moved by its pauses
    uint32_t nextMs_ = 0;    // when the next sample is due, since startAt_ (0: the first one)
};
