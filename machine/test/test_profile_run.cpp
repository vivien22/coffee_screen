// The profiles chosen with the encoder (Profiles.h, PROFILE_LIST) and the run of a profile with pressure and flow pumps, pressure
// targets and a transition ("Adaptive", docs/profiles/adaptive.json) by ExtractionController, the pressure given by the test.

#include <cstdio>
#include <string.h>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/common/model/Settings.h"
#include "src/core/control/ExtractionController.h"
#include "src/core/control/PhaseProgress.h"
#include "TestSupport.h"
#include "MenuSettings.h"
#include "ConstantFlowProfile.h"

// One pass of the machine: the pressure, then the extraction
static void pass(ExtractionController &e, uint32_t now, float bar, bool valid = true, uint16_t target = 36) {
  t = now;
  e.setPressure(bar, 0.0f, valid);
  e.update(now, target);
}

// A profile with every phase a profile may have, made here (no profile of the machine has that many). Six short pre-infusion phases
// (the fourth with the pump off), then the last three, each unlike its neighbours: a pre-infusion in volume (7th), a wait (8th) and a
// main phase with a duration and a volume target (9th), the only one of the profile.
static ShotProfile ninePhases() {
  ShotProfile p = {};
  p.id = p.label = p.shortName = "Nine";
  p.phaseCount = 9;
  const uint8_t level[9] = {30, 40, 50, 0, 60, 70, 45, 0, 90};
  const uint8_t valve[9] = {1, 0, 1, 0, 1, 0, 1, 0, 1};
  for (uint8_t i = 0; i < 9; i++) {
    ProfilePhase &phase = p.phases[i];
    phase.name = "phase";
    phase.kind = i < 8 ? PROFILE_KIND_PREINFUSION : PROFILE_KIND_BREW;
    phase.valve = valve[i];
    phase.durationSeconds = 1;
    phase.pump.mode = PROFILE_PUMP_LEVEL;
    phase.pump.level = level[i];
  }
  p.phases[6].durationSeconds = 30;
  p.phases[6].targetCount = 1;
  p.phases[6].targets[0] = {PROFILE_TARGET_PUMPED, PROFILE_OP_GTE, 4.0f};
  p.phases[7].durationSeconds = 4;
  p.phases[8].durationSeconds = 10;
  p.phases[8].targetCount = 1;
  p.phases[8].targets[0] = {PROFILE_TARGET_VOLUMETRIC, PROFILE_OP_GTE, 60.0f};
  return p;
}

