// ShotProfile.cpp: the profile of an extraction, made from the constant profiles of Profiles.h and the settings of the user.

#include "ShotProfile.h"
#include "Profiles.h"

// A phase of the pre-infusion kind whose pump runs is the pre-infusion itself; the one whose pump is off is the wait (the puck soaks).
static bool isPreinfusion(const ProfilePhase &phase) {
  return phase.kind == PROFILE_KIND_PREINFUSION && phase.pumpRuns();
}

static bool isWait(const ProfilePhase &phase) {
  return phase.kind == PROFILE_KIND_PREINFUSION && !phase.pumpRuns();
}

// What ends the pre-infusion of a profile that takes the settings of the menu: its volume, or the puck ("Auto")
static const ProfileTarget *preinfusionEnd(const ProfilePhase &phase) {
  const ProfileTarget *pumped = phase.find(PROFILE_TARGET_PUMPED);
  return pumped ? pumped : phase.find(PROFILE_TARGET_RESISTANCE);
}

// The setting of the pre-infusion that says the same (ml, or PREINFUSION_AUTO)
static uint16_t preinfusionSetting(const ProfileTarget &end) {
  return end.type == PROFILE_TARGET_RESISTANCE ? PREINFUSION_AUTO : (uint16_t)end.value;
}

ShotProfile makeAutoProfile(uint16_t preinfusionMl, uint16_t waitSeconds, float flowLimitMlPerS, uint8_t preinfusionPump,
                            uint16_t timeoutSeconds) {
  return makeMenuProfile(PROFILE_CURRENT_AUTO, preinfusionMl, waitSeconds, flowLimitMlPerS, preinfusionPump, timeoutSeconds);
}

ShotProfile makeMenuProfile(const ShotProfile &source, uint16_t preinfusionMl, uint16_t waitSeconds, float flowLimitMlPerS,
                            uint8_t preinfusionPump, uint16_t timeoutSeconds, float pressureBar) {
  ShotProfile profile = source;
  profile.phaseCount = 0;

  for (uint8_t i = 0; i < source.phaseCount; i++) {
    ProfilePhase phase = source.phases[i];

    // No pre-infusion volume: no pre-infusion, and no wait after it either
    if ((isPreinfusion(phase) || isWait(phase)) && preinfusionMl == 0) {
      continue;
    }
    if (isWait(phase) && waitSeconds == 0) {
      continue;
    }

    if (isPreinfusion(phase)) {
      ProfileTarget *end = const_cast<ProfileTarget *>(preinfusionEnd(phase));   // (the phase is a copy)
      if (preinfusionMl == PREINFUSION_AUTO) {
        // "Auto": no volume, the puck tells when it is full
        phase.targetCount = 1;
        phase.targets[0].type = PROFILE_TARGET_RESISTANCE;
        phase.targets[0].op = PROFILE_OP_GTE;
        phase.targets[0].value = 0.0f;
      } else if (end) {
        end->type = PROFILE_TARGET_PUMPED;
        end->value = (float)preinfusionMl;
      }
      if (timeoutSeconds > 0) {    // the timeout chosen on the phone
        phase.durationSeconds = timeoutSeconds;
      }
      if (preinfusionPump > 0) {   // the level chosen on the phone
        phase.pump.mode = PROFILE_PUMP_LEVEL;
        phase.pump.level = preinfusionPump;
      }
    }
    if (isWait(phase)) {
      phase.durationSeconds = waitSeconds;
    }
    // The pressure chosen by the user replaces the one the main extraction holds. Before the flow limit, which keeps it as its limit
    // of pressure.
    if (phase.kind == PROFILE_KIND_BREW && pressureBar > 0.0f && phase.pump.mode == PROFILE_PUMP_PRESSURE) {
      phase.pump.pressureBar = pressureBar;
    }
    // The flow limit applies to the main extraction only. A constant flow keeps its own regulation: the limit caps what it measures.
    if (phase.kind == PROFILE_KIND_BREW && flowLimitMlPerS > 0.0f && phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
      phase.pump.flowMlPerS = flowLimitMlPerS;
    } else if (phase.kind == PROFILE_KIND_BREW && flowLimitMlPerS > 0.0f) {
      phase.pump.mode = PROFILE_PUMP_FLOW;
      phase.pump.flowMlPerS = flowLimitMlPerS;
    }

    profile.phases[profile.phaseCount++] = phase;
  }

  return profile;
}

uint16_t profileVolumeMl() {
  for (uint8_t i = 0; i < PROFILE_CURRENT_AUTO.phaseCount; i++) {
    const ProfileTarget *target = PROFILE_CURRENT_AUTO.phases[i].find(PROFILE_TARGET_VOLUMETRIC);
    if (target) {
      return (uint16_t)target->value;
    }
  }
  return 0;
}

uint16_t profilePreinfusionMl() {
  for (uint8_t i = 0; i < PROFILE_CURRENT_AUTO.phaseCount; i++) {
    const ProfilePhase &phase = PROFILE_CURRENT_AUTO.phases[i];
    const ProfileTarget *end = preinfusionEnd(phase);
    if (isPreinfusion(phase) && end) {
      return preinfusionSetting(*end);
    }
  }
  return 0;
}

