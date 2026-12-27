// LiveSamples.cpp: see LiveSamples.h

#include "LiveSamples.h"
#include "../../common/config/Config.h"

void LiveSamples::update(uint32_t now, bool consoleFree, float inMl, float outMl, const float *weightG, const float *bar,
                         uint8_t pumpLevel, const float *setpointBar, const float *celsius, uint8_t heaterPercent) {
  const uint32_t elapsed = now - startAt_;
  if (elapsed < nextMs_) {
    return;
  }
  const uint32_t ms = nextMs_ == 0 ? 0 : elapsed;   // (the first pass comes after the writes of the start, some tens of ms)
  nextMs_ = elapsed - elapsed % LIVE_SAMPLE_MS + LIVE_SAMPLE_MS;   // sent or not, and whatever was missed: the next one of the grid
  if (!consoleFree) {
    return;
  }

  LiveSample sample;
  sample.ms = ms;
  sample.inMl = inMl;
  sample.outMl = outMl;
  sample.bar = bar;
  sample.weightG = weightG;
  sample.pumpLevel = pumpLevel;
  sample.setpointBar = setpointBar;
  sample.celsius = celsius;
  sample.heaterPercent = heaterPercent;
  events_.sample(sample);
}
