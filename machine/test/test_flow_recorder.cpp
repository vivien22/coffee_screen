// The curve of the flow In and Out (FlowRecorder.cpp): one sample every CURVE_SAMPLE_MS with the water that went through each sensor since
// the previous sample, in tenths of ml.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>
#include "src/core/control/FlowRecorder.h"
#include "CurveFlags.h"
#include "TestSupport.h"

// The weight of a weighed extraction: changes in tenths of g, appended after the In / Out samples
static void weight() {
  FlowRecorder r;
  r.begin(0);
  float g = 0.04f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, &g);
  g = 2.7f;  r.update(2 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g);
  r.update(3 * CURVE_SAMPLE_MS, 3.0f, 0.0f, nullptr);            // no recent weight: no change
  g = 1.5f;  r.update(4 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g);      // it goes down too
  g = -30.0f; r.update(5 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g);     // a jump: spread over the next samples
  r.update(6 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g);
  r.stop();
  r.appendExtras(curveFlags(true, false));
  const int8_t *w = (const int8_t *)(r.samples() + 2 * r.count());
  CHECK(r.count() == 6 && w[0] == 0 && w[1] == 27 && w[2] == 0 && w[3] == -12 && w[4] == -127 && w[5] == -127);
  CHECK(curveDataBytes(120, CURVE_FLAG_WEIGHED) == 3 * 120 && curveDataBytes(CURVE_SAMPLES, CURVE_FLAG_WEIGHED) == 3 * CURVE_SAMPLES);   // every sample
}

// The pressure: one byte per sample, tenths of bar at its end, appended after the In / Out samples, before the weight
static void pressure() {
  FlowRecorder r;
  r.begin(0);
  float g = 1.0f, bar = 0.04f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, &g, &bar);
  bar = 9.26f; g = 3.0f; r.update(2 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g, &bar);
  bar = -1.0f; r.update(3 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g, &bar);    // under 0 (noise): 0
  bar = 40.0f; r.update(4 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g, &bar);    // over a byte: 25.5
  r.update(5 * CURVE_SAMPLE_MS, 3.0f, 0.0f, &g, nullptr);              // no transducer: 0
  r.stop();
  r.appendExtras(curveFlags(true, true));
  const uint8_t *p = r.samples() + 2 * r.count();
  CHECK(r.count() == 5 && p[0] == 0 && p[1] == 93 && p[2] == 0 && p[3] == 255 && p[4] == 0);
  const int8_t *w = (const int8_t *)(p + 5);
  CHECK(w[0] == 10 && w[1] == 20 && w[2] == 0);
  // the records of variable length keep the pressure and the weight of every sample, up to the last one
  CHECK(curveDataBytes(CURVE_SAMPLES, CURVE_FLAG_PRESSURE) == 3 * CURVE_SAMPLES && curveDataBytes(50, 0) == 2 * 50);
  FlowRecorder full;
  full.begin(0);
  for (int i = 1; i <= CURVE_SAMPLES + 5; i++) { g = (float)i; bar = 9.0f; full.update(i * CURVE_SAMPLE_MS, i * 0.5f, 0.0f, &g, &bar); }
  full.stop();
  full.appendExtras(curveFlags(true, true));
  const uint8_t *fp = full.samples() + 2 * CURVE_SAMPLES;
  CHECK(full.count() == CURVE_SAMPLES && fp[0] == 90 && fp[CURVE_SAMPLES - 1] == 90);
  CHECK(fp[CURVE_SAMPLES] == 10 && fp[2 * CURVE_SAMPLES - 1] == 10);   // the weight: +1 g each sample, to the last
}

// The level of the pump: one byte per sample, %, after the other extras
static void pump() {
  FlowRecorder r;
  r.begin(0);
  float g = 1.0f, bar = 9.0f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, &g, &bar, 100);
  r.update(2 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g, &bar, 42);
  r.update(3 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g, &bar, 0);
  r.stop();
  r.appendExtras(curveFlags(true, true, true));
  const uint8_t *p = r.samples() + 2 * r.count() + 2 * r.count();   // after the pressure and the weight
  CHECK(p[0] == 100 && p[1] == 42 && p[2] == 0);
  r.appendExtras(curveFlags(false, false, true));                                 // alone: right after In / Out
  CHECK(r.samples()[6] == 100 && r.samples()[7] == 42 && r.samples()[8] == 0);
}

// The setpoint of the pressure: one byte per sample, tenths of bar, after the pump; 0 when no phase regulates it
static void setpoint() {
  FlowRecorder r;
  r.begin(0);
  float g = 1.0f, bar = 9.0f, sp1 = 9.0f, sp2 = 4.5f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, &g, &bar, 100, &sp1);
  r.update(2 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g, &bar, 42, &sp2);
  r.update(3 * CURVE_SAMPLE_MS, 2.0f, 0.0f, &g, &bar, 0, nullptr);
  r.stop();
  r.appendExtras(curveFlags(true, true, true, true));
  const uint8_t *s = r.samples() + 2 * r.count() + 3 * r.count();   // after the pressure, the weight and the pump
  CHECK(s[0] == 90 && s[1] == 45 && s[2] == 0);
  r.appendExtras(curveFlags(false, false, false, true));                          // alone: right after In / Out
  CHECK(r.samples()[6] == 90 && r.samples()[7] == 45 && r.samples()[8] == 0);
}

