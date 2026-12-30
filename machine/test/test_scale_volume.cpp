// The extraction stopped on the weight of the Bluetooth scale (volume/Scale.h, volume/ScaleVolume.h, ExtractionController).
// Simulated: 5 ml/s of In while the pump runs, of which COFFEE_G_PER_S reach the cup; after the stop the puck still drips DRIP_G in
// half a second or so. The scale gives the weight every 100 ms, SCALE_LAG_MS late, in tenths of a gram, as the Dot does through the app.
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include "src/core/volume/Scale.h"
#include <cstdio>
#include <cmath>
#include "TestSupport.h"
#include "MenuSettings.h"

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
  float coffeeGPerS = COFFEE_G_PER_S;
  bool scaleOn = true;           // the app sends the weights
  float history[400];            // the real weight every 10 ms, for the lag of the scale
  int steps = 0;
  float offset = 150.0f;         // the cup on the scale, not tared: the extraction starts from its weight
  uint32_t firstDropMs = 0;      // nothing reaches the cup before this time of pumping (a real puck: some seconds)
  uint32_t pumpedMs = 0;
  unsigned long tareAt = 0;      // the scale is tared at this time (0: never): from then on it shows the weight since that moment
  float tareLostG = 0;           // what it showed in the cup at that moment: taken into its zero

  Shot() : c(f), e(4, 16, f, c) { e.begin(); c.setLossMl(0); t = 1000; }

  // The weight the app sends now (late by SCALE_LAG_MS, rounded to the tenth), every 100 ms
  void scale() {
    if (!scaleOn || t % 100 != 0) return;
    const int back = (int)(SCALE_LAG_MS / 10);
    const float seen = steps > back ? history[(steps - back) % 400] : history[0];
    if (tareAt != 0 && t >= tareAt) {
      tareAt = 0;
      tareLostG = seen;
      offset = -seen;
    }
    c.sample(roundf((offset + seen) * 10.0f) / 10.0f, t);
  }

  void step(uint16_t target) {
    t += 10;
    if (PUMP == 1) {
      f.in += 5.0f * 0.010f;
      f.rate = 300;
      pumpedMs += 10;
      if (pumpedMs > firstDropMs) cup += coffeeGPerS * 0.010f;
      drip = pumpedMs > firstDropMs ? dripG : 0.0f;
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
  uint16_t preinfusion = 0;      // run(): the pre-infusion of the menu (ml, or PREINFUSION_AUTO)
  int tareAfterMs = -1;          // run(): the machine asks for a tare at the start, and the scale is tared this long after it
  float run(uint16_t target) {
    f.in = f.out = 0; cup = 0; drip = 0;
    for (int i = 0; i < 400; i++) history[i] = 0;
    steps = 0;
    pumpedMs = 0;
    settleScale();
    e.start(t, menu(preinfusion, 0));
    if (tareAfterMs >= 0) {   // as the machine does at the start button: the tare is asked, the pump is already on
      c.expectTare(t);
      tareAt = t + (unsigned long)tareAfterMs;
    }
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

  // ---- no scale: the flow sensors, the cup is In - Out - loss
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
    s.e.start(t, menu(0, 0));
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
    s.e.start(t, menu(0, 0));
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
    s.e.start(t, menu(0, 0));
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
    CHECK(s.e.volumeMl() + 2 >= before && s.e.volumeMl() <= before + 1);   // the weight it had (not the 7 g read on the way down)
    CHECK(s.e.weighed());
  }

  // ---- a cup lifted and put back at once, during the measure: followed again, the weight is the one of the cup on the scale
  {
    Shot s;
    s.settleScale();
    s.f.in = 0; s.cup = 0;
    s.e.start(t, menu(0, 0));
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

  // ---- the water after the stop grows less than the flow: the delay of the scale is the one at 2 g/s, shorter at a faster flow
  {
    StopDelay d(1.2f, SCALE_STOP_DELAY_MAX_S, SCALE_SETTLE_MS, SCALE_ANTICIPATION_MAX_G, SCALE_STOP_FLOW_REF_G_PER_S);
    CHECK(std::fabs(d.anticipationMl(2.0f) - 2.4f) < 0.01f);
    CHECK(std::fabs(d.anticipationMl(0.7f) - 1.28f) < 0.02f);   // (0.84 g with the same delay at any flow)
    CHECK(std::fabs(d.anticipationMl(4.3f) - 3.80f) < 0.02f);   // (5.16 g)
    CHECK(d.anticipationMl(0.0f) == 0.0f && d.anticipationMl(-1.0f) == 0.0f);

    // learned at the same reference: a fast coffee that ends as foreseen moves nothing, one with half a gram more moves it a little
    d.setGain(0.5f);
    const float foreseen = d.anticipationMl(4.3f);
    d.beginSettle(1000, 46.0f, 4.3f, true);
    CHECK(d.settle(1000 + SCALE_SETTLE_MS, 46.0f + foreseen) && !d.takeChanged() && d.seconds() == 1.2f);
    d.beginSettle(1000, 46.0f, 4.3f, true);
    CHECK(d.settle(1000 + SCALE_SETTLE_MS, 46.0f + foreseen + 0.5f) && d.takeChanged());
    CHECK(std::fabs(d.seconds() - (1.2f + 0.5f * 0.5f / (foreseen / 1.2f))) < 0.005f);
  }

  // ---- cups at the usual flow, then a fast one and a very slow one (the water after the stop follows the measured law): both end near
  // the target at once. With the same delay at any flow the fast one ends more than 1 g short
  {
    const float flows[] = {4.3f, 0.7f};
    for (float flow : flows) {
      Shot s;
      const auto coffee = [&s](float gPerS) {
        s.coffeeGPerS = gPerS;
        // the whole of it is the water late in the scale, and the drips
        s.dripG = 1.25f * 2.0f * powf(gPerS / 2.0f, 0.6f) - gPerS * SCALE_LAG_MS / 1000.0f;
        s.run(36);
        return s.cup;
      };
      for (int i = 0; i < 8; i++) coffee(2.0f);
      const float usual = coffee(2.0f), delay = s.c.scaleStopDelaySeconds();
      const float cup = coffee(flow);
      printf("after cups at 2 g/s (%.2f g, delay %.2f s), one at %.1f g/s: %.2f g for 36, delay %.2f s\n", usual, delay, flow, cup, s.c.scaleStopDelaySeconds());
      CHECK(std::fabs(usual - 36.0f) < 0.5f && std::fabs(cup - 36.0f) < 0.5f);
      CHECK(std::fabs(s.c.scaleStopDelaySeconds() - delay) < 0.1f);   // the usual coffees do not pay for it
    }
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
    s.e.start(t, menu(0, 0));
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
    s.e.start(t, menu(0, 0));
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
    s.e.start(t, menu(0, 0));
    for (int i = 0; i < 500; i++) s.step(36);
    s.offset += 20.0f;
    for (int i = 0; i < 6000 && (s.e.isActive() || s.e.settlePending()); i++) s.step(36);
    CHECK(s.e.weighed() && !s.c.scaleLost() && !s.e.isActive());
    CHECK(!s.e.calibratable() && !s.c.scaleStopDelayLearned());
    // the estimate (the water): the simulated puck keeps 3 ml/s, far more than a full one, so it ends above the real cup
    CHECK(s.e.volumeMl() >= 30 && s.e.volumeMl() <= 39 && s.e.volumeMl() > s.cup);
  }

  // ---- ScaleVolume alone: the tare asked at the start arrives after it (the pump does not wait for it). The zero of the cup is taken
  //      again on the tared weight; nothing measured before it is compared with what comes after
  {
    struct Rig {
      FlowSensor f; FlowVolume flow; Scale scale; ScaleVolume v;
      float raw;
      Rig(float start) : flow(f), v(flow, scale), raw(start) {
        t = 100000;
        for (int i = 0; i < 12; i++) weigh(raw);   // the scale is there, the cup on it
        v.begin();
      }
      void weigh(float grams) { t += 100; raw = grams; scale.sample(grams, t); v.update(t); }
      void pass(unsigned long ms) { t += ms; v.update(t); }   // a pass between two weights
    };
    const float LIVE_TOL = 0.001f;

    // the tared weight 300 ms after the start: the cup reads 0 from it, the fall of 120 g is no disturbance
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      r.weigh(120.0f); r.weigh(120.1f);
      CHECK(r.v.tareGrams() == 120.0f && std::fabs(r.v.cupLiveMl(false) - 0.1f) < LIVE_TOL);
      r.weigh(0.0f);
      CHECK(!r.v.disturbed() && r.v.healthy() && r.v.tareGrams() == 0.0f && r.v.cupLiveMl(false) == 0.0f && (int)(r.v.cupMl(false) + 0.5f) == 0);
      CHECK(r.v.cupRateMlPerSec() == 0.0f);
      // the cup fills (0.2 g more every 150 ms): the flow of the weight is made of the weights since the tare alone (with those before it, the window
      // of 1 s would give about -120 g/s), and the cup carried on between two samples never goes back
      float worst = 0.0f, last = 0.0f;
      for (int i = 1; i <= 30; i++) {
        r.weigh(0.2f * i);
        const float rate = r.v.cupRateMlPerSec();
        if (rate < 0.0f || rate > 1.5f) worst = rate;
        CHECK(!r.v.disturbed());
        r.pass(50);
        CHECK(r.v.cupLiveMl(false) >= last - LIVE_TOL && r.v.cupLiveMl(false) <= 0.2f * i + 0.3f);
        last = r.v.cupLiveMl(false);
      }
      CHECK(worst == 0.0f && std::fabs(r.v.cupRateMlPerSec() - 0.2f / 0.150f) < 0.05f && (int)(r.v.cupMl(false) + 0.5f) == 6);
      // only once: the scale tared again later in the window is a weight that falls
      Rig again(120.0f);
      again.v.expectTare(t);
      again.weigh(0.0f); CHECK(again.v.tareGrams() == 0.0f);
      for (int i = 1; i <= 8; i++) again.weigh(0.3f * i);
      again.weigh(0.0f);
      CHECK(again.v.tareGrams() == 0.0f && again.v.cupLiveMl(false) <= 0.0f + LIVE_TOL);   // 2.4 g under what it was: not a new zero
    }
    // the cup put on the scale just before the push (the pump starts at once): the rise of the weight before the start is not a flow
    // into the cup, nothing is anticipated from it
    {
      Rig r(0.0f);
      r.weigh(40.0f); r.weigh(120.0f);
      r.v.begin();
      r.v.expectTare(t);
      r.pass(50);
      CHECK(r.v.cupRateMlPerSec() == 0.0f && r.v.anticipationMl() == 0.0f && r.v.cupLiveMl(false) == 0.0f);
      r.weigh(120.0f); r.weigh(120.0f);
      CHECK(r.v.cupRateMlPerSec() == 0.0f && r.v.anticipationMl() == 0.0f && !r.v.disturbed());
      r.weigh(0.0f); r.weigh(0.0f); r.weigh(0.0f); r.weigh(0.0f);
      CHECK(r.v.tareGrams() == 0.0f && r.v.cupRateMlPerSec() == 0.0f && r.v.anticipationMl() == 0.0f && !r.v.disturbed());
    }
    // the first weight after the tare already holds the drops that fell since: within TARE_ARRIVED_G of 0, it is the zero
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      r.weigh(0.8f);
      CHECK(!r.v.disturbed() && r.v.tareGrams() == 0.8f && r.v.cupLiveMl(false) == 0.0f);
    }
    // late in the window (1.9 s), and a scale that was under 0 (something taken off it before the start): a rise to 0 is the tare too
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      for (int i = 0; i < 18; i++) r.weigh(120.0f);
      r.weigh(0.1f);
      CHECK(!r.v.disturbed() && r.v.tareGrams() == 0.1f);
      Rig under(-30.0f);
      under.v.expectTare(t);
      under.weigh(-30.0f); under.weigh(0.0f);
      CHECK(!under.v.disturbed() && under.v.tareGrams() == 0.0f && under.v.cupLiveMl(false) == 0.0f);
    }
    // a weight on its way down (a scale that shows one) starts a disturbance; the tared weight that follows ends it, as the zero
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      r.weigh(120.0f); r.weigh(60.0f);
      CHECK(r.v.disturbed() && r.v.tareGrams() == 120.0f);
      r.weigh(0.0f);
      CHECK(!r.v.disturbed() && !r.v.estimated() && r.v.tareGrams() == 0.0f && r.v.cupLiveMl(false) == 0.0f);
      for (int i = 1; i <= 12; i++) { r.weigh(0.2f * i); CHECK(!r.v.disturbed()); }
      CHECK(std::fabs(r.v.cupRateMlPerSec() - 2.0f) < 0.1f);
    }
    // a fall that does not end near 0 (the cup taken halfway) is not the tare: disturbed, the zero stays
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      r.weigh(120.0f); r.weigh(60.0f); r.weigh(60.0f); r.weigh(60.0f);
      CHECK(r.v.disturbed() && r.v.tareGrams() == 120.0f);
    }
    // no tare was asked: a weight that falls to 0 is the cup taken away, as ever
    {
      Rig r(120.0f);
      r.weigh(120.0f); r.weigh(0.0f);
      CHECK(r.v.disturbed() && r.v.tareGrams() == 120.0f);
    }
    // the tare never comes: nothing changes, the zero is the weight at the start
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      for (int i = 1; i <= 40; i++) { r.weigh(120.0f + 0.2f * i); CHECK(!r.v.disturbed()); }
      CHECK(r.v.tareGrams() == 120.0f && (int)(r.v.cupMl(false) + 0.5f) == 8 && std::fabs(r.v.cupRateMlPerSec() - 2.0f) < 0.1f);
    }
    // the tare comes after the window: the cup taken away (disturbed, the cup estimated; lost after SCALE_DISTURB_MAX_MS)
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      for (uint32_t i = 0; i < TARE_WINDOW_MS / 100; i++) r.weigh(120.0f);
      r.weigh(0.0f);
      CHECK(r.v.disturbed() && r.v.healthy() && r.v.tareGrams() == 120.0f && r.v.cupLiveMl(false) == 0.0f);
      for (uint32_t i = 0; i <= SCALE_DISTURB_MAX_MS / 100; i++) r.weigh(0.0f);
      CHECK(!r.v.healthy());
    }
    // a light cup (0.8 g: a tare is asked from TARE_ZERO_G): its noise is not a tare, the real one is
    {
      Rig r(0.8f);
      r.v.expectTare(t);
      r.weigh(0.9f); r.weigh(0.6f); r.weigh(0.8f);
      CHECK(r.v.tareGrams() == 0.8f && !r.v.disturbed());
      r.weigh(0.0f);
      CHECK(r.v.tareGrams() == 0.0f && r.v.cupLiveMl(false) == 0.0f && !r.v.disturbed());
    }
    // the pump stopped before the tare came (a second push): the measure after the stop is not re-zeroed, the fall ends it and the
    // result stays the last good weight
    {
      Rig r(120.0f);
      r.v.expectTare(t);
      r.weigh(120.3f);
      r.v.beginSettle(t, 0.0f, 0.0f, true);
      r.weigh(0.0f);
      CHECK(r.v.tareGrams() == 120.0f && r.v.settle(t) && !r.v.settlePending());
      r.weigh(0.0f);
      CHECK((int)(r.v.cupMl(false) + 0.5f) == 0 && std::fabs(r.v.cupLiveMl(false) - 0.3f) < LIVE_TOL);
    }
  }

  // ---- the same through the extraction: started on a cup of 150 g that is tared a moment later, it stops on the target WEIGHT as a
  //      twin that started on a scale at 0 does (nothing falls into the cup for the first seconds, as with a real puck)
  {
    Shot zero;
    zero.offset = 0.0f; zero.firstDropMs = 3000;
    const float zeroAtStop = zero.run(36);
    CHECK(zero.e.weighed() && zero.e.endReason() == END_TARGET && std::fabs(zero.e.volumeMl() - zero.cup) <= 0.6f);

    const int after[3] = { 300, 1500, 1900 };
    for (int k = 0; k < 3; k++) {
      Shot s;
      s.firstDropMs = 3000; s.tareAfterMs = after[k];
      const float atStop = s.run(36);
      printf("tare %4d ms after the start: cup %.2f g (twin from 0: %.2f g), result %u (twin %u)\n", after[k], s.cup, zero.cup,
             (unsigned)s.e.volumeMl(), (unsigned)zero.e.volumeMl());
      CHECK(s.offset == 0.0f && s.tareLostG == 0.0f);                 // (the scale was tared, with nothing in the cup yet)
      CHECK(s.e.weighed() && !s.c.scaleLost() && !s.c.estimated() && s.e.endReason() == END_TARGET && s.e.calibratable());
      CHECK(std::fabs(atStop - zeroAtStop) <= 0.05f && std::fabs(s.cup - zero.cup) <= 0.05f && s.e.volumeMl() == zero.e.volumeMl());
      CHECK(s.c.scaleStopDelayLearned() && s.c.scaleStopDelaySeconds() == zero.c.scaleStopDelaySeconds());   // and learns the same
    }

    // the tare never comes: the zero stays the weight at the start, the same cup again
    {
      Shot s;
      s.firstDropMs = 3000;
      s.e.start(t, menu(0, 0));   // (run() below starts it again: the scale must be asked without ever being tared)
      s.e.stop(EXTRACTION_FINISHED);
      s.tareAfterMs = 1 << 30;
      const float atStop = s.run(36);
      CHECK(s.offset == 150.0f && s.e.weighed() && !s.c.scaleLost() && s.e.endReason() == END_TARGET);
      CHECK(std::fabs(atStop - zeroAtStop) <= 0.05f && s.e.volumeMl() == zero.e.volumeMl());
    }

    // the tare comes after the window: the cup taken away. The extraction goes on with the estimate (a short one ends on it, and
    // calibrates nothing), then with the flow sensors
    {
      Shot s;
      s.firstDropMs = 3000; s.tareAfterMs = (int)TARE_WINDOW_MS + 500;
      s.run(36);
      CHECK(s.offset == 0.0f && s.e.weighed() && s.c.estimated() && !s.e.calibratable() && s.e.endReason() == END_TARGET);
      Shot longer;
      longer.firstDropMs = 3000; longer.tareAfterMs = (int)TARE_WINDOW_MS + 500;
      longer.run(80);
      CHECK(longer.offset == 0.0f && !longer.e.weighed() && longer.c.scaleLost() && longer.e.endReason() == END_TARGET);
    }

    // What is lost: the coffee that fell before the tared weight arrived is not counted (the scale took it into its zero). Water
    // without a puck falls from the start: the cup ends over the target by what the scale showed when it was tared, and by nothing
    // more; that cannot be more than the flow for TARE_WINDOW_MS.
    {
      Shot plain;
      plain.offset = 0.0f;
      plain.run(36);
      Shot s;
      s.tareAfterMs = 1500;
      s.run(36);
      printf("water from the start, tare after 1.5 s: %.2f g not counted, cup %.2f g (%.2f g from 0), result %u\n", s.tareLostG, s.cup,
             plain.cup, (unsigned)s.e.volumeMl());
      CHECK(s.e.weighed() && !s.c.scaleLost() && s.e.endReason() == END_TARGET);
      CHECK(s.tareLostG > 1.5f && s.tareLostG <= COFFEE_G_PER_S * TARE_WINDOW_MS / 1000.0f);
      CHECK(std::fabs((s.cup - plain.cup) - s.tareLostG) <= 0.3f);
      CHECK(std::fabs(s.e.volumeMl() - (s.cup - s.tareLostG)) <= 0.6f);
    }
  }

  // ---- the target WEIGHT reached during an "Auto" pre-infusion (nothing resists): the extraction ends there, by the anticipation of the
  //      scale, and nothing is learned from it
  {
    Shot s;
    s.preinfusion = PREINFUSION_AUTO;
    const float atStop = s.run(36);
    CHECK(s.e.weighed() && s.e.endReason() == END_TARGET && s.e.endPhase() == EXTRACTION_PREINFUSION && PUMP == 0);
    CHECK(atStop < 36.0f && atStop > 36.0f - SCALE_STOP_DELAY_DEFAULT_S * COFFEE_G_PER_S - 1.0f);
    for (int i = 0; i < 800; i++) s.step(36);   // the last drops
    CHECK(!s.e.calibratable() && !s.c.scaleStopDelayLearned() && s.c.scaleStopDelaySeconds() == SCALE_STOP_DELAY_DEFAULT_S);
  }

  // ---- the cup taken for one second while the puck fills (free flow, nothing in the cup yet), a small target and a long delay learned:
  //      the water that fills the puck is not a flow into the cup, its anticipation must not end the extraction with an empty cup
  for (int kind = 0; kind < 3; kind++) {
    Shot s;
    s.c.setLossMl(45.0f);
    s.c.setScaleStopDelaySeconds(3.5f);   // 17.5 g at the 5 ml/s of the free flow: over the target
    s.firstDropMs = 9000;
    s.settleScale();
    s.e.start(t, menu(kind == 0 ? PREINFUSION_AUTO : kind == 1 ? PREINFUSION_MAX_ML : 0, 0));
    for (int i = 0; i < 6000 && s.e.isActive(); i++) {
      if (i == 200) s.offset -= 150.0f;
      if (i == 300) s.offset += 150.0f;
      s.step(15);
    }
    CHECK(s.e.weighed() && s.e.endReason() == END_TARGET);
    CHECK(s.pumpedMs > s.firstDropMs && s.cup > 5.0f);
  }

  if (fails == 0) printf("test_scale_volume: ALL OK\n");
  return fails ? 1 : 0;
}
