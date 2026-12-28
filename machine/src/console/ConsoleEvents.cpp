// ConsoleEvents.cpp: see ConsoleEvents.h

#include "ConsoleEvents.h"
#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../hw/platform/ConsoleOut.h"

// The longest line of a sample, every value at its largest, is about 60 characters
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

// The bridge (or the phone app) reads the line and tares the scale; nothing comes back but the weights. Nobody reading: dropped.
void ConsoleEvents::tareScale(bool idle) {
  consoleStart(idle);
  consolePrintln("TARE");
}

// (no consoleStart(): a sample is no answer, it takes the room there is or nothing)
void ConsoleEvents::sample(const LiveSample &sample) {
  char line[LINE_SIZE];
  snprintf(line, sizeof(line), "S %lu", (unsigned long)sample.ms);
  add(line, &sample.inMl, 100.0f);
  add(line, &sample.outMl, 100.0f);
  add(line, sample.bar, 100.0f);
  add(line, sample.weightG, 10.0f);
  const size_t used = strlen(line);
  snprintf(line + used, sizeof(line) - used, " %u", (unsigned)sample.pumpLevel);
  add(line, sample.setpointBar, 10.0f);
  add(line, sample.celsius, 10.0f);
  const size_t end = strlen(line);
  snprintf(line + end, sizeof(line) - end, " %u", (unsigned)sample.heaterPercent);
  consoleWriteLineNow(line);
}

void ConsoleEvents::samplesOver(bool kept, uint8_t sequence, bool idle) {
  char line[12] = "S DROP";
  if (kept) {
    snprintf(line, sizeof(line), "S END %u", (unsigned)sequence);
  }
  consoleStart(idle);
  consolePrintWholeLine(line);   // it may wait, on the budget of the pass
}

// (after samplesOver() in the same pass: what that one waited counts against the same budget)
void ConsoleEvents::journalChanged() {
  consoleStart(true);
  consolePrintln("NEWSHOT");
}
