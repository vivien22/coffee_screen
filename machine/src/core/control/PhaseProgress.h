/*
  PhaseProgress: how far a phase is, as the screen shows it (the countdowns of the fields, the progress arc). Small calculations
  over a phase of the profile, its time and its water, which the sequencer (ExtractionController) gives: it knows which phase runs.
  Functions, not a class: they keep nothing between two calls.

  Pure logic (no Arduino) (test/test_phase_progress.cpp).
*/

#pragma once
#include <stdint.h>
#include "../../common/model/ShotProfile.h"

// The part of a duration that went by, 0 to 1 (limitMs > 0)
inline float timePart(uint32_t elapsedMs, uint32_t limitMs) {
  const float done = elapsedMs / (float)limitMs;
  return done > 1.0f ? 1.0f : done;
}

// Seconds left of a duration, rounded up (5, 4, 3, 2, 1); 0 once it has elapsed
inline uint16_t secondsLeftRoundedUp(uint32_t durationMs, uint32_t elapsedMs) {
  if (elapsedMs >= durationMs) {
    return 0;
  }
  return (uint16_t)((durationMs - elapsedMs + 999UL) / 1000UL);
}

// The wait of a profile (s): its pre-infusion phase whose pump is off (the last one if it has several); 0 without
inline float waitSecondsOf(const ShotProfile &profile) {
  float total = 0.0f;
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    const ProfilePhase &phase = profile.phases[i];
    if (phase.kind == PROFILE_KIND_PREINFUSION && !phase.pumpRuns()) {
      total = (float)phase.durationSeconds;
    }
  }
  return total;
}

// What the volume field shows in a pre-infusion, in tenths of ml, given the water sent since the phase started: the water LEFT to
// send, rounded up, so that 0.0 is never shown while some is still owed (the phase ends when nothing is left: phaseOver()); in an
// "Auto" pre-infusion (no volume to reach) the water SENT so far, counting up, to the nearest tenth as every volume that is counted
inline uint16_t preinfusionTenthsShown(const ProfilePhase &phase, float sentMl) {
  const ProfileTarget *pumped = phase.find(PROFILE_TARGET_PUMPED);
  if (pumped) {
    const float left = pumped->value - sentMl;
    if (left <= 0.0f) {
      return 0;
    }
    const uint16_t tenths = (uint16_t)(left * 10.0f + 0.999f);   // (not a ceilf(): 7.7 ml is a hair more than 77 tenths in a float)
    return tenths > 0 ? tenths : 1;                              // the last drop, under a thousandth of the tenth
  }
  return (sentMl > 0.0f) ? (uint16_t)(sentMl * 10.0f + 0.5f) : 0;
}

// The phase is a pre-infusion in volume whose water tells how far it is. Not an "Auto" one (it ends when the puck resists), nor one
// without a volume to reach. Asked BEFORE the water is read: reading it at this very moment costs the flow sensor a reading of the
// clock and a short time without interrupts, which a phase that shows no progress must not pay on every pass.
inline bool pumpedPartKnown(const ProfilePhase &phase) {
  const ProfileTarget *pumped = phase.find(PROFILE_TARGET_PUMPED);
  return !phase.find(PROFILE_TARGET_RESISTANCE) && pumped && pumped->value > 0.0f;
}

// How far a pre-infusion in volume is (its water), 0 to 1; negative when nothing tells it (pumpedPartKnown() false)
inline float pumpedPart(const ProfilePhase &phase, float sentMl) {
  if (!pumpedPartKnown(phase)) {
    return -1.0f;
  }
  const ProfileTarget *pumped = phase.find(PROFILE_TARGET_PUMPED);
  const float done = sentMl / pumped->value;
  return done < 0.0f ? 0.0f : (done > 1.0f ? 1.0f : done);
}
