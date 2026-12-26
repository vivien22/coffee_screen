// WaterEnd (the prediction) and ExtractionController::waterEnding(): when the heater is told that the water is about to stop
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include "TestSupport.h"
#include "MenuSettings.h"

// One extraction at a constant flow (ml/s), a pass every 50 ms: when it ended and for how long it had been said before (s, 0 = never)
static float flowing(ExtractionController &e, FlowSensor &f, uint16_t target, float mlPerSec, float &end, int &changes, float maxSeconds = 100) {
  const uint32_t start = t; float since = -1; bool was = false; changes = 0;
  while (e.isActive() && t - start < maxSeconds * 1000) {
    t += 50; f.in += mlPerSec * 0.05f; f.rate = mlPerSec * 60;
    const bool active = e.waterEnding(); e.update(t, target);
    if (e.isActive() && e.waterEnding() != was) { was = e.waterEnding(); changes++; since = was ? (t - start) / 1000.0f : -1; }
    (void)active;
  }
  end = (t - start) / 1000.0f;
  return since < 0 ? 0 : end - since;
}

int main() {
  // ---- the prediction alone
  { WaterEnd w; for (int i = 0; i < 80; i++) w.step(40, 2, -1); CHECK(!w.ending());      // 20 s left
    w.step(11.5f, 2, -1); CHECK(w.ending());                                             // under 6 s
    w.step(14, 2, -1); CHECK(w.ending());                                                // it goes back to 7 s: still ending
    w.step(17, 2, -1); CHECK(!w.ending());                                               // over 8 s: the water goes on after all
    w.step(11.5f, 2, -1); CHECK(w.ending()); w.reset(); CHECK(!w.ending()); }
  { WaterEnd w; for (int i = 0; i < 200; i++) w.step(1, 0.2f, -1); CHECK(!w.ending()); }  // hardly any flow: no prediction
  { WaterEnd w; for (int i = 0; i < 200; i++) w.step(-1, 5, -1); CHECK(!w.ending()); }    // nothing says when it ends
  { WaterEnd w; w.step(-1, 0, 6.5f); CHECK(!w.ending()); w.step(-1, 0, 5.9f); CHECK(w.ending()); }   // a time needs no flow
  { WaterEnd w; for (int i = 0; i < 80; i++) w.step(100, 2, 5); CHECK(w.ending()); }      // the nearer of the two

  float end; int changes;
  // ---- an AUTO extraction: 6 s before its target volume, once
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; e.start(t, menu(0, 0));
    const float before = flowing(e, f, 60, 2.5f, end, changes);
    CHECK(e.state() == EXTRACTION_FINISHED && before > 5.4f && before < 6.6f && changes == 1 && !e.waterEnding()); }
  // ---- in the pre-infusion and its wait never, even with a target already near
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; e.start(t, menu(40, 3)); bool said = false; int seen = 0;
    for (int i = 0; i < 400 && e.state() != EXTRACTION_RUNNING; i++) { t += 50; if (e.state() == EXTRACTION_PREINFUSION) { f.in += 0.2f; f.rate = 240; } else f.rate = 0;
      e.update(t, 12); if (e.state() != EXTRACTION_RUNNING) { said |= e.waterEnding(); seen++; } }
    CHECK(seen > 100 && !said); }
  // ---- a pause for lack of water: not ending meanwhile, judged afresh after it
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; e.start(t, menu(0, 0));
    while (!e.waterEnding() && e.isActive()) { t += 50; f.in += 0.125f; f.rate = 150; e.update(t, 60); }
    CHECK(e.waterEnding());
    for (int i = 0; i < 200 && !e.paused(); i++) { t += 50; f.rate = 0; e.update(t, 60); }
    CHECK(e.paused() && !e.waterEnding() && e.inflowMlPerSec() == 0);
    e.resume(t); CHECK(!e.waterEnding());
    flowing(e, f, 60, 2.5f, end, changes); CHECK(e.state() == EXTRACTION_FINISHED && changes == 1); }
  // ---- "Manual": only the user knows; "Time": 6 s before its time, whatever the flow
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; e.startManual(t, makeManualProfile());
    CHECK(flowing(e, f, 5, 2.5f, end, changes, 40) == 0 && changes == 0 && e.isActive()); }
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; ShotProfile p = makeManualProfile(); p.phases[0].durationSeconds = 25;
    e.startManual(t, p); const float before = flowing(e, f, 5, 2.5f, end, changes);
    CHECK(end > 24.5f && end < 25.5f && before > 5.5f && before < 6.5f && changes == 1); }
  // ---- the flush: never; the warm up of the cup: 3 s before its volume, once
  { FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000; e.startFlush(t, 8);
    CHECK(flowing(e, f, 5, 5, end, changes) == 0 && changes == 0 && !e.isActive());
    e.startWarm(t, 60); const float before = flowing(e, f, 5, 5, end, changes);
    CHECK(before > 2.5f && before < 3.5f && changes == 1 && !e.isActive() && !e.waterEnding()); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
