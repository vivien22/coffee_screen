// The stop delay is learned on "Ascaso" with a flow limit as without: one delay, that follows the settings in use (decided by the user
// 2026-12-23, see ExtractionController::finish()). Only a flow too weak at the stop teaches nothing.
// The water is simulated: 5 ml of In per second of ON pump, and a tail of 2.7 ml after the stop (as in test_anticipation).
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include <cmath>
#include "src/common/model/ShotProfile.h"
#include "TestSupport.h"

#define PUMP pins[4]

struct Water {
  FlowSensor f;
  CupCounter c;
  ExtractionController e;
  float tail = 0;
  bool pumping = false;
  float mlPerS = 5.0f;   // the flow the sensor reports, whatever the level of the pump

  Water() : c(f), e(4, 16, f, c) { e.begin(); c.setLossMl(0); t = 1000; }

  // 10 ms of time
  void step(uint16_t target) {
    t += 10;
    if (PUMP == 1) {
      f.in += mlPerS * 0.010f;
      tail = 2.7f;
      pumping = true;
    } else if (pumping) {
      const float d = tail < 0.020f ? tail : 0.020f;
      f.in += d;
      tail -= d;
    }
    f.rate = e.isActive() ? mlPerS * 60.0f : 0.0f;
    e.update(t, target);
  }

  void run(uint16_t target) {
    f.in = 0; f.out = 0; tail = 0;
    e.start(t, 0, 0);
    for (int i = 0; i < 9000 && (e.isActive() || e.settlePending()); i++) {
      step(target);
    }
  }
};

int main() {
  // ---- the level of the pump: the one of the phase in the profile (pre-infusion, RUNNING without a limit), 0 when off
  {
    Water w;
    w.e.setFlowLimit(0.0f);
    w.f.in = 0;
    w.e.start(t, 5, 0);
    const ShotProfile profile = makeAutoProfile(5, 5, 0.0f);   // 3 phases: pre-infusion, wait, extraction
    CHECK(w.e.state() == EXTRACTION_PREINFUSION && w.e.pumpLevel() == profile.phases[0].pump.level && PUMP == 1);
    for (int i = 0; i < 2000 && w.e.state() == EXTRACTION_PREINFUSION; i++) w.step(100);
    CHECK(w.e.state() == EXTRACTION_RUNNING && w.e.pumpLevel() == profile.phases[2].pump.level);
    w.e.stop(EXTRACTION_FINISHED);
    CHECK(w.e.pumpLevel() == 0 && PUMP == 0);
  }

  // ---- the same extraction teaches the same delay without a limit and under one; the next one, in the other mode, goes on from it
  float learned[2];
  for (const bool limited : {false, true}) {
    Water w;
    w.e.setFlowLimit(limited ? 2.0f : 0.0f);
    w.run(30);
    CHECK(w.e.state() == EXTRACTION_FINISHED && w.c.stopDelayLearned());
    learned[limited] = w.c.stopDelaySeconds();
    CHECK(learned[limited] != STOP_DELAY_DEFAULT_S);

    w.e.setFlowLimit(limited ? 0.0f : 2.0f);
    w.run(30);
    CHECK(w.c.stopDelayLearned() && fabsf(w.c.stopDelaySeconds() - 0.54f) < fabsf(learned[limited] - 0.54f));   // (2.7 ml at 5 ml/s)
  }
  CHECK(learned[0] == learned[1]);

  // ---- a stop under STOP_LEARN_MIN_ML_PER_S, limit or not: nothing is learned
  for (const float limit : {0.0f, 1.5f}) {
    Water w;
    w.mlPerS = STOP_LEARN_MIN_ML_PER_S - 0.5f;
    w.e.setFlowLimit(limit);
    w.run(30);
    CHECK(w.e.state() == EXTRACTION_FINISHED && !w.c.stopDelayLearned() && w.c.stopDelaySeconds() == STOP_DELAY_DEFAULT_S);
  }

  if (fails == 0) printf("test_flow_limit_learning: ALL OK\n");
  return fails ? 1 : 0;
}
