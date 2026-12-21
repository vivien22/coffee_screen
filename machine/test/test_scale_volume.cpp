// The extraction stopped on the weight of the Bluetooth scale (volume/Scale.h, volume/ScaleVolume.h, ExtractionController).
// Simulated: 5 ml/s of In while the pump runs, of which COFFEE_G_PER_S reach the cup; after the stop the puck still drips DRIP_G in
// half a second or so. The scale gives the weight every 100 ms, SCALE_LAG_MS late, in tenths of a gram, as the Dot does through the app.
#include "EEPROM.h"
#include "src/config/Config.h"
#include "src/control/ExtractionController.h"
#include "src/volume/Scale.h"
#include <cstdio>
#include <cmath>
#include "TestSupport.h"

#define PUMP pins[4]

static const float COFFEE_G_PER_S = 2.0f;
static const uint32_t SCALE_LAG_MS = 300;

struct Shot {
  FlowSensor f;
  CupCounter c;
  ExtractionController e;
  float cup = 0;                 // the real weight in the cup
  float drip = 0;                // left to drip after the stop
  float dripG = 2.0f;
  bool scaleOn = true;           // the app sends the weights
  float history[400];            // the real weight every 10 ms, for the lag of the scale
  int steps = 0;
  float offset = 150.0f;         // the cup on the scale, not tared: the extraction starts from its weight

  Shot() : c(f), e(4, 16, f, c) { e.begin(); c.setLossMl(0); t = 1000; }

  // The weight the app sends now (late by SCALE_LAG_MS, rounded to the tenth), every 100 ms
  void scale() {
    if (!scaleOn || t % 100 != 0) return;
    const int back = (int)(SCALE_LAG_MS / 10);
    const float seen = steps > back ? history[(steps - back) % 400] : history[0];
    c.sample(roundf((offset + seen) * 10.0f) / 10.0f, t);
  }

  void step(uint16_t target) {
    t += 10;
    if (PUMP == 1) {
      f.in += 5.0f * 0.010f;
      f.rate = 300;
      cup += COFFEE_G_PER_S * 0.010f;
      drip = dripG;
    } else {
      f.rate = 0;
      const float d = drip < 0.04f ? drip : 0.04f;   // 4 g/s while it drips
      cup += d;
      drip -= d;
    }
    history[steps % 400] = cup;
    steps++;
    scale();
    e.update(t, target);
  }

  // Idle for a moment with the scale on: the app has sent a few weights (the scale is "there")
  void settleScale() {
    for (int i = 0; i < 60; i++) step(0);
  }

  // One extraction up to its end and the measure after it; returns the real weight in the cup when the pump stopped
  float run(uint16_t target) {
    f.in = f.out = 0; cup = 0; drip = 0;
    for (int i = 0; i < 400; i++) history[i] = 0;
    steps = 0;
    settleScale();
    e.start(t, 0, 0);
    float atStop = -1;
    for (int i = 0; i < 12000 && (e.isActive() || e.settlePending()); i++) {
      const bool was = (PUMP == 1);
      step(target);
      if (was && PUMP == 0 && atStop < 0) atStop = cup;
    }
    return atStop;
  }
};

