// LiveSamples.cpp: see LiveSamples.h

#include "LiveSamples.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../common/config/Config.h"
#include "../../hw/platform/ConsoleOut.h"

// The longest line, every value at its largest, is about 60 characters
static const size_t LINE_SIZE = 96;

// One more value at the end of the line, in units of 1 / scale
static void add(char *line, const float *value, float scale) {
  const size_t used = strlen(line);
  if (value) {
    snprintf(line + used, LINE_SIZE - used, " %ld", lroundf(*value * scale));
  } else {
    snprintf(line + used, LINE_SIZE - used, " -");
  }
}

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

  char line[LINE_SIZE];
  snprintf(line, sizeof(line), "S %lu", (unsigned long)ms);
  add(line, &inMl, 100.0f);
  add(line, &outMl, 100.0f);
  add(line, bar, 100.0f);
  add(line, weightG, 10.0f);
  const size_t used = strlen(line);
  snprintf(line + used, sizeof(line) - used, " %u", (unsigned)pumpLevel);
  add(line, setpointBar, 10.0f);
  add(line, celsius, 10.0f);
  const size_t end = strlen(line);
  snprintf(line + end, sizeof(line) - end, " %u", (unsigned)heaterPercent);
  consoleWriteLineNow(line);
}
