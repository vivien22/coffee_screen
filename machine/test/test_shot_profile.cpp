// ShotProfile: the AUTO and MANUAL profiles of the machine (docs/profiles, converted into src/common/model/Profiles.h). The values of
// the profile are not repeated here: the structure of the phases is checked, and the settings of the user must change the phases they concern.
#include <cstdio>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"
#include "MenuSettings.h"

int main() {
  // ---- the AUTO profile with the usual settings: pre-infusion, wait, main extraction (in this order)
  {
    const ShotProfile p = makeAutoProfile(menu(10, 5, 0.0f));
    CHECK(p.phaseCount == 3);

    CHECK(p.phases[0].kind == PROFILE_KIND_PREINFUSION && p.phases[0].pumpRuns() && p.phases[0].valve == 1);
    CHECK(p.phases[0].pump.mode == PROFILE_PUMP_LEVEL && p.phases[0].pump.level > 0);
    CHECK(p.phases[0].durationSeconds > 0);   // the pre-infusion ends by itself after this time
    const ProfileTarget *pumped = p.phases[0].find(PROFILE_TARGET_PUMPED);
    CHECK(pumped && pumped->value == 10.0f && pumped->op == PROFILE_OP_GTE);

    CHECK(p.phases[1].kind == PROFILE_KIND_PREINFUSION && !p.phases[1].pumpRuns() && p.phases[1].valve == 1);   // the pressure is held
    CHECK(p.phases[1].durationSeconds == 5);   // the wait given

    CHECK(p.phases[2].kind == PROFILE_KIND_BREW && p.phases[2].pump.mode == PROFILE_PUMP_LEVEL && p.phases[2].pump.level > 0);
    CHECK(p.phases[2].valve == 1 && p.phases[2].durationSeconds == 0);   // no time limit: DURATION_MAX is a safety, not the end of the phase
    const ProfileTarget *volumetric = p.phases[2].find(PROFILE_TARGET_VOLUMETRIC);
    CHECK(volumetric && volumetric->op == PROFILE_OP_GTE);
    CHECK(p.phases[2].find(PROFILE_TARGET_PUMPED) == 0);
  }

  // ---- pre-infusion 0: neither the pre-infusion nor the wait, whatever the wait
  {
    const ShotProfile p = makeAutoProfile(menu(0, 5, 0.0f));
    CHECK(p.phaseCount == 1 && p.phases[0].kind == PROFILE_KIND_BREW);
  }

  // ---- wait 0: only the wait is skipped
  {
    const ShotProfile p = makeAutoProfile(menu(20, 0, 0.0f));
    CHECK(p.phaseCount == 2);
    CHECK(p.phases[0].pumpRuns() && p.phases[0].find(PROFILE_TARGET_PUMPED)->value == 20.0f);
    CHECK(p.phases[1].kind == PROFILE_KIND_BREW);
  }

  // ---- a flow limit puts the main extraction in flow mode, nothing else
  {
    const ShotProfile p = makeAutoProfile(menu(10, 5, 2.5f));
    CHECK(p.phaseCount == 3);
    CHECK(p.phases[0].pump.mode == PROFILE_PUMP_LEVEL && p.phases[1].pump.mode == PROFILE_PUMP_LEVEL);
    CHECK(p.phases[2].pump.mode == PROFILE_PUMP_FLOW && p.phases[2].pump.flowMlPerS == 2.5f && p.phases[2].pumpRuns());
  }

  // ---- the profile of one extraction is a copy: the next one starts from the template again
  {
    ShotProfile a = makeAutoProfile(menu(30, 7, 1.0f));
    a.phases[2].find(PROFILE_TARGET_VOLUMETRIC)->value = 99.0f;
    const ShotProfile b = makeAutoProfile(menu(10, 5, 0.0f));
    CHECK(b.phases[0].find(PROFILE_TARGET_PUMPED)->value == 10.0f && b.phases[1].durationSeconds == 5);
    CHECK(b.phases[2].pump.mode == PROFILE_PUMP_LEVEL && b.phases[2].find(PROFILE_TARGET_VOLUMETRIC)->value != 99.0f);
  }

  // ---- MANUAL: one phase, pump running, valve open, no target; no time
  {
    const ShotProfile p = makeManualProfile();
    CHECK(p.phaseCount == 1 && p.phases[0].kind == PROFILE_KIND_BREW && p.phases[0].valve == 1);
    CHECK(p.phases[0].pump.mode == PROFILE_PUMP_LEVEL && p.phases[0].pump.level > 0);
    CHECK(p.phases[0].targetCount == 0 && p.phases[0].durationSeconds == 0);
  }

  // ---- the defaults of the settings come from the AUTO profile: they must fit in the limits of the screen
  {
    CHECK(profileVolumeMl() > 0 && profileVolumeMl() <= VOLUME_MAX);
    CHECK(profilePreinfusionMl() <= PREINFUSION_MAX_ML);
    CHECK(profileWaitSeconds() <= PREINFUSION_WAIT_MAX_SECONDS);
  }

  // ---- targets
  {
    const ProfileTarget gte = { PROFILE_TARGET_PUMPED, PROFILE_OP_GTE, 10.0f };
    const ProfileTarget lte = { PROFILE_TARGET_PUMPED, PROFILE_OP_LTE, 10.0f };
    CHECK(targetReached(gte, 10.0f) && targetReached(gte, 11.0f) && !targetReached(gte, 9.9f));
    CHECK(targetReached(lte, 10.0f) && targetReached(lte, 9.0f) && !targetReached(lte, 10.1f));
  }

  // ---- "pumped" counts from the start of the phase (GaggiMate), not from the start of the extraction
  {
    // Two pre-infusion phases that end on 10 ml, then 5 ml pumped each (the second one starts with 10 ml already in), then a brew phase
    ShotProfile custom = makeAutoProfile(menu(10, 5, 0.0f));
    ProfilePhase second = custom.phases[0];
    second.find(PROFILE_TARGET_PUMPED)->value = 5.0f;
    second.name = "Second";
    custom.phases[3] = custom.phases[2];       // brew
    custom.phases[2] = second;                 // pre-infusion with 5 ml pumped, after the wait
    custom.phaseCount = 4;

    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.startProfile(0, custom);
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionTenths() == 100);

    f.in = 10.0f; t = 250; e.update(t, 40);                   // phase 1: 10 ml pumped
    CHECK(e.state() == EXTRACTION_PREINFUSION_WAIT);
    t = 5300; e.update(t, 40);                                // the wait is over (5 s)
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionTenths() == 50);   // 5 left, not 0: 10 ml were already in

    f.in = 14.0f; t = 5600; e.update(t, 40);                  // 4 ml in this phase
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.preinfusionTenths() == 10);
    f.in = 15.0f; t = 5900; e.update(t, 40);                  // 5 ml in this phase
    CHECK(e.state() == EXTRACTION_RUNNING);
  }

  // ---- startProfile(): refused without a phase
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    ShotProfile empty = makeAutoProfile(menu(10, 5, 0.0f));
    empty.phaseCount = 0;
    e.startProfile(0, empty);
    CHECK(!e.isActive());
  }

  if (fails == 0) {
    printf("test_shot_profile: ALL OK\n");
  }
  return fails;
}