int main() {
  // ---- Scale: fresh while the weights come, the flow is the slope of the weight
  {
    Scale s;
    t = 5000;
    CHECK(!s.fresh(t) && s.rateGramsPerSec() == 0.0f);
    for (int i = 0; i <= 10; i++) s.sample(10.0f + 0.2f * i, 5000 + 100 * i);   // 2 g/s
    CHECK(s.fresh(6000) && !s.fresh(6000 + SCALE_TIMEOUT_MS));
    CHECK(std::fabs(s.rateGramsPerSec() - 2.0f) < 0.01f);
    CHECK(std::fabs(s.grams() - 12.0f) < 0.001f && s.sampledAt() == 6000);
    Scale two;
    two.sample(1, 0); two.sample(2, 100);
    CHECK(two.rateGramsPerSec() == 0.0f);   // too short a span: no flow yet
  }

  // ---- no scale: the flow sensors (as before), the cup is In - Out - loss
  {
    Shot s;
    s.scaleOn = false;
    s.run(36);
    CHECK(!s.e.weighed() && !s.c.scaleLost());
    // In - Out with loss 0: the water, not the coffee; the flow In of this simulation has no water after the stop, so the anticipation
    // of the flow sensors (0.4 s x 5 ml/s) ends it 2 ml short
    CHECK(s.e.volumeMl() >= 33 && s.e.volumeMl() <= 37);
  }

  // ---- the scale is there: the extraction is stopped on the weight, the cup is the weight from the start, the delay is learned
  {
    Shot s;
    CHECK(s.c.scaleStopDelaySeconds() == SCALE_STOP_DELAY_DEFAULT_S);
    const float flowDelay = s.c.flowStopDelaySeconds();
    const float atStop = s.run(36);
    CHECK(s.e.weighed() && !s.c.scaleLost());
    CHECK(atStop > 32.0f && atStop < 36.0f);                   // stopped before the target: the drips and the lag fill the rest
    CHECK(std::fabs(s.e.volumeMl() - s.cup) <= 0.6f);          // the result is the weight in the cup (tare = the cup on the scale)
    CHECK(s.e.volumeMl() >= 35 && s.e.volumeMl() <= 38);
    CHECK(s.c.scaleStopDelayLearned());                        // learned on the weight...
    CHECK(s.c.scaleStopDelaySeconds() != SCALE_STOP_DELAY_DEFAULT_S);
    CHECK(!s.c.stopDelayLearned() && s.c.flowStopDelaySeconds() == flowDelay);   // ...the delay of the flow sensors is untouched
    CHECK(s.e.netVolumeMl() > s.e.volumeMl());                 // In - Out stays the water: it calibrates the loss

    // a few more cups: the delay converges, the cup ends close to the target
    float last = 0;
    for (int i = 0; i < 8; i++) {
      s.run(36);
      last = s.cup;
    }
    printf("weighed: delay %.2f s, cup %.2f g for 36\n", s.c.scaleStopDelaySeconds(), last);
    CHECK(std::fabs(last - 36.0f) < 0.5f);
  }

  // ---- the app stops sending during the extraction for good: after SCALE_DISTURB_MAX_MS it goes on with the flow sensors
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 500; i++) s.step(100);                 // 5 s: about 10 g in the cup, 25 ml of water
    CHECK(s.e.weighed());
    s.scaleOn = false;
    for (int i = 0; i < (int)(SCALE_TIMEOUT_MS / 10) + 5; i++) s.step(100);
    CHECK(s.e.weighed() && !s.c.scaleLost() && s.e.isActive());   // the estimate meanwhile
    for (int i = 0; i < (int)(SCALE_DISTURB_MAX_MS / 10) && s.e.isActive(); i++) s.step(100);
    CHECK(!s.e.weighed() && s.c.scaleLost() && s.e.isActive());
    for (int i = 0; i < 6000 && (s.e.isActive() || s.e.settlePending()); i++) s.step(100);
    CHECK(s.e.volumeMl() >= 96 && s.e.volumeMl() <= 101);      // the target reached on In - Out - loss (2 ml short, see above)
    CHECK(!s.c.scaleStopDelayLearned());
  }

  // ---- the cup is taken while the drops are measured: the measure ends at once, nothing learned, the result is the last good weight
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 6000 && s.e.isActive(); i++) s.step(36);
    CHECK(s.e.weighed() && s.e.settlePending());
    for (int i = 0; i < 80; i++) s.step(36);                  // 0.8 s of drops
    const uint16_t before = (uint16_t)(s.cup + 0.5f);
    s.offset = -200;                                          // cup and its weight gone
    for (int i = 0; i < 100; i++) s.step(36);
    CHECK(!s.e.settlePending() && !s.c.scaleStopDelayLearned());
    CHECK(s.e.volumeMl() + 2 >= before && s.e.volumeMl() <= before + 1);
    CHECK(s.e.weighed());                                     // still the weight of the extraction (not the flow sensors)
  }

  // ---- the cup LIFTED (journal #180 of 2026-12-11: 7 g for a cup of 60 g): the weight falls through every value on its way down, the
  //      result must stay the weight it had, not a sample caught half way
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 6000 && s.e.isActive(); i++) s.step(36);
    CHECK(s.e.weighed() && s.e.settlePending());
    for (int i = 0; i < 80; i++) s.step(36);                  // 0.8 s of drops
    const uint16_t before = (uint16_t)(s.cup + 0.5f);
    const float base = s.offset;
    for (int k = 0; k < 5; k++) {                             // a slow start: 3.7 g in half a second, as the curve of #180
      s.offset -= 0.75f;
      for (int i = 0; i < 10; i++) s.step(36);
    }
    s.offset = base - s.cup + 7.0f;                           // then half way: 7 g
    for (int i = 0; i < 10; i++) s.step(36);
    s.offset = -200;                                          // and gone
    for (int i = 0; i < 100; i++) s.step(36);
    CHECK(!s.e.settlePending() && !s.c.scaleStopDelayLearned());
    CHECK(s.e.volumeMl() + 2 >= before && s.e.volumeMl() <= before + 1);   // the weight it had (before: 7)
    CHECK(s.e.weighed());
  }

  // ---- a cup lifted and put back at once, during the measure: followed again, the weight is the one of the cup on the scale
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 6000 && s.e.isActive(); i++) s.step(36);
    for (int i = 0; i < 80; i++) s.step(36);
    const float base = s.offset;
    s.offset = base - 8.0f;                                   // a knock: 8 g under for a moment
    for (int i = 0; i < 10; i++) s.step(36);
    s.offset = base;
    for (int i = 0; i < 600 && s.e.settlePending(); i++) s.step(36);   // the measure goes on to its end (SCALE_SETTLE_MS)
    CHECK(!s.e.settlePending() && s.e.weighed() && std::fabs(s.e.volumeMl() - s.cup) <= 1.0f);
  }

  // ---- the scale display: the weight as it is (not from the start of the extraction), negative too; gone after a long gap
  {
    Shot s;
    s.settleScale();
    CHECK(s.c.scaleShown(t) && std::fabs(s.c.scaleGrams() - 150.0f) < 0.05f);
    s.offset = -12.3f;
    for (int i = 0; i < 50; i++) s.step(36);
    CHECK(std::fabs(s.c.scaleGrams() + 12.3f) < 0.05f);
    s.scaleOn = false;
    for (int i = 0; i < 100; i++) s.step(36);                 // 1 s: still shown
    CHECK(s.c.scaleShown(t));
    for (int i = 0; i < 150; i++) s.step(36);
    CHECK(!s.c.scaleShown(t));
  }

  // ---- water at 5 g/s with a scale that lags a lot (the machine of 2026-12-05): the anticipation is not capped too low
  {
    StopDelay d(2.5f, SCALE_STOP_DELAY_MAX_S, SCALE_SETTLE_MS, SCALE_ANTICIPATION_MAX_G);
    CHECK(std::fabs(d.anticipationMl(5.5f) - 13.75f) < 0.01f);
  }

  // ---- the warm up of the cup counts the water, not the weight
  {
    Shot s;
    s.settleScale();
    s.e.startWarm(t, 40);
    CHECK(s.e.isWarming() && !s.e.weighed());
  }

  // ---- a weight that drops for good during the extraction (the scale tared by hand): the flow sensors take over in the end
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 300; i++) s.step(100);
    s.offset -= 150.0f + 20.0f;                               // tared with the cup on it: back to about 0
    for (int i = 0; i < 50; i++) s.step(100);
    CHECK(s.e.weighed() && !s.c.scaleLost());
    for (int i = 0; i < (int)(SCALE_DISTURB_MAX_MS / 10); i++) s.step(100);
    CHECK(!s.e.weighed() && s.c.scaleLost() && s.e.isActive());
  }

  // ---- the cup moved during the extraction (lifted 2 s, a hand pressing 2 s, the app silent 1.5 s): the scale is kept, the stop on
  //      the target as without it
  for (int kind = 0; kind < 3; kind++) {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 500; i++) s.step(36);
    const float base = s.offset;
    if (kind == 0) s.offset = -200.0f;                        // lifted
    if (kind == 1) s.offset = base + 60.0f;                   // pressed
    if (kind == 2) s.scaleOn = false;                         // silent
    for (int i = 0; i < (kind == 2 ? 150 : 200); i++) s.step(36);
    CHECK(s.e.isActive() && s.e.weighed() && !s.c.scaleLost());   // a press must not stop it early
    s.offset = base;
    s.scaleOn = true;
    for (int i = 0; i < 6000 && (s.e.isActive() || s.e.settlePending()); i++) s.step(36);
    printf("disturbed %d: cup %.2f g, result %u for 36\n", kind, s.cup, (unsigned)s.e.volumeMl());
    CHECK(s.e.weighed() && std::fabs(s.e.volumeMl() - s.cup) <= 1.0f);
    CHECK(std::fabs(s.cup - 36.0f) < 3.0f);
    CHECK(s.e.calibratable());
  }

  // ---- the cup put back 20 g heavier (something else on the scale): never followed, the result is the estimate, no calibration
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, 0, 0);
    for (int i = 0; i < 500; i++) s.step(36);
    s.offset += 20.0f;
    for (int i = 0; i < 6000 && (s.e.isActive() || s.e.settlePending()); i++) s.step(36);
    CHECK(s.e.weighed() && !s.c.scaleLost() && !s.e.isActive());
    CHECK(!s.e.calibratable() && !s.c.scaleStopDelayLearned());
    // the estimate (the water): the simulated puck keeps 3 ml/s, far more than a full one, so it ends above the real cup
    CHECK(s.e.volumeMl() >= 30 && s.e.volumeMl() <= 39 && s.e.volumeMl() > s.cup);
  }

  if (fails == 0) printf("test_scale_volume: ALL OK\n");
  return fails ? 1 : 0;
}
