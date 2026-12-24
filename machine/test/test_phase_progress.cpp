// PhaseProgress: how far a phase is, for the countdowns of the screen and the progress arc
// (in the machine: test_pre, test_arc_progress, test_machine)
#include "src/core/control/PhaseProgress.h"
#include <cmath>
#include <cstdio>
#include "TestSupport.h"

static bool near(float a, float b) { return fabsf(a - b) < 0.001f; }

static ProfilePhase preinfusion(uint8_t level, uint16_t seconds) {
  ProfilePhase phase = {};
  phase.kind = PROFILE_KIND_PREINFUSION;
  phase.pump.mode = PROFILE_PUMP_LEVEL;
  phase.pump.level = level;
  phase.durationSeconds = seconds;
  return phase;
}

static void addTarget(ProfilePhase &phase, uint8_t type, float value) {
  phase.targets[phase.targetCount].type = type;
  phase.targets[phase.targetCount].op = PROFILE_OP_GTE;
  phase.targets[phase.targetCount].value = value;
  phase.targetCount++;
}

int main() {
  // the part of a time, never over 1
  CHECK(near(timePart(0, 4000), 0) && near(timePart(1000, 4000), 0.25f) && near(timePart(4000, 4000), 1) && near(timePart(9000, 4000), 1));

  // the seconds left, rounded up: 5 for the whole first second, 1 to the very end, then 0
  CHECK(secondsLeftRoundedUp(5000, 0) == 5 && secondsLeftRoundedUp(5000, 999) == 5 && secondsLeftRoundedUp(5000, 1000) == 4);
  CHECK(secondsLeftRoundedUp(5000, 4001) == 1 && secondsLeftRoundedUp(5000, 4999) == 1);
  CHECK(secondsLeftRoundedUp(5000, 5000) == 0 && secondsLeftRoundedUp(5000, 9000) == 0 && secondsLeftRoundedUp(0, 0) == 0);

  // the wait of a profile: its pre-infusion phase whose pump is off
  { ShotProfile profile = {};
    CHECK(near(waitSecondsOf(profile), 0));                                   // no phase
    profile.phases[0] = preinfusion(60, 20); profile.phaseCount = 1;
    CHECK(near(waitSecondsOf(profile), 0));                                   // the pump runs: not a wait
    profile.phases[1] = preinfusion(0, 8); profile.phaseCount = 2;
    CHECK(near(waitSecondsOf(profile), 8));
    profile.phases[2] = preinfusion(0, 0); profile.phases[2].kind = PROFILE_KIND_BREW; profile.phaseCount = 3;
    CHECK(near(waitSecondsOf(profile), 8)); }                                 // a brew phase is never the wait

  // a pre-infusion in volume: the tenths of ml left, rounded up, and how far it is
  { ProfilePhase phase = preinfusion(60, 20); addTarget(phase, PROFILE_TARGET_PUMPED, 10);
    CHECK(preinfusionTenthsShown(phase, 0) == 100 && preinfusionTenthsShown(phase, 0.5f) == 95 && preinfusionTenthsShown(phase, 1.0f) == 90);
    CHECK(preinfusionTenthsShown(phase, 9.5f) == 5 && preinfusionTenthsShown(phase, 10) == 0 && preinfusionTenthsShown(phase, 14) == 0);
    CHECK(preinfusionTenthsShown(phase, 0.05f) == 100 && preinfusionTenthsShown(phase, 2.34f) == 77 && preinfusionTenthsShown(phase, 9.91f) == 1);   // rounded up
    // 0.0 when the phase is over (its volume is reached: phaseOver()) and never before, down to the last step of a float
    CHECK(preinfusionTenthsShown(phase, 9.9999f) == 1 && preinfusionTenthsShown(phase, nextafterf(10.0f, 0.0f)) == 1);
    int wrong = 0;
    for (int i = 0; i <= 12000; i++) {
      const float sent = i / 1000.0f;
      wrong += (preinfusionTenthsShown(phase, sent) == 0) != (sent >= 10.0f);
    }
    CHECK(wrong == 0);
    CHECK(near(pumpedPart(phase, -1), 0) && near(pumpedPart(phase, 2.5f), 0.25f) && near(pumpedPart(phase, 10), 1) && near(pumpedPart(phase, 14), 1)); }

  // an "Auto" pre-infusion: the tenths of ml sent count up, and nothing tells how far it is
  { ProfilePhase phase = preinfusion(60, 30); addTarget(phase, PROFILE_TARGET_RESISTANCE, 0);
    CHECK(preinfusionTenthsShown(phase, -0.5f) == 0 && preinfusionTenthsShown(phase, 0.9f) == 9 && preinfusionTenthsShown(phase, 7.84f) == 78);
    CHECK(pumpedPart(phase, 5) < 0 && !pumpedPartKnown(phase)); }
  { ProfilePhase phase = preinfusion(60, 30); addTarget(phase, PROFILE_TARGET_RESISTANCE, 0); addTarget(phase, PROFILE_TARGET_PUMPED, 10);
    CHECK(pumpedPart(phase, 5) < 0 && !pumpedPartKnown(phase)); }   // a volume beside the resistance: still "Auto" for the arc
  { ProfilePhase phase = preinfusion(60, 30); addTarget(phase, PROFILE_TARGET_PUMPED, 0);
    CHECK(pumpedPart(phase, 5) < 0 && !pumpedPartKnown(phase)); }   // a volume of 0 tells nothing either
  { ProfilePhase phase = preinfusion(60, 30); addTarget(phase, PROFILE_TARGET_PUMPED, 10); CHECK(pumpedPartKnown(phase)); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