int main() {
  // ---- the list, alphabetical, every sensor fitted: Adaptive, Ascaso, Bloom, Flat, Manual, Time, then the utilities Clean and Descale; an index out of range gives the AUTO profile
  {
    CHECK(profileCount() == 8);
    CHECK(profileStyle(1) == PROFILE_STYLE_VOLUME && profileStyle(0) == PROFILE_STYLE_VOLUME);
    const ShotProfile &bloom = profileAt(2);
    CHECK(strcmp(bloom.id, "bloom") == 0 && bloom.menu == 1 && bloom.takesFlowLimit() && bloom.phaseCount == 3 && bloom.requiredSensors() == 0);
    CHECK(bloom.phases[0].pump.level == 50 && bloom.phases[1].durationSeconds == 30 && !bloom.phases[1].pumpRuns());
    CHECK(profileStyle(4) == PROFILE_STYLE_MANUAL && strcmp(profileAt(4).shortName, "Manual") == 0);
    CHECK(profileStyle(5) == PROFILE_STYLE_TIME && strcmp(profileAt(5).shortName, "Time") == 0 && profileTimeSeconds() == 30);
    CHECK(strcmp(profileAt(1).id, "current_auto") == 0 && profileAt(1).requiredSensors() == 0);
    const ShotProfile &adaptive = profileAt(0);
    CHECK(strcmp(adaptive.id, "adaptive") == 0 && strcmp(adaptive.shortName, "Adaptive") == 0 && adaptive.requiredSensors() == (PROFILE_SENSOR_PRESSURE | PROFILE_SENSOR_FLOW_OUT));
    CHECK(adaptive.phaseCount == 5);
    CHECK(adaptive.phases[0].pump.mode == PROFILE_PUMP_FLOW && adaptive.phases[0].pump.flowMlPerS == 5.0f);
    CHECK(adaptive.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && adaptive.phases[2].pump.pressureBar == 9.0f);
    CHECK(adaptive.phases[2].transition == PROFILE_TRANSITION_LINEAR && adaptive.phases[2].transitionSeconds == 3.0f && adaptive.phases[2].adaptive);
    CHECK(adaptive.phases[4].pump.mode == PROFILE_PUMP_HELD_FLOW && adaptive.phases[4].durationSeconds == 80);
    CHECK(adaptive.phases[4].pump.pressureBar == 9.0f);   // the pressure limit
    CHECK(profileStyle(6) == PROFILE_STYLE_UTILITY && strcmp(profileAt(6).shortName, "Clean") == 0);
    CHECK(!profileAt(6).unheated && !profileAt(6).pumpsVolumes() && profileAt(6).secondsBefore(9) == 90);
    // "Descale": no heat, the valve closed until the last phase, twice 650 ml of descaler, a phase that waits for the start button, then twice 900 ml with a rest of the pump in between,
    // another wait, then 150 ml by the grouphead
    const ShotProfile &descale = profileAt(7);
    CHECK(profileStyle(7) == PROFILE_STYLE_UTILITY && strcmp(descale.shortName, "Descale") == 0 && descale.unheated && descale.pumpsVolumes());
    CHECK(descale.phaseCount == 10 && descale.pumpPhasesBefore(10) == 5 && descale.secondsBefore(10) == 2350);
    for (uint8_t i = 0; i < 10; i++) {
      const ProfileTarget *pumped = descale.phases[i].find(PROFILE_TARGET_PUMPED);
      CHECK((descale.phases[i].valve != 0) == (i == 9) && descale.phases[i].pumpRuns() == (pumped != 0) && (descale.phases[i].durationSeconds == 0) == (i == 4 || i == 8));
      if (pumped) CHECK(pumped->value == (i == 9 ? 150.0f : i > 4 ? 900.0f : 650.0f));
    }
    for (uint8_t i = 0; i < 6; i++) CHECK(!profileAt(i).unheated);
    CHECK(strcmp(profileAt(8).id, "current_auto") == 0);

    // "Flat" (slot 6, flat.json): the pump holds 6 bar until the volume; the pre-infusion and the wait are those of the menu, none by default
    const ShotProfile &flat = profileAt(3);
    CHECK(strcmp(flat.id, "flat") == 0 && strcmp(flat.shortName, "Flat") == 0 && flat.slot == 6 && flat.menu == 1);
    CHECK(flat.requiredSensors() == PROFILE_SENSOR_PRESSURE && profileStyle(3) == PROFILE_STYLE_VOLUME && flat.phaseCount == 3);
    CHECK(flat.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && flat.phases[2].pump.pressureBar == 6.0f && flat.phases[2].durationSeconds == 0);
    CHECK(flat.phases[2].transition == PROFILE_TRANSITION_LINEAR && flat.phases[2].transitionSeconds == 3.0f && flat.phases[2].adaptive);
    CHECK(profileJsonValues(flat).preinfusion == 0 && profileJsonValues(flat).wait == 5);

    const ShotProfile direct = makeMenuProfile(flat, menu(0, 5, 0.0f, 0, 0));   // no pre-infusion: straight to 6 bar, the first drop counted
    CHECK(direct.phaseCount == 1 && direct.phases[0].pump.mode == PROFILE_PUMP_PRESSURE && direct.countsFirstDrop());

    const ShotProfile soaked = makeMenuProfile(flat, menu(12, 5, 0.0f, 0, 0));   // a pre-infusion of the menu, by volume, and its wait
    CHECK(soaked.phaseCount == 3 && soaked.phases[0].find(PROFILE_TARGET_PUMPED)->value == 12.0f && soaked.phases[1].durationSeconds == 5);
    CHECK(soaked.phases[2].pump.pressureBar == 6.0f && !soaked.countsFirstDrop());

    // who needs the pressure, with the settings of the menu: a limit keeps the one of "Flat" as its ceiling
    ShotProfile filled = profileAt(1);   // (its pre-infusion alone regulates a pressure)
    filled.phases[0].pump.mode = PROFILE_PUMP_PRESSURE;
    filled.phases[0].pump.pressureBar = 3.0f;
    for (const int pre : {0, 12, PREINFUSION_AUTO}) for (const float limit : {0.0f, 2.0f}) {
      const MenuValues values = menu(pre, 5, limit, 0, 0);
      CHECK(menuProfileNeedsPressure(flat, values) && !menuProfileNeedsPressure(bloom, values) && !menuProfileNeedsPressure(profileAt(1), values));
      CHECK(menuProfileNeedsPressure(filled, values) == (pre != 0) && makeMenuProfile(filled, values).needsPressure() == (pre != 0));
    }

    const ShotProfile automatic = makeMenuProfile(flat, menu(PREINFUSION_AUTO, 0, 0.0f, 0, 0));   // "Auto", no wait
    CHECK(automatic.phaseCount == 2 && automatic.phases[0].find(PROFILE_TARGET_RESISTANCE) != 0);

    // The pressure it holds is a setting (1 to 9 bar), for this profile only: its JSON gives the default
    CHECK(flat.takesPressure() && flat.heldPressureBar() == 6.0f);
    CHECK(!adaptive.takesPressure() && !bloom.takesPressure() && !profileAt(1).takesPressure() && !TEST_CONSTANT_FLOW.takesPressure());
    CHECK(!profileAt(4).takesPressure() && !profileAt(5).takesPressure());

    const ShotProfile low = makeMenuProfile(flat, menu(12, 5, 0.0f, 0, 0, 3.0f));
    CHECK(low.phaseCount == 3 && low.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && low.phases[2].pump.pressureBar == 3.0f);
    CHECK(low.phases[0].pump.pressureBar == 0.0f);   // the pre-infusion is left alone

    const ShotProfile limited = makeMenuProfile(flat, menu(0, 0, 2.0f, 0, 0, 9.0f));   // under a flow limit, it is the limit of pressure
    CHECK(limited.phases[0].pump.mode == PROFILE_PUMP_FLOW && limited.phases[0].pump.flowMlPerS == 2.0f && limited.phases[0].pump.pressureBar == 9.0f);

    // The encoder may change that pressure while it is held ("Flat" alone, asked by the user 2026-12-26), not once it is only a limit
    CHECK(low.phases[2].adjustable == 1 && low.phases[0].adjustable == 0 && low.phases[1].adjustable == 0 && limited.phases[0].adjustable == 0);
    for (uint8_t i = 0; i < profileCount(); i++)
      for (const ProfilePhase &phase : profileAt(i).phases) CHECK(!phase.adjustable || (i == 3 && &phase == &flat.phases[2]));

    const ShotProfile ascaso = makeMenuProfile(profileAt(1), menu(0, 0, 0.0f, 0, 0, 3.0f));   // a profile that holds no pressure: nothing changes
    CHECK(ascaso.phaseCount == 1 && ascaso.phases[0].pump.mode == PROFILE_PUMP_LEVEL && ascaso.phases[0].pump.pressureBar == 0.0f);

    Settings chosen = {};
    chosen.pressureBar = 4;
    chosen.profile = 3;
    CHECK(chosen.usedPressure() == 4);
    chosen.profile = 1;
    CHECK(chosen.usedPressure() == 0);
  }

  // ---- the transitions
  {
    CHECK(transitionProgress(PROFILE_TRANSITION_INSTANT, 0.0f) == 1.0f);
    CHECK(transitionProgress(PROFILE_TRANSITION_LINEAR, 0.25f) == 0.25f);
    CHECK(transitionProgress(PROFILE_TRANSITION_EASE_IN, 0.5f) == 0.25f);
    CHECK(transitionProgress(PROFILE_TRANSITION_EASE_OUT, 0.5f) == 0.75f);
    CHECK(transitionProgress(PROFILE_TRANSITION_EASE_IN_OUT, 0.25f) == 0.125f);
    CHECK(transitionProgress(PROFILE_TRANSITION_EASE_IN_OUT, 0.75f) == 0.875f);
    CHECK(transitionProgress(PROFILE_TRANSITION_LINEAR, -1.0f) == 0.0f && transitionProgress(PROFILE_TRANSITION_EASE_IN, 2.0f) == 1.0f);
  }

  // ---- Adaptive with the pressure: Fill -> Soak -> Ramp -> Hold -> the flow to the target volume
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(0.0f, 0.0f, true);
    e.startProfile(0, profileAt(0));
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.phaseIndex() == 0);
    CHECK(e.pumpLevel() == FLOW_LIMIT_START_LEVEL);       // a FLOW pump starts from the level of the flow limit
    CHECK(e.pumpSetpoint(0) == 5.0f);

    // A pressure over the target in the first moment of the phase is not judged (the boiler at rest may be under pressure)
    f.in = 2.0f; pass(e, 500, 2.0f);
    CHECK(e.phaseIndex() == 0);
    f.in = 4.0f; pass(e, 1000, 1.0f);
    CHECK(e.phaseIndex() == 0);
    f.in = 6.0f; pass(e, 1200, 1.3f);                      // >= 1.2 bar: Soak
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.phaseIndex() == 1 && e.pumpSetpoint(1200) == 2.0f);
    f.in = 8.0f; pass(e, 2000, 3.0f);
    CHECK(e.phaseIndex() == 1);                            // settle time of this phase
    f.in = 10.0f; pass(e, 2300, 3.6f);                     // >= 3.5 bar: Ramp, from the pressure measured (adaptive)
    CHECK(e.state() == EXTRACTION_RUNNING && e.phaseIndex() == 2);
    CHECK(fabsf(e.pumpSetpoint(2300) - 3.6f) < 0.01f);
    CHECK(fabsf(e.pumpSetpoint(3800) - (3.6f + 5.4f * 0.5f)) < 0.01f);   // half of the 3 s of the transition
    CHECK(fabsf(e.pumpSetpoint(5300) - 9.0f) < 0.01f && e.pumpSetpoint(9000) == 9.0f);

    // The regulation: the pressure is under the setpoint, the level climbs (a new level at most every PUMP_LEVEL_HOLD_MS)
    uint8_t first = e.pumpLevel();
    for (uint32_t now = 2350; now <= 3300; now += 50) {
      f.in += 0.2f;
      pass(e, now, 3.6f);
    }
    CHECK(e.pumpLevel() > first);
    CHECK(e.phaseIndex() == 2);
    pass(e, 3400, 8.7f);                                    // >= 8.6 bar: Hold
    CHECK(e.phaseIndex() == 3 && e.pumpSetpoint(3400) == 9.0f);
    f.rate = 120.0f;                                        // 2 ml/s, nothing back through the OPV
    for (uint32_t now = 3450; now < 8400; now += 50) {      // 5 s at 9 bar
      f.in += 0.1f;
      pass(e, now, 9.0f);
    }
    pass(e, 8450, 9.0f);
    CHECK(e.phaseIndex() == 4 && fabsf(e.pumpSetpoint(8450) - 2.0f) < 0.01f);   // the flow of the hold, held (test_held_flow)

    // The pressure limit of the last phase (9 bar): over it the level goes down, below what the flow asks
    const uint8_t before = e.pumpLevel();
    for (uint32_t now = 8500; now < 10000; now += 50) {
      f.in += 0.1f;
      pass(e, now, 10.0f);
    }
    CHECK(e.pumpLevel() < before);

    // The target volume of the menu (36 ml), not the 60 of the JSON: the cup is In - Out - loss
    f.rate = 120.0f;
    f.in = 36.0f + DEFAULT_LOSS_ML + 5.0f;
    pass(e, 10050, 9.0f);
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET);
    CHECK(e.pumpLevel() == 0);

    // Its stop delay is learned although the pump was regulated: each profile has its own (only the AUTO profile keeps the rule of the
    // flow limit)
    f.rate = 0.0f;
    f.in += 3.0f;
    bool learned = false;
    for (uint32_t now = 10100; now < 10100 + STOP_SETTLE_MS + 500; now += 50) {
      pass(e, now, 0.5f);
      learned = learned || c.stopDelayLearned();
    }
    CHECK(learned);
  }

  // ---- Adaptive without a pressure that can be trusted: the pressure targets are not reached (the phases end on their duration), the
  // PRESSURE pump runs at full level
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(5.0f, 0.0f, false);
    e.startProfile(0, profileAt(0));
    uint32_t now = 0;
    for (; now < 7900; now += 100) {
      f.in += 0.5f;
      pass(e, now, 5.0f, false, 500);   // (a target out of reach here)
    }
    CHECK(e.phaseIndex() == 0);                             // Fill: 8 s
    for (; now < 8000 + 15000 + 200; now += 100) {
      f.in += 0.5f;
      pass(e, now, 5.0f, false, 500);   // (a target out of reach here)
    }
    CHECK(e.phaseIndex() == 2 && e.state() == EXTRACTION_RUNNING);   // Soak: 15 s, then Ramp
    CHECK(e.pumpLevel() == PUMP_LEVEL_FULL);
    for (; now < 23000 + 2000; now += 100) {
      f.in += 0.5f;
      pass(e, now, 5.0f, false, 500);   // (a target out of reach here)
    }
    CHECK(e.pumpLevel() == PUMP_LEVEL_FULL);
  }

  // ---- a coarse grind (journal #227): the target passes before the last phase, the Ramp and the Hold stop on it too
  for (uint8_t phase = 2; phase <= 3; phase++) {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(0.0f, 0.0f, true);
    e.startProfile(0, profileAt(0));
    f.in = 6.0f; pass(e, 1200, 1.3f);                      // Soak
    f.in = 10.0f; pass(e, 2300, 3.6f);                     // Ramp
    if (phase == 3) {
      pass(e, 3400, 8.7f);                                 // Hold (after the settle time of the Ramp)
    }
    CHECK(e.state() == EXTRACTION_RUNNING && e.phaseIndex() == phase);
    f.in = 36.0f + DEFAULT_LOSS_ML + 5.0f;
    pass(e, 3500, 3.0f);
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.pumpLevel() == 0);
  }

  // ---- the AUTO profile is not changed by the regulation: its pump has the level of its JSON
  {
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(10, 5));
    CHECK(e.state() == EXTRACTION_PREINFUSION && e.pumpLevel() == profileAt(1).phases[0].pump.level);
    CHECK(e.pumpSetpoint(0) == 0.0f);
  }

  // ---- a pause (no water) in the middle of a transition that is not adaptive: the setpoint goes on from where it stopped
  {
    ShotProfile ramp = profileAt(0);
    ramp.phases[0] = ramp.phases[2];                         // the Ramp of Adaptive alone: to 9 bar...
    ramp.phaseCount = 1;
    ramp.phases[0].targetCount = 0;
    ramp.phases[0].durationSeconds = 0;
    ramp.phases[0].adaptive = 0;                             // ...from the last setpoint (0)
    ramp.phases[0].transitionSeconds = 2.0f * NO_FLOW_TIMEOUT_MS / 1000.0f;
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(0.0f, 0.0f, true);
    e.startProfile(0, ramp);
    uint32_t now = 0;
    while (!e.paused() && now < 2 * NO_FLOW_TIMEOUT_MS) {    // no water enters
      now += 10;
      pass(e, now, 2.0f);
    }
    CHECK(e.paused());
    const float before = e.pumpSetpoint(now);
    // About half way: the ramp is twice the no-flow timeout long. A little more than half, because the timeout does not count the
    // first moments, where the regulation itself keeps the pump off (the setpoint is still under the pressure read): the expected
    // setpoint is the place of the pause on the ramp, not a fixed 4.5 bar.
    CHECK(now >= NO_FLOW_TIMEOUT_MS && now < NO_FLOW_TIMEOUT_MS + 500);
    CHECK(fabsf(before - 9.0f * now / (2.0f * NO_FLOW_TIMEOUT_MS)) < 0.1f);
    now += 20000;
    t = now;
    CHECK(e.resume(now) == 20000);
    CHECK(fabsf(e.pumpSetpoint(now) - before) < 0.01f);
    pass(e, now + 1000, 2.0f);
    CHECK(fabsf(e.pumpSetpoint(now + 1000) - (before + 9.0f / ramp.phases[0].transitionSeconds)) < 0.01f);
  }

  // ---- a transition that is not adaptive in the first regulated phase starts from 0, not from where the previous extraction ended
  {
    ShotProfile ramp = profileAt(0);
    ramp.phases[0] = ramp.phases[2];
    ramp.phaseCount = 1;
    ramp.phases[0].targetCount = 0;
    ramp.phases[0].durationSeconds = 0;
    ramp.phases[0].adaptive = 0;
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(0.0f, 0.0f, true);
    e.startProfile(0, ramp);
    pass(e, 100, 2.0f);
    for (uint32_t now = 200; now <= 4000; now += 100) {      // the ramp ends at 9 bar, the setpoint of this extraction
      f.in += 0.5f;
      pass(e, now, 9.0f);
    }
    CHECK(e.pumpSetpoint(4000) == 9.0f);
    e.stop(EXTRACTION_IDLE);
    t = 60000;
    e.startProfile(60000, ramp);
    CHECK(fabsf(e.pumpSetpoint(60000)) < 0.01f);
  }

  // ---- Constant Flow, no water during the measure of the flow (or right after it): it is measured again after the pause
  for (uint32_t dryAt = 0; dryAt <= 4000; dryAt += 4000) {   // no water at all; the water stops in the middle of the measure
    ShotProfile constant = TEST_CONSTANT_FLOW;
    constant.phases[0] = constant.phases[2];
    constant.phaseCount = 1;
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.startProfile(0, constant);
    uint32_t now = 0;
    while (!e.paused() && now < 30000) {
      now += 100;
      if (now <= dryAt) {
        f.in += 0.2f;                                       // 2 ml/s
      }
      pass(e, now, 2.0f);
    }
    CHECK(e.paused());
    now += 60000;
    t = now;
    e.resume(now);
    CHECK(e.pumpLevel() == PUMP_LEVEL_FULL && e.pumpSetpoint(now) == 0.0f);   // measured afresh, the puck settled again
    for (uint32_t end = now + CONSTANT_FLOW_SETTLE_MS + CONSTANT_FLOW_MEASURE_MS + 500; now < end;) {
      now += 100;
      f.in += 0.2f;
      pass(e, now, 2.0f);
    }
    CHECK(fabsf(e.pumpSetpoint(now) - 2.0f) < 0.3f);
  }

  // ---- a pause in an adaptive transition: the start measured when the phase began is kept, not measured again
  {
    ShotProfile ramp = profileAt(0);
    ramp.phases[0] = ramp.phases[2];
    ramp.phaseCount = 1;
    ramp.phases[0].targetCount = 0;
    ramp.phases[0].durationSeconds = 0;
    ramp.phases[0].transitionSeconds = 2.0f * NO_FLOW_TIMEOUT_MS / 1000.0f;
    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.setPressure(4.0f, 0.0f, true);
    e.startProfile(0, ramp);
    uint32_t now = 0;
    while (!e.paused() && now < 2 * NO_FLOW_TIMEOUT_MS) {
      now += 10;
      pass(e, now, 4.0f);
    }
    CHECK(e.paused());
    const float before = e.pumpSetpoint(now);
    CHECK(fabsf(before - 6.5f) < 0.1f);                      // from 4 to 9 bar, half way
    now += 20000;
    t = now;
    e.setPressure(0.0f, 0.0f, true);                         // the pressure fell during the pause
    e.resume(now);
    CHECK(fabsf(e.pumpSetpoint(now) - before) < 0.01f);
  }

  // ---- 9 phases (a profile may have 10): they run in order, the 7th, 8th and 9th included, and the last one ends the extraction
  // on its duration or on its volume, as it says
  for (int onVolume = 0; onVolume <= 1; onVolume++) {
    CHECK(PROFILE_MAX_PHASES == 10);
    ShotProfile nine = ninePhases();

    // The volume target is the one of the 9th phase, for the main phase and for every pre-infusion phase before it
    for (uint8_t i = 0; i < 9; i++) {
      CHECK(nine.volumeTarget(i) == &nine.phases[8].targets[0]);
    }
    const ShotProfile copy = makeMenuProfile(nine, menu(4, 4, 0.0f));
    CHECK(copy.phaseCount == 9 && copy.phases[8].pump.level == 90);

    FlowSensor f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    uint32_t now = 0;
    t = now;
    e.startProfile(now, nine);

    // The first six, one second each: the pump and the valve of each
    for (uint8_t i = 0; i < 6; i++) {
      CHECK(e.phaseIndex() == i && e.pumpLevel() == nine.phases[i].pump.level && pins[16] == (nine.phases[i].valve ? HIGH : LOW));
      now += 1000;
      f.in += 1.0f;
      pass(e, now, 0.0f, false, 36);
    }

    // The 7th: a pre-infusion in volume
    CHECK(e.phaseIndex() == 6 && e.state() == EXTRACTION_PREINFUSION && e.pumpLevel() == 45 && pins[16] == HIGH);
    now += 500;
    f.in += 2.0f;
    pass(e, now, 0.0f, false, 36);
    CHECK(e.phaseIndex() == 6 && e.preinfusionTenths() == 20);
    now += 500;
    f.in += 2.0f;
    pass(e, now, 0.0f, false, 36);

    // The 8th: the wait (pump off, valve closed)
    CHECK(e.phaseIndex() == 7 && e.state() == EXTRACTION_PREINFUSION_WAIT && e.pumpLevel() == 0 && pins[16] == LOW);
    now += 2000;
    pass(e, now, 0.0f, false, 36);
    CHECK(e.phaseIndex() == 7 && e.phaseSecondsLeft() == 2);
    now += 2000;
    pass(e, now, 0.0f, false, 36);

    // The 9th: the main phase
    CHECK(e.phaseIndex() == 8 && e.state() == EXTRACTION_RUNNING && e.pumpLevel() == 90 && pins[16] == HIGH);
    f.in += 2.0f;
    now += 1000;
    pass(e, now, 0.0f, false, 36);
    CHECK(e.phaseIndex() == 8 && e.isActive());

    if (onVolume) {
      f.in = 36.0f + DEFAULT_LOSS_ML + 5.0f;
      now += 1000;
      pass(e, now, 0.0f, false, 36);
      CHECK(e.profile().phases[8].targets[0].value == 36.0f);   // the volume of the menu, written in the 9th phase
      CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.pumpLevel() == 0);
    } else {
      while (e.isActive() && now < 60000) {
        now += 1000;
        f.in += 6.0f;
        pass(e, now, 0.0f, false, 500);   // a target out of reach: its 10 s end it
      }
      CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TIMER && e.pumpLevel() == 0 && e.phaseIndex() == 8);
      // Its last drops are counted, as after its target, and it teaches nothing
      const uint16_t atStop = e.volumeTenths();
      const float delay = c.flowStopDelaySeconds();
      CHECK(e.settlePending());
      f.in += 3.0f;
      now += STOP_SETTLE_MS - 1;
      pass(e, now, 0.0f, false, 500);
      CHECK(e.settlePending() && e.volumeTenths() == atStop);
      pass(e, ++now, 0.0f, false, 500);
      CHECK(!e.settlePending() && e.volumeTenths() == atStop + 30 && !e.calibratable() && c.flowStopDelaySeconds() == delay && !c.stopDelayLearned());
    }
  }

  // ---- a profile that has no main phase ends by its time in its pre-infusion, on its duration or on the timeout of a puck that does not resist: no
  //      drops are counted there, as on a target reached before the main phase
  for (int resists = 0; resists < 2; resists++) {
    FlowSensor f;
    CupCounter cup(f);
    ExtractionController e(4, 16, f, cup);
    ShotProfile p = ninePhases();
    p.phaseCount = 1;
    p.phases[0].durationSeconds = 6;
    if (resists) {
      p.phases[0].targetCount = 1;
      p.phases[0].targets[0] = {PROFILE_TARGET_RESISTANCE, PROFILE_OP_GTE, 0.0f};
    }
    e.begin();
    uint32_t now = 1000;
    t = now;
    e.startProfile(now, p);
    while (e.isActive() && now < 20000) {
      now += 100;
      f.in += 0.4f;
      f.rate = 240;
      pass(e, now, 0.2f, true, 500);
    }
    CHECK(now == 7000 && e.state() == EXTRACTION_FINISHED && e.endReason() == END_TIMER && e.degraded() == (resists == 1));
    CHECK(!e.settlePending() && !e.calibratable() && pins[4] == LOW && pins[16] == LOW);
  }

  if (fails == 0) {
    printf("test_profile_run: ALL OK\n");
  }
  return fails;
}
