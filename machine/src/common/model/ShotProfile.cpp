// ShotProfile.cpp: the profile of an extraction, made from the profiles (Profiles.h, or the list given) and the settings of the user.

#include "ShotProfile.h"
#include "Profiles.h"
#include <string.h>

// The list in use, and those of its profiles the machine knows by their role. Filled at compile time: any static object may ask for it
struct ProfileList {
  const ShotProfile *const *profiles;
  uint8_t count;
  const ShotProfile *automatic, *manual, *time;
};
static const uint8_t BUILT_IN_COUNT = sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0]);
static_assert(BUILT_IN_COUNT <= PROFILE_PLACES, "the profiles of Profiles.h fit in a list");
static ProfileList list_ = {PROFILE_LIST, BUILT_IN_COUNT, &PROFILE_CURRENT_AUTO, &PROFILE_MANUAL, &PROFILE_TIME};
static const ShotProfile &autoProfile() { return *list_.automatic; }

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

ShotProfile makeAutoProfile(const MenuValues &values) {
  return makeMenuProfile(autoProfile(), values);
}

// The settings of the menu put in one phase (a copy). False: the phase is not done with them
static bool applyMenu(ProfilePhase &phase, const MenuValues &values) {
  // No pre-infusion volume: no pre-infusion, and no wait after it either
  if ((isPreinfusion(phase) || isWait(phase)) && values.preinfusionMl == 0) {
    return false;
  }
  if (isWait(phase) && values.waitSeconds == 0) {
    return false;
  }

  if (isPreinfusion(phase)) {
    ProfileTarget *end = const_cast<ProfileTarget *>(preinfusionEnd(phase));   // (the phase is a copy)
    if (values.preinfusionMl == PREINFUSION_AUTO) {
      // "Auto": no volume, the puck tells when it is full
      phase.targetCount = 1;
      phase.targets[0].type = PROFILE_TARGET_RESISTANCE;
      phase.targets[0].op = PROFILE_OP_GTE;
      phase.targets[0].value = 0.0f;
    } else if (end) {
      end->type = PROFILE_TARGET_PUMPED;
      end->value = (float)values.preinfusionMl;
    }
    if (values.timeoutSeconds > 0) {    // the timeout chosen on the phone
      phase.durationSeconds = values.timeoutSeconds;
    }
    if (values.preinfusionPump > 0) {   // the level chosen on the phone
      phase.pump.mode = PROFILE_PUMP_LEVEL;
      phase.pump.level = values.preinfusionPump;
    }
  }
  if (isWait(phase)) {
    phase.durationSeconds = values.waitSeconds;
  }
  // The pressure chosen by the user replaces the one the main extraction holds. Before the flow limit, which keeps it as its limit
  // of pressure.
  if (phase.kind == PROFILE_KIND_BREW && values.pressureBar > 0.0f && phase.pump.mode == PROFILE_PUMP_PRESSURE) {
    phase.pump.pressureBar = values.pressureBar;
  }
  // The flow limit applies to the main extraction only. A constant flow keeps its own regulation: the limit caps what it measures.
  if (phase.kind == PROFILE_KIND_BREW && values.flowLimitMlPerS > 0.0f && phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
    phase.pump.flowMlPerS = values.flowLimitMlPerS;
  } else if (phase.kind == PROFILE_KIND_BREW && values.flowLimitMlPerS > 0.0f) {
    phase.pump.mode = PROFILE_PUMP_FLOW;
    phase.pump.flowMlPerS = values.flowLimitMlPerS;
    phase.adjustable = 0;   // its pressure is now a ceiling that is usually not reached: a turn would do nothing that shows
  }
  return true;
}

ShotProfile makeMenuProfile(const ShotProfile &source, const MenuValues &values) {
  ShotProfile profile = source;
  profile.phaseCount = 0;
  for (uint8_t i = 0; i < source.phaseCount; i++) {
    ProfilePhase phase = source.phases[i];
    if (applyMenu(phase, values)) {
      profile.phases[profile.phaseCount++] = phase;
    }
  }
  return profile;
}

// (one phase at a time: a whole profile would be a large frame on the stack)
bool menuProfileNeedsPressure(const ShotProfile &source, const MenuValues &values) {
  for (uint8_t i = 0; i < source.phaseCount; i++) {
    ProfilePhase phase = source.phases[i];
    if (applyMenu(phase, values) && (phase.requiredSensors() & PROFILE_SENSOR_PRESSURE)) {
      return true;
    }
  }
  return false;
}

uint16_t profileVolumeMl() {
  for (uint8_t i = 0; i < autoProfile().phaseCount; i++) {
    const ProfileTarget *target = autoProfile().phases[i].find(PROFILE_TARGET_VOLUMETRIC);
    if (target) {
      return (uint16_t)target->value;
    }
  }
  return 0;
}