// The temperature (half degrees from 20 C, 0 = none) and the power of the heater, after everything else
static void heat() {
  FlowRecorder r;
  r.begin(0);
  float c = 93.5f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, nullptr, nullptr, 0, nullptr, &c, 55);
  r.update(2 * CURVE_SAMPLE_MS, 2.0f, 0.0f, nullptr, nullptr, 0, nullptr, nullptr, 0);
  r.stop();
  r.appendExtras(curveFlags(false, false, true, true, true));
  CHECK(r.samples()[8] == 147 && r.samples()[9] == 0 && r.samples()[10] == 55 && r.samples()[11] == 0);
}

// The version of the samples, by which the screen knows a new curve: another one with each content, whatever the number of samples and the
// recorder; the same one while the samples only stay or move
static void versionOfTheSamples() {
  FlowRecorder a, b;
  float bar = 9.0f;
  std::vector<uint16_t> seen;
  for (FlowRecorder *r : {&a, &b, &a}) {
    r->begin(0);
    seen.push_back(r->version());
    for (int i = 1; i <= 3; i++) {
      r->update(i * CURVE_SAMPLE_MS, (float)i, 0.0f, nullptr, &bar);
      seen.push_back(r->version());
      r->update(i * CURVE_SAMPLE_MS + 1, (float)i, 0.0f, nullptr, &bar);   // no sample is due
      CHECK(r->version() == seen.back());
    }
    r->stop();
    r->appendExtras(curveFlags(true, true, true));
    CHECK(r->version() == seen.back());
  }
  std::sort(seen.begin(), seen.end());
  CHECK(seen.size() == 12 && std::adjacent_find(seen.begin(), seen.end()) == seen.end());
}

// The pressures as the screen reads them (pressures()): the same before and after appendExtras(), which moves them
static void pressuresForTheScreen() {
  FlowRecorder r;
  CHECK(r.pressures() == nullptr);                                      // nothing recorded yet
  r.begin(0);
  float g = 1.0f, bar = 0.0f;
  r.update(CURVE_SAMPLE_MS, 1.0f, 0.5f, &g, &bar, 100);
  CHECK(r.count() == 1 && r.pressures() == nullptr);                    // 0 bar so far
  const uint8_t expected[] = {0, 12, 90, 0, 34};
  for (int i = 1; i < 5; i++) {
    bar = expected[i] / 10.0f; g += 2.0f;
    r.update((i + 1) * CURVE_SAMPLE_MS, i + 1.0f, 0.5f, &g, &bar, 100);
  }
  CHECK(r.count() == 5 && r.pressures() && memcmp(r.pressures(), expected, 5) == 0);
  const uint8_t *before = r.pressures();
  r.stop();
  r.appendExtras(curveFlags(true, true, true, true, true));
  CHECK(r.pressures() != before && memcmp(r.pressures(), expected, 5) == 0);

  // the next curve starts without any
  r.begin(10000);
  CHECK(r.pressures() == nullptr && r.count() == 0);
  r.update(10000 + CURVE_SAMPLE_MS, 1.0f, 0.0f, &g, &bar);
  CHECK(r.pressures() == before && r.pressures()[0] == 34);             // in their own place again
  // a line without the pressure: the other values take its place, there is nothing to show
  r.appendExtras(curveFlags(true, false, true));
  CHECK(r.pressures() == nullptr);

  // no transducer
  FlowRecorder without;
  without.begin(0);
  for (int i = 1; i < 10; i++) without.update(i * CURVE_SAMPLE_MS, (float)i, 0.0f, &g, nullptr, 100);
  CHECK(without.count() == 9 && without.pressures() == nullptr);
}

// The setpoints as the screen reads them, in the same way: whatever is kept before them moves them elsewhere
static void setpointsForTheScreen() {
  const uint8_t expected[] = {0, 0, 45, 90, 0};
  for (const bool weighed : {false, true}) for (const bool pressure : {false, true}) for (const bool pump : {false, true}) {
    FlowRecorder r;
    r.begin(0);
    float g = 1.0f, bar = 5.0f;
    for (int i = 0; i < 5; i++) {
      const float asked = expected[i] / 10.0f;
      r.update((i + 1) * CURVE_SAMPLE_MS, i + 1.0f, 0.5f, &g, &bar, 77, asked > 0 ? &asked : nullptr);
      if (i < 2) CHECK(r.setpoints() == nullptr);                       // no phase has regulated the pressure yet
    }
    CHECK(r.setpoints() && memcmp(r.setpoints(), expected, 5) == 0);
    r.appendExtras(curveFlags(weighed, pressure, pump, true, true));
    CHECK(r.setpoints() && memcmp(r.setpoints(), expected, 5) == 0);
    CHECK(r.setpoints() == r.samples() + 5 * (2 + weighed + pressure + pump));
    r.begin(10000);
    CHECK(r.setpoints() == nullptr);
  }
  FlowRecorder dropped;
  dropped.begin(0);
  const float nine = 9.0f;
  dropped.update(CURVE_SAMPLE_MS, 1.0f, 0.0f, nullptr, &nine, 100, &nine);
  dropped.appendExtras(curveFlags(false, true, true));                              // not kept
  CHECK(dropped.setpoints() == nullptr && dropped.pressures());
}

