// The curve that goes on after the end of the extraction (JOURNAL_CURVE_TAIL): the line is written at the end of the extraction, the curve once
// it is full (90 s), or at the next start.
#include <cstdio>
#include "src/core/control/ExtractionJournal.h"
#include "TestSupport.h"

static uint32_t now = 0;

static void run(ExtractionJournal &j, int samples) {
  const float celsius = 90.0f;
  for (int i = 0; i < samples; i++) {
    now += CURVE_SAMPLE_MS;
    j.record(now, 40.0f, 0.0f, nullptr, nullptr, 0, nullptr, &celsius, 10);
  }
}

static void finishSteps(ExtractionJournal &j) {
  for (int i = 0; i < 8 && j.curvePending(); i++) j.stepCurve();
}

static uint16_t curveCount(const ExtractionJournal &j) {
  JournalEntry e;
  static uint8_t flows[CURVE_BYTES];
  uint16_t n = 0;
  if (!j.journal().read(0, e) || !j.journal().readCurve(e.sequence, flows, n)) return 0;
  return n;
}

static void extraction(ExtractionJournal &j, int samples) {
  j.prepare();
  j.start(now, 93);
  run(j, samples);
  JournalEntry e = {};
  e.reason = END_OVERPRESSURE;   // any reason: a line without one reads as a blank slot
  j.capture(e);
  j.write();
}

int main() {
  ExtractionJournal j;

  // full: written once the last sample is taken, and told twice (the line, then the curve)
  extraction(j, 60);
  CHECK(j.takeChanged() && !j.curvePending() && curveCount(j) == 0);
  run(j, CURVE_SAMPLES - 60);
  CHECK(!j.curvePending());            // the last sample is taken: the recorder is full at the next one
  run(j, 1);
  CHECK(j.curvePending());
  finishSteps(j);
  CHECK(!j.curvePending() && j.takeChanged() && curveCount(j) == CURVE_SAMPLES);

  // the next start ends the curve where it is
  extraction(j, 40);
  run(j, 30);
  j.prepare();
  CHECK(!j.curvePending() && curveCount(j) == 70);

  return fails != 0;
}
