// The "Auto" pre-infusion (asked by the user 2026-12-05): the setting PREINFUSION_AUTO makes a pre-infusion that ends when the puck
// resists (the pressure rises, or without it the flow In - Out drops, control/PuckResistance.h); at its timeout the extraction goes on without the wait. The detector alone, the profile, and whole
// extractions with the mock flow sensor (rates in ml/min).
#include <cstdio>
#include <cstring>
#include "src/common/config/Config.h"
#include "src/core/control/PuckResistance.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "src/user/ui/ParameterEditor.h"
#include "TestSupport.h"
#include "MenuSettings.h"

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

static const ShotProfile *profileWithId(const char *id) {
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (strcmp(profileAt(i).id, id) == 0) {
      return &profileAt(i);
    }
  }
  return 0;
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

  // ---- the detector with a pressure: 2 bar held, whatever the flow does
  {
    PuckResistance p;
    p.begin(0);
    CHECK(!p.tick(1000, 5.0f, 5.0f, true) && !p.tick(1900, 5.0f, 5.0f, true));   // the first 2 s are not judged
    CHECK(!p.tick(2500, 5.0f, 1.99f, true));
    CHECK(!p.tick(2600, 5.0f, 3.0f, true) && !p.tick(2800, 5.0f, 3.0f, true));   // a spike of 200 ms...
    CHECK(!p.tick(2900, 5.0f, 1.0f, true));                                      // ...is forgotten
    CHECK(!p.tick(3000, 5.0f, 2.0f, true) && !p.tick(3290, 5.0f, 2.1f, true));
    CHECK(p.tick(3300, 5.0f, 2.1f, true));                                       // 300 ms at 2 bar or more, the flow never dropped
  }
  {
    PuckResistance p;                           // the flow drops (the pump was lowered) without a pressure: not the puck
    p.begin(0);
    CHECK(!p.tick(2000, 5.0f, 0.5f, true) && !p.tick(3000, 1.0f, 0.5f, true) && !p.tick(5000, 1.0f, 0.5f, true));
    // the transducer fails: the flow judges, against the highest one seen before, and its confirmation starts now
    CHECK(!p.tick(5100, 1.0f, 0.0f, false) && !p.tick(5300, 1.0f, 0.0f, false) && p.tick(5400, 1.0f, 0.0f, false));
  }
  {
    PuckResistance p;                           // the signal changes while the pressure is being confirmed: counted again
    p.begin(0);
    CHECK(!p.tick(2000, 5.0f, 0.5f, true) && !p.tick(3000, 1.0f, 3.0f, true) && !p.tick(3200, 1.0f, 0.0f, false));
    CHECK(!p.tick(3400, 1.0f, 0.0f, false) && p.tick(3500, 1.0f, 0.0f, false));
  }

  // ---- the profile: "Auto" replaces the pumped volume, its duration is the timeout
  {
    const ShotProfile p = makeAutoProfile(menu(PREINFUSION_AUTO, 5, 0.0f, 0, 45));
    CHECK(p.phaseCount == 3 && p.phases[0].pumpRuns());
    CHECK(p.phases[0].find(PROFILE_TARGET_PUMPED) == 0 && p.phases[0].find(PROFILE_TARGET_RESISTANCE) != 0);
    CHECK(p.phases[0].durationSeconds == 45);
    CHECK(p.phases[1].durationSeconds == 5 && p.phases[2].kind == PROFILE_KIND_BREW);
    // 1 ml is a volume, and Off removes the pre-infusion and the wait
    const ShotProfile one = makeAutoProfile(menu(1, 5, 0.0f));
    CHECK(one.phases[0].find(PROFILE_TARGET_PUMPED)->value == 1.0f && one.phases[0].find(PROFILE_TARGET_RESISTANCE) == 0);
    CHECK(makeAutoProfile(menu(0, 5, 0.0f)).phaseCount == 1);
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
    e.start(0, menu(PREINFUSION_AUTO, 3, 0.0f, 0, 60));
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionTenths() == 0);
    run(e, f, 8000, 5.0f, 0.0f);                      // 8 s of free flow: the puck takes 40 ml
    CHECK(e.state() == EXTRACTION_PREINFUSION);
    CHECK(e.preinfusionTenths() >= 380 && e.preinfusionTenths() <= 400);   // the water sent, counting up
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
    e.start(0, menu(PREINFUSION_AUTO, 3, 0.0f, 0, 20));
    run(e, f, 25000, 2.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_RUNNING && t >= 20000 && t <= 20100);   // not the wait, not a stop
    CHECK(pins[4] == HIGH && pins[16] == HIGH && e.endReason() == END_NONE);   // pump on, valve open
    while (e.state() == EXTRACTION_RUNNING && t < 100000) {   // the water goes on: the target volume (40 ml in the cup) ends it
      t += 100; f.in += 0.3f; f.rate = 180.0f; e.update(t, 40);
    }
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.endPhase() == EXTRACTION_RUNNING);
    CHECK(e.degraded() && !e.calibratable());   // the puck did not resist: no CAL
  }

  // ---- an extraction with a pressure: it ends the pre-infusion while the flow is still free, then the wait
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(PREINFUSION_AUTO, 3));
    e.setPressure(0.2f, 0.0f, true);
    run(e, f, 5000, 5.0f, 0.0f);
    e.setPressure(2.5f, 0.0f, true);            // a spike of 200 ms
    run(e, f, 5200, 5.0f, 0.0f);
    e.setPressure(0.2f, 0.0f, true);
    run(e, f, 6000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION);
    e.setPressure(2.5f, 0.0f, true);
    run(e, f, 8000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t == 6400);   // seen at 6100, held 300 ms
    CHECK(e.endReason() == END_NONE && !e.degraded() && pins[4] == LOW && pins[16] == HIGH);
  }

  // ---- a pressure that stays low: the drop of the flow does not end it, the timeout does, as without a pressure
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(PREINFUSION_AUTO, 3, 0.0f, 0, 20));
    e.setPressure(1.5f, 0.0f, true);
    run(e, f, 5000, 5.0f, 0.0f);
    run(e, f, 25000, 1.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_RUNNING && t >= 20000 && t <= 20100 && e.degraded());
  }

  // ---- a puck that lets everything through: the target reached during the pre-infusion ends the extraction there, "Auto" or in volume
  for (int kind = 0; kind < 2; kind++) {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(kind == 0 ? PREINFUSION_AUTO : PREINFUSION_MAX_ML, 3, 0.0f, 0, 60));
    c.setLossMl(5.0f);
    run(e, f, 60000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.endPhase() == EXTRACTION_PREINFUSION);
    CHECK(pins[4] == LOW && pins[16] == LOW);                                  // pump off, valve closed
    const float stopsAt = 40.0f - STOP_DELAY_DEFAULT_S * 5.0f;                 // before the target, by the stop delay, as the main phase does
    CHECK(e.volumeMl() >= (uint16_t)stopsAt && e.volumeMl() <= (uint16_t)stopsAt + 1);

    // the water that comes after the stop teaches nothing, and no CAL
    CHECK(!e.settlePending() && !e.calibratable());
    f.rate = 0.0f;
    for (int i = 0; i < 80; i++) { t += 100; f.in += 0.05f; e.update(t, 40); }
    CHECK(!c.stopDelayLearned() && c.stopDelaySeconds() == STOP_DELAY_DEFAULT_S && !e.calibratable());
  }

  // ---- the target reached in the wait, by water that still comes: the same end
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(30, 20));
    c.setLossMl(0.0f);
    run(e, f, 60000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT);
    f.rate = 60.0f;
    while (e.state() == EXTRACTION_PREINFUSION_WAIT && t < 60000) { t += 100; f.in += 0.1f; e.update(t, 40); }
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.endPhase() == EXTRACTION_PREINFUSION_WAIT);
    CHECK(!e.settlePending() && !e.calibratable() && pins[16] == LOW);
  }

  // ---- which phase ends on the volume: a pre-infusion on the one of the main phase that follows, a main phase on its own only
  {
    ShotProfile p = makeAutoProfile(menu(PREINFUSION_AUTO, 5, 0.0f));
    ProfileTarget *main = p.phases[2].find(PROFILE_TARGET_VOLUMETRIC);
    CHECK(main && p.volumeTarget(0) == main && p.volumeTarget(1) == main && p.volumeTarget(2) == main);
    p.phases[1].kind = PROFILE_KIND_BREW;
    CHECK(p.volumeTarget(1) == 0);
    ShotProfile manual = makeManualProfile();
    CHECK(manual.volumeTarget(0) == 0);
  }

  // ---- one timeout for both: without a setting the 30 s of the profile; the setting replaces it, in volume as in "Auto"
  {
    CHECK(profilePreinfusionTimeoutSeconds() == 30);
    CHECK(makeAutoProfile(menu(PREINFUSION_AUTO, 5, 0.0f)).phases[0].durationSeconds == 30);
    CHECK(makeAutoProfile(menu(10, 5, 0.0f)).phases[0].durationSeconds == 30);
    CHECK(makeAutoProfile(menu(10, 5, 0.0f, 0, 45)).phases[0].durationSeconds == 45);
  }

  // ---- in volume, the timeout still goes on to the next phase
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(50, 3, 0.0f, 0, 10));             // 50 ml never reached at 1 ml/s
    run(e, f, 15000, 1.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t >= 10000 && t <= 10100);
  }

  // ---- the same target written in the JSON of a profile that does NOT take the settings of the menu ("resistance"): Adaptive with its
  //      first phase ended by the puck and a soak (pump off) after it
  const ProfileTarget resistance = {PROFILE_TARGET_RESISTANCE, PROFILE_OP_GTE, 0.0f};
  ShotProfile json = *profileWithId("adaptive");
  CHECK(!json.menu);
  json.phases[0].pump = {PROFILE_PUMP_LEVEL, 100, 0.0f, 0.0f};
  json.phases[0].durationSeconds = 20;
  json.phases[0].targetCount = 1;
  json.phases[0].targets[0] = resistance;
  json.phases[1].pump = {PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f};
  json.phases[1].targetCount = 0;
  CHECK(json.phases[0].requiredSensors() == 0);   // without a pressure the flow tells it

  // the pressure held 300 ms ends it, then the soak; a pressure in the first 2 s does not
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.startProfile(0, json);
    e.setPressure(2.5f, 0.0f, true);
    run(e, f, 1500, 5.0f, 0.0f);
    e.setPressure(0.2f, 0.0f, true);
    run(e, f, 6000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionProgress(t) < 0.0f);
    e.setPressure(2.0f, 0.0f, true);
    run(e, f, 8000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t == 6400 && !e.degraded());
  }

  // its timeout: on to the extraction without the soak, up to the target; no CAL
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    ShotProfile p = json;
    p.phases[2] = p.phases[4];                                       // a main phase simple to feed: a level, up to the volume
    p.phases[2].pump = {PROFILE_PUMP_LEVEL, 100, 0.0f, 0.0f};
    p.phaseCount = 3;
    e.startProfile(0, p);
    e.setPressure(0.5f, 0.0f, true);
    run(e, f, 25000, 2.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_RUNNING && t >= 20000 && t <= 20100 && e.degraded());
    while (e.state() == EXTRACTION_RUNNING && t < 100000) {
      t += 100; f.in += 0.3f; f.rate = 180.0f; e.update(t, 40);
    }
    CHECK(e.endReason() == END_TARGET && e.endPhase() == EXTRACTION_RUNNING && !e.calibratable());
  }

  // another target of the same phase comes first: a normal end, the soak is done
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    ShotProfile p = json;
    p.phases[0].targetCount = 2;
    p.phases[0].targets[1] = {PROFILE_TARGET_PUMPED, PROFILE_OP_GTE, 20.0f};
    e.startProfile(0, p);
    e.setPressure(0.5f, 0.0f, true);
    run(e, f, 15000, 5.0f, 0.0f);
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT && t < 5000 && !e.degraded());
  }

  // ---- in a profile that takes the settings of the menu, it is "Auto" as the default; a volume of the menu takes its place
  {
    ShotProfile p = *profileWithId("flat");
    const ProfileJsonValues before = profileJsonValues(p);
    ProfileTarget *end = p.phases[0].find(PROFILE_TARGET_PUMPED);
    CHECK(p.menu && end && before.preinfusion == (uint16_t)end->value);
    *end = resistance;
    const ProfileJsonValues values = profileJsonValues(p);
    CHECK(values.preinfusion == PREINFUSION_AUTO && values.timeout == before.timeout && values.wait == before.wait && values.volume == before.volume);
    const ShotProfile automatic = makeMenuProfile(p, menu(PREINFUSION_AUTO, 5, 0.0f)), byVolume = makeMenuProfile(p, menu(12, 5, 0.0f));
    CHECK(automatic.phases[0].find(PROFILE_TARGET_RESISTANCE) && !automatic.phases[0].find(PROFILE_TARGET_PUMPED));
    CHECK(!byVolume.phases[0].find(PROFILE_TARGET_RESISTANCE) && byVolume.phases[0].find(PROFILE_TARGET_PUMPED)->value == 12.0f);
    CHECK(makeMenuProfile(p, menu(0, 5, 0.0f)).phaseCount == p.phaseCount - 2);
  }

  // ---- the menu of a profile that does not take the settings (Adaptive...) has no pre-infusion and no wait, whatever is stored under it
  //      (decided by the user 2026-12-24: no "Auto" there). Only "menu" decides it, never the targets
  int adaptiveParameters = 0;
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (profileAt(i).menu) {
      continue;
    }
    Settings s = {}; s.profile = i; s.preinfusion = PREINFUSION_AUTO; s.preinfusionWait = 5;
    CHECK(s.usedPreinfusion() == 0 && s.usedWait() == 0);
    ParameterEditor editor;
    editor.begin(s);
    for (uint8_t n = 0; n < PARAMETER_COUNT; n++) {
      const ActiveParameter parameter = editor.moved(PARAMETER_TEMPERATURE, n);
      CHECK(parameter != PARAMETER_PREINFUSION && parameter != PARAMETER_PREINFUSION_WAIT);
    }
    if (&profileAt(i) == profileWithId("adaptive")) {
      adaptiveParameters = editor.cycleCount();
    }
  }
  CHECK(adaptiveParameters == 4);   // volume, warm up, flush, temperature

  if (fails == 0) {
    printf("test_puck_resistance: ALL OK\n");
  }
  return fails;
}
