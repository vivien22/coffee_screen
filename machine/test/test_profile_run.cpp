// The profiles chosen with the encoder (Profiles.h, PROFILE_LIST) and the run of a profile with pressure and flow pumps, pressure
// targets and a transition ("Adaptive", docs/profiles/adaptive.json) by ExtractionController, the pressure given by the test.

#include <cstdio>
#include <string.h>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/common/model/Settings.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"

// One pass of the machine: the pressure, then the extraction
static void pass(ExtractionController &e, uint32_t now, float bar, bool valid = true, uint16_t target = 36) {
  t = now;
  e.setPressure(bar, 0.0f, valid);
  e.update(now, target);
}

int main() {
  // ---- the list, alphabetical, every sensor fitted: Adaptive, Ascaso, Bloom, Const Flow, Flat 6 bar, Manual, Time; an index out of range gives the AUTO profile
  {
    CHECK(profileCount() == 7);
    CHECK(profileStyle(1) == PROFILE_STYLE_VOLUME && profileStyle(0) == PROFILE_STYLE_VOLUME);
    const ShotProfile &bloom = profileAt(2);
    CHECK(strcmp(bloom.id, "bloom") == 0 && bloom.menu == 1 && bloom.takesFlowLimit() && bloom.phaseCount == 3 && bloom.requiredSensors() == 0);
    CHECK(bloom.phases[0].pump.level == 50 && bloom.phases[1].durationSeconds == 30 && !bloom.phases[1].pumpRuns());
    CHECK(profileStyle(5) == PROFILE_STYLE_MANUAL && strcmp(profileAt(5).shortName, "Manual") == 0);
    CHECK(profileStyle(6) == PROFILE_STYLE_TIME && strcmp(profileAt(6).shortName, "Time") == 0 && profileTimeSeconds() == 30);
    CHECK(strcmp(profileAt(1).id, "current_auto") == 0 && profileAt(1).requiredSensors() == 0);
    const ShotProfile &adaptive = profileAt(0);
    CHECK(strcmp(adaptive.id, "adaptive") == 0 && strcmp(adaptive.shortName, "Adaptive") == 0 && adaptive.requiredSensors() == PROFILE_SENSOR_PRESSURE);
    CHECK(adaptive.phaseCount == 5);
    CHECK(adaptive.phases[0].pump.mode == PROFILE_PUMP_FLOW && adaptive.phases[0].pump.flowMlPerS == 5.0f);
    CHECK(adaptive.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && adaptive.phases[2].pump.pressureBar == 9.0f);
    CHECK(adaptive.phases[2].transition == PROFILE_TRANSITION_LINEAR && adaptive.phases[2].transitionSeconds == 3.0f && adaptive.phases[2].adaptive);
    CHECK(adaptive.phases[4].pump.mode == PROFILE_PUMP_FLOW && adaptive.phases[4].pump.pressureBar == 9.0f);   // the pressure limit
    CHECK(strcmp(profileAt(7).id, "current_auto") == 0);

    // "Flat 6 bar" (slot 6): the pump holds 6 bar until the volume; the pre-infusion and the wait are those of the menu, none by default
    const ShotProfile &flat = profileAt(4);
    CHECK(strcmp(flat.id, "flat_6_bar") == 0 && strcmp(flat.shortName, "Flat 6 bar") == 0 && flat.slot == 6 && flat.menu == 1);
    CHECK(flat.requiredSensors() == PROFILE_SENSOR_PRESSURE && profileStyle(4) == PROFILE_STYLE_VOLUME && flat.phaseCount == 3);
    CHECK(flat.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && flat.phases[2].pump.pressureBar == 6.0f && flat.phases[2].durationSeconds == 0);
    CHECK(flat.phases[2].transition == PROFILE_TRANSITION_LINEAR && flat.phases[2].transitionSeconds == 3.0f && flat.phases[2].adaptive);
    CHECK(profileJsonValues(flat).preinfusion == 0 && profileJsonValues(flat).wait == 5);

    const ShotProfile direct = makeMenuProfile(flat, 0, 5, 0.0f, 0, 0);   // no pre-infusion: straight to 6 bar, the first drop counted
    CHECK(direct.phaseCount == 1 && direct.phases[0].pump.mode == PROFILE_PUMP_PRESSURE && direct.countsFirstDrop());

    const ShotProfile soaked = makeMenuProfile(flat, 12, 5, 0.0f, 0, 0);   // a pre-infusion of the menu, by volume, and its wait
    CHECK(soaked.phaseCount == 3 && soaked.phases[0].find(PROFILE_TARGET_PUMPED)->value == 12.0f && soaked.phases[1].durationSeconds == 5);
    CHECK(soaked.phases[2].pump.pressureBar == 6.0f && !soaked.countsFirstDrop());

    const ShotProfile automatic = makeMenuProfile(flat, PREINFUSION_AUTO, 0, 0.0f, 0, 0);   // "Auto", no wait
    CHECK(automatic.phaseCount == 2 && automatic.phases[0].find(PROFILE_TARGET_RESISTANCE) != 0);

    // The pressure it holds is a setting (3 to 9 bar), for this profile only: its JSON gives the default
    CHECK(flat.takesPressure() && flat.heldPressureBar() == 6.0f && profilePressureBar() == 6);
    CHECK(!adaptive.takesPressure() && !bloom.takesPressure() && !profileAt(1).takesPressure() && !profileAt(3).takesPressure());
    CHECK(!profileAt(5).takesPressure() && !profileAt(6).takesPressure());

    const ShotProfile low = makeMenuProfile(flat, 12, 5, 0.0f, 0, 0, 3.0f);
    CHECK(low.phaseCount == 3 && low.phases[2].pump.mode == PROFILE_PUMP_PRESSURE && low.phases[2].pump.pressureBar == 3.0f);
    CHECK(low.phases[0].pump.pressureBar == 0.0f);   // the pre-infusion is left alone

    const ShotProfile limited = makeMenuProfile(flat, 0, 0, 2.0f, 0, 0, 9.0f);   // under a flow limit, it is the limit of pressure
    CHECK(limited.phases[0].pump.mode == PROFILE_PUMP_FLOW && limited.phases[0].pump.flowMlPerS == 2.0f && limited.phases[0].pump.pressureBar == 9.0f);

    const ShotProfile ascaso = makeMenuProfile(profileAt(1), 0, 0, 0.0f, 0, 0, 3.0f);   // a profile that holds no pressure: nothing changes
    CHECK(ascaso.phaseCount == 1 && ascaso.phases[0].pump.mode == PROFILE_PUMP_LEVEL && ascaso.phases[0].pump.pressureBar == 0.0f);

    Settings chosen = {};
    chosen.pressureBar = 4;
    chosen.profile = 4;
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
    for (uint32_t now = 3450; now < 8400; now += 50) {      // 5 s at 9 bar
      f.in += 0.1f;
      pass(e, now, 9.0f);
    }
    pass(e, 8450, 9.0f);
    CHECK(e.phaseIndex() == 4 && e.pumpSetpoint(8450) == 2.2f);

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
    e.start(0, 10, 5);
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
    ShotProfile constant = profileAt(3);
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

  if (fails == 0) {
    printf("test_profile_run: ALL OK\n");
  }
  return fails;
}