int main() {
  weight();
  pressure();
  versionOfTheSamples();
  pressuresForTheScreen();
  setpointsForTheScreen();
  pump();
  setpoint();
  heat();
  FlowRecorder r;
  CHECK(!r.recording() && r.count() == 0);

  // nothing is taken before the first interval, then one sample per interval
  r.begin(1000);
  CHECK(r.recording());
  r.update(1000, 0.0f, 0.0f);
  r.update(1000 + CURVE_SAMPLE_MS - 1, 3.2f, 0.4f);
  CHECK(r.count() == 0);
  r.update(1000 + CURVE_SAMPLE_MS, 3.2f, 0.4f);
  CHECK(r.count() == 1 && r.samples()[0] == 32 && r.samples()[1] == 4);
  r.update(1000 + CURVE_SAMPLE_MS + 10, 9.9f, 9.9f);          // not due yet
  CHECK(r.count() == 1);
  r.update(1000 + 2 * CURVE_SAMPLE_MS, 7.9f, 0.4f);           // In +4.7 ml, Out unchanged
  CHECK(r.count() == 2 && r.samples()[2] == 47 && r.samples()[3] == 0);

  // a late loop: the samples that were due come at once, the water is in the first one
  r.update(1000 + 5 * CURVE_SAMPLE_MS + 20, 10.9f, 1.4f);
  CHECK(r.count() == 5 && r.samples()[4] == 30 && r.samples()[5] == 10);
  CHECK(r.samples()[6] == 0 && r.samples()[7] == 0 && r.samples()[8] == 0 && r.samples()[9] == 0);

  // a volume that goes back (noise) gives 0 and is not counted twice
  r.update(1000 + 6 * CURVE_SAMPLE_MS, 10.9f, 1.3f);
  CHECK(r.count() == 6 && r.samples()[10] == 0 && r.samples()[11] == 0);
  r.update(1000 + 7 * CURVE_SAMPLE_MS, 11.0f, 1.5f);
  CHECK(r.count() == 7 && r.samples()[12] == 1 && r.samples()[13] == 1);   // +0.1 and +0.1 since the highest values (10.9 and 1.4)

  // more than 25.5 ml in one sample (not possible with the pump): cut, the rest comes with the next sample
  r.update(1000 + 8 * CURVE_SAMPLE_MS, 51.0f, 1.5f);
  CHECK(r.samples()[14] == 255);
  r.update(1000 + 9 * CURVE_SAMPLE_MS, 51.0f, 1.5f);
  CHECK(r.samples()[16] == 145);                                          // 510 - 110 - 255
  CHECK(r.samples()[17] == 0);

  // stop: nothing more is taken, the curve stays
  r.stop();
  r.update(1000 + 20 * CURVE_SAMPLE_MS, 60.0f, 5.0f);
  CHECK(!r.recording() && r.count() == 9);

  // the volumes of a new extraction start again at 0: begin() starts a new curve
  r.begin(5000);
  CHECK(r.recording() && r.count() == 0);
  r.update(5000 + CURVE_SAMPLE_MS, 1.0f, 0.0f);
  CHECK(r.count() == 1 && r.samples()[0] == 10 && r.samples()[1] == 0);

  // a negative volume (a sensor that was reset) is 0
  r.begin(0);
  r.update(CURVE_SAMPLE_MS, -2.0f, -1.0f);
  CHECK(r.count() == 1 && r.samples()[0] == 0 && r.samples()[1] == 0);

  // the curve is full after CURVE_SAMPLES samples: the end of a very long extraction is not recorded
  r.begin(0);
  for (int i = 1; i <= CURVE_SAMPLES + 20; i++) r.update((uint32_t)i * CURVE_SAMPLE_MS, i * 0.1f, 0.0f);
  CHECK(r.count() == CURVE_SAMPLES && !r.recording());
  CHECK(r.samples()[2 * (CURVE_SAMPLES - 1)] == 1);

  // the clock wraps (49 days): the intervals are still counted
  r.begin(0xFFFFFF00UL);
  r.update(0xFFFFFF00UL + CURVE_SAMPLE_MS, 1.0f, 0.0f);   // wraps past 2^32
  CHECK(r.count() == 1 && r.samples()[0] == 10);

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