uint16_t profilePreinfusionMl() {
  for (uint8_t i = 0; i < autoProfile().phaseCount; i++) {
    const ProfilePhase &phase = autoProfile().phases[i];
    const ProfileTarget *end = preinfusionEnd(phase);
    if (isPreinfusion(phase) && end) {
      return preinfusionSetting(*end);
    }
  }
  return 0;
}

uint16_t profileWaitSeconds() {
  for (uint8_t i = 0; i < autoProfile().phaseCount; i++) {
    if (isWait(autoProfile().phases[i])) {
      return autoProfile().phases[i].durationSeconds;
    }
  }
  return 0;
}

uint16_t profilePreinfusionTimeoutSeconds() {
  for (uint8_t i = 0; i < autoProfile().phaseCount; i++) {
    if (isPreinfusion(autoProfile().phases[i])) {
      return autoProfile().phases[i].durationSeconds;
    }
  }
  return 0;
}

ShotProfile makeManualProfile() {
  return *list_.manual;
}

ShotProfile makeTimeProfile(uint16_t seconds) {
  ShotProfile profile = *list_.time;
  profile.phases[0].durationSeconds = seconds;
  return profile;
}

const ShotProfile &profileOfSlot(uint8_t slot) {
  for (uint8_t i = 0; i < list_.count; i++) {
    const ShotProfile *profile = list_.profiles[i];
    if (!profile->utility && profile->slot == slot) {
      return *profile;
    }
  }
  return autoProfile();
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
  return list_.time->phases[0].durationSeconds;
}

ProfileStyle profileStyle(uint8_t index) {
  const ShotProfile *profile = &profileAt(index);
  if (profile->utility) {
    return PROFILE_STYLE_UTILITY;
  }
  if (profile == list_.manual) {
    return PROFILE_STYLE_MANUAL;
  }
  return profile == list_.time ? PROFILE_STYLE_TIME : PROFILE_STYLE_VOLUME;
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

// The menu: the profiles of the list, in its order, without those that need a sensor that is not fitted
struct ProfileMenu {
  const ShotProfile *profiles[PROFILE_PLACES];
  uint8_t count;

  ProfileMenu() { fill(); }
  void fill() {
    count = 0;
    for (uint8_t i = 0; i < list_.count; i++) {
      if ((list_.profiles[i]->requiredSensors() & ~FITTED_SENSORS) == 0) {
        profiles[count++] = list_.profiles[i];
      }
    }
  }
};

// Made at the first use (so it is ready whatever asks for it, even a static object)
static ProfileMenu &profileMenu() {
  static ProfileMenu menu;
  return menu;
}

const ShotProfile *const *builtInProfiles(uint8_t &count) {
  count = BUILT_IN_COUNT;
  return PROFILE_LIST;
}

static const ShotProfile *findId(const ShotProfile *const *profiles, uint8_t count, const char *id) {
  for (uint8_t i = 0; i < count; i++) {
    if (strcmp(profiles[i]->id, id) == 0) {
      return profiles[i];
    }
  }
  return nullptr;
}

static uint16_t keptSlots_ = 0;

bool profileSlotKept(uint8_t slot) {
  return (keptSlots_ >> slot & 1) != 0;
}

bool profileUseList(const ShotProfile *const *profiles, uint8_t count, uint16_t keptSlots) {
  const ShotProfile *automatic = findId(profiles, count, PROFILE_CURRENT_AUTO.id);
  if (automatic == nullptr || count > PROFILE_PLACES) {
    return false;
  }
  // "Manual" and "Time" keep a profile when the list has them not: what is asked of them (the default of the duration) has an answer
  const ShotProfile *manual = findId(profiles, count, PROFILE_MANUAL.id);
  const ShotProfile *time = findId(profiles, count, PROFILE_TIME.id);
  list_ = {profiles, count, automatic, manual != nullptr ? manual : &PROFILE_MANUAL, time != nullptr ? time : &PROFILE_TIME};
  keptSlots_ = keptSlots;
  profileMenu().fill();
  return true;
}

bool profileInMenu(const ShotProfile &profile) {
  return (profile.requiredSensors() & ~FITTED_SENSORS) == 0;
}

uint8_t profileCount() {
  return profileMenu().count;
}

uint8_t profileIndexOfSlot(uint8_t slot) {
  uint8_t autoIndex = 0;
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (!profileAt(i).utility && profileAt(i).slot == slot) {
      return i;
    }
    if (&profileAt(i) == list_.automatic) {
      autoIndex = i;
    }
  }
  return autoIndex;
}

const ShotProfile &profileAt(uint8_t index) {
  return index < profileCount() ? *profileMenu().profiles[index] : autoProfile();
}

const char *profileNameOfSlot(uint8_t slot) {
  for (uint8_t i = 0; i < list_.count; i++) {
    const ShotProfile *profile = list_.profiles[i];
    if (!profile->utility && profile->slot == slot) {
      return profile->shortName;
    }
  }
  return autoProfile().shortName;
}