uint16_t profileWaitSeconds() {
  for (uint8_t i = 0; i < PROFILE_CURRENT_AUTO.phaseCount; i++) {
    if (isWait(PROFILE_CURRENT_AUTO.phases[i])) {
      return PROFILE_CURRENT_AUTO.phases[i].durationSeconds;
    }
  }
  return 0;
}

uint16_t profilePreinfusionTimeoutSeconds() {
  for (uint8_t i = 0; i < PROFILE_CURRENT_AUTO.phaseCount; i++) {
    if (isPreinfusion(PROFILE_CURRENT_AUTO.phases[i])) {
      return PROFILE_CURRENT_AUTO.phases[i].durationSeconds;
    }
  }
  return 0;
}

ShotProfile makeManualProfile() {
  return PROFILE_MANUAL;
}

ShotProfile makeTimeProfile(uint16_t seconds) {
  ShotProfile profile = PROFILE_TIME;
  profile.phases[0].durationSeconds = seconds;
  return profile;
}

const ShotProfile &profileOfSlot(uint8_t slot) {
  for (const ShotProfile *profile : PROFILE_LIST) {
    if (profile->slot == slot) {
      return *profile;
    }
  }
  return PROFILE_CURRENT_AUTO;
}

ProfileJsonValues profileJsonValues(const ShotProfile &profile) {
  ProfileJsonValues values = {profileVolumeMl(), profilePreinfusionMl(), profileWaitSeconds(), profilePreinfusionTimeoutSeconds()};
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    const ProfilePhase &phase = profile.phases[i];
    const ProfileTarget *volume = phase.find(PROFILE_TARGET_VOLUMETRIC);
    const ProfileTarget *end = preinfusionEnd(phase);
    if (volume) {
      values.volume = (uint16_t)volume->value;
    }
    if (isPreinfusion(phase) && end) {
      values.preinfusion = preinfusionSetting(*end);
      values.timeout = phase.durationSeconds;
    }
    if (isWait(phase)) {
      values.wait = phase.durationSeconds;
    }
  }
  return values;
}

uint16_t profileTimeSeconds() {
  return PROFILE_TIME.phases[0].durationSeconds;
}

ProfileStyle profileStyle(uint8_t index) {
  const ShotProfile *profile = &profileAt(index);
  if (profile == &PROFILE_MANUAL) {
    return PROFILE_STYLE_MANUAL;
  }
  return profile == &PROFILE_TIME ? PROFILE_STYLE_TIME : PROFILE_STYLE_VOLUME;
}

// The usual quadratic easing curves; fraction is the part of the time of the transition that went by
float transitionProgress(uint8_t transition, float fraction) {
  if (transition == PROFILE_TRANSITION_INSTANT || fraction >= 1.0f) {
    return 1.0f;
  }
  if (fraction <= 0.0f) {
    return 0.0f;
  }
  const float rest = 1.0f - fraction;
  switch (transition) {
    case PROFILE_TRANSITION_EASE_IN:     return fraction * fraction;
    case PROFILE_TRANSITION_EASE_OUT:    return 1.0f - rest * rest;
    case PROFILE_TRANSITION_EASE_IN_OUT: return fraction < 0.5f ? 2.0f * fraction * fraction : 1.0f - 2.0f * rest * rest;
    default:                             return fraction;   // LINEAR
  }
}

// The sensors fitted on this machine: the Out sensor always is, the pressure transducer as Config.h says
static const uint8_t FITTED_SENSORS = PROFILE_SENSOR_FLOW_OUT
#ifdef PRESSURE_SENSOR
  | PROFILE_SENSOR_PRESSURE
#endif
  ;

// The menu: the profiles of PROFILE_LIST, in its order, without those that need a sensor that is not fitted
struct ProfileMenu {
  const ShotProfile *profiles[sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0])];
  uint8_t count;

  ProfileMenu() : count(0) {
    for (const ShotProfile *profile : PROFILE_LIST) {
      if ((profile->requiredSensors() & ~FITTED_SENSORS) == 0) {
        profiles[count++] = profile;
      }
    }
  }
};

// Made at the first use (so it is ready whatever asks for it, even a static object)
static const ProfileMenu &profileMenu() {
  static const ProfileMenu menu;
  return menu;
}

uint8_t profileCount() {
  return profileMenu().count;
}

uint8_t profileIndexOfSlot(uint8_t slot) {
  uint8_t autoIndex = 0;
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (profileAt(i).slot == slot) {
      return i;
    }
    if (&profileAt(i) == &PROFILE_CURRENT_AUTO) {
      autoIndex = i;
    }
  }
  return autoIndex;
}

const ShotProfile &profileAt(uint8_t index) {
  return index < profileCount() ? *profileMenu().profiles[index] : PROFILE_CURRENT_AUTO;
}

const char *profileNameOfSlot(uint8_t slot) {
  for (const ShotProfile *profile : PROFILE_LIST) {
    if (profile->slot == slot) {
      return profile->shortName;
    }
  }
  return PROFILE_CURRENT_AUTO.shortName;
}
