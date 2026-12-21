// The "Auto" pre-infusion (asked by the user 2026-12-05): the setting PREINFUSION_AUTO makes a pre-infusion that ends when the puck
// resists (the flow In - Out drops, control/PuckResistance.h); at its timeout the extraction goes on without the wait. The detector alone, the profile, and whole
// extractions with the mock flow sensor (rates in ml/min).
#include <cstdio>
#include "src/common/config/Config.h"
#include "src/core/control/PuckResistance.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "src/user/ui/ParameterEditor.h"
#include "TestSupport.h"

// One pass every 100 ms until `until`: the pump sends inMlPerS through In and outMlPerS through Out
static void run(ExtractionController &e, FlowSensor &f, uint32_t until, float inMlPerS, float outMlPerS) {
  while (t < until) {
    t += 100;
    f.in += inMlPerS / 10.0f;
    f.out += outMlPerS / 10.0f;
    f.rate = inMlPerS * 60.0f;
    f.outRate = outMlPerS * 60.0f;
    e.update(t, 40);
    if (e.state() != EXTRACTION_PREINFUSION) {
      return;
    }
  }
}

int main() {
  // ---- the detector alone
  {
    PuckResistance p;
    p.begin(0);
    CHECK(!p.tick(1000, 0.5f));                 // the pump starts: not judged, even a low flow
    CHECK(!p.tick(2000, 5.0f) && p.peak() == 5.0f);
    CHECK(!p.tick(2500, 4.5f));                 // 90 %: the puck still takes the water
    CHECK(!p.tick(3000, 3.9f));                 // under 80 %: not yet confirmed
    CHECK(!p.tick(3150, 4.5f));                 // a short dip is forgotten
    CHECK(!p.tick(3500, 2.0f));
    CHECK(!p.tick(3700, 2.0f));
    CHECK(p.tick(3800, 2.0f));                  // 300 ms under 80 %: the puck resists
  }
  {
    PuckResistance p;                           // the pump hardly runs: no resistance seen in a weak flow
    p.begin(0);
    CHECK(!p.tick(2000, 0.8f) && !p.tick(3000, 0.1f) && !p.tick(5000, 0.0f));
  }

  // ---- the profile: "Auto" replaces the pumped volume, its duration is the timeout
  {
    const ShotProfile p = makeAutoProfile(PREINFUSION_AUTO, 5, 0.0f, 0, 45);
    CHECK(p.phaseCount == 3 && p.phases[0].pumpRuns());
    CHECK(p.phases[0].find(PROFILE_TARGET_PUMPED) == 0 && p.phases[0].find(PROFILE_TARGET_RESISTANCE) != 0);
    CHECK(p.phases[0].durationSeconds == 45);
    CHECK(p.phases[1].durationSeconds == 5 && p.phases[2].kind == PROFILE_KIND_BREW);
    // 1 ml is a volume, and Off removes the pre-infusion and the wait
    const ShotProfile one = makeAutoProfile(1, 5, 0.0f);
    CHECK(one.phases[0].find(PROFILE_TARGET_PUMPED)->value == 1.0f && one.phases[0].find(PROFILE_TARGET_RESISTANCE) == 0);
    CHECK(makeAutoProfile(0, 5, 0.0f).phaseCount == 1);
  }

  // ---- the notches of the encoder: Off, Auto, 1 ml, 2 ml... 50 ml
  {
    Settings s = {}; s.profile = profileIndexOfSlot(0);
    ParameterEditor editor;
    editor.begin(s);
    editor.select(PARAMETER_PREINFUSION);
    CHECK(!editor.adjust(-1, false));
    editor.adjust(1, false);   CHECK(editor.settings().preinfusion == PREINFUSION_AUTO);
    editor.adjust(1, false);   CHECK(editor.settings().preinfusion == 1);
    editor.adjust(1, false);   CHECK(editor.settings().preinfusion == 2);
    editor.adjust(-2, false);  CHECK(editor.settings().preinfusion == PREINFUSION_AUTO);
    editor.adjust(-1, false);  CHECK(editor.settings().preinfusion == 0);
    editor.adjust(100, false); CHECK(editor.settings().preinfusion == PREINFUSION_MAX_ML);
    CHECK(!editor.adjust(1, false));
  }

  // ---- an extraction: free flow into the puck, then the OPV opens (In drops, Out appears): the wait starts
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPreinfusionTimeout(60);
    e.start(0, PREINFUSION_AUTO, 3);
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionMlLeft() == 0);
    run(e, f, 8000, 5.0f, 0.0f);                      // 8 s of free flow: the puck takes 40 ml
    CHECK(e.state() == EXTRACTION_PREINFUSION);
    CHECK(e.preinfusionMlLeft() >= 38 && e.preinfusionMlLeft() <= 40);   // the water sent, counting up
    run(e, f, 8300, 3.0f, 2.0f);                      // the puck resists: 1 ml/s stays, not yet confirmed
    CHECK(e.state() == EXTRACTION_PREINFUSION);
    run(e, f, 10000, 3.0f, 2.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t <= 8700);
    CHECK(e.endReason() == END_NONE);
  }

  // ---- the puck never resists (the OPV pressure is not reached): the timeout goes on with the extraction, without the wait, up to the target
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPreinfusionTimeout(20);
    e.start(0, PREINFUSION_AUTO, 3);
    run(e, f, 25000, 2.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_RUNNING && t >= 20000 && t <= 20100);   // not the wait, not a stop
    CHECK(pins[4] == HIGH && pins[16] == HIGH && e.endReason() == END_NONE);   // pump on, valve open
    while (e.state() == EXTRACTION_RUNNING && t < 100000) {   // the water goes on: the target volume (40 ml in the cup) ends it
      t += 100; f.in += 0.3f; f.rate = 180.0f; e.update(t, 40);
    }
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.endPhase() == EXTRACTION_RUNNING);
    CHECK(e.completed() && e.degraded() && !e.calibratable());   // the puck did not resist: no CAL
  }

  // ---- one timeout for both: without a setting the 30 s of the profile; the setting replaces it, in volume as in "Auto"
  {
    CHECK(profilePreinfusionTimeoutSeconds() == 30);
    CHECK(makeAutoProfile(PREINFUSION_AUTO, 5, 0.0f).phases[0].durationSeconds == 30);
    CHECK(makeAutoProfile(10, 5, 0.0f).phases[0].durationSeconds == 30);
    CHECK(makeAutoProfile(10, 5, 0.0f, 0, 45).phases[0].durationSeconds == 45);
  }

  // ---- in volume, the timeout still goes on to the next phase
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPreinfusionTimeout(10);
    e.start(0, 50, 3);                                // 50 ml never reached at 1 ml/s
    run(e, f, 15000, 1.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t >= 10000 && t <= 10100);
  }

  if (fails == 0) {
    printf("test_puck_resistance: ALL OK\n");
  }
  return fails;
}
