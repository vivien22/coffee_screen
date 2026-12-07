/*
  ShotProfile: the phases of an extraction, in the data layout of the GaggiMate profiles (docs/profiles/*.json, schema of GaggiMate:
  a phase has a kind, a valve, a duration, a transition, a pump and targets that end it). On the Nano R4 there is no JSON parser: the
  profiles are converted by tools/profile_to_header.py into src/coffee/Profiles.h (a constant table), and the same structures would be
  filled by a parser on the ESP32.

  What the machine understands (the rest of the format is refused by the converter):
    - kind: PREINFUSION or BREW (the two kinds of GaggiMate)
    - pump: a LEVEL (0..100 %, of the dimmer), a FLOW (ml/s, with an optional pressure LIMIT in bar) or a PRESSURE (bar, with an
      optional flow LIMIT in ml/s), as the "pump" object of GaggiMate ({target, pressure, flow}: the value that is not the target is
      the limit, 0 = none). The flow and the pressure are held by the regulation of the pump (FlowLimit.h, PressureControl.h).
    - transition: how the setpoint of the pump goes from the value at the start of the phase to the one of the phase: INSTANT, or
      LINEAR / EASE_IN / EASE_OUT / EASE_IN_OUT over its duration (s). "adaptive": it starts from the MEASURED value (pressure or
      flow), else from the setpoint of the previous phase.
    - targets: PUMPED (the water that went into the boiler, In - Out, since the start of the phase), VOLUMETRIC (the volume in the
      cup), PRESSURE (bar, the filtered pressure) and FLOW (ml/s, In - Out), with an operator GTE or LTE
    - duration: seconds, 0 = no limit of the phase
    - temperature: ignored (the temperature is the setting of the machine, decided by the user 2026-12-06)
  The plain structures (no constructor, no default value) keep them aggregates in C++11, so the table can be written as constants.
  The values of the user are put in a copy of the profile when the extraction starts, as GaggiMate adjusts its profile in memory:
  the pre-infusion, wait and flow limit of the menu go into the AUTO profile only (makeAutoProfile()); the target volume of the menu
  replaces every VOLUMETRIC target of any profile (ExtractionController::update(), the only value of the menu that overrides a JSON).
*/

#pragma once
#include <stdint.h>
#include "../Config.h"   // PREINFUSION_AUTO

#define PROFILE_MAX_PHASES   6
#define PROFILE_MAX_TARGETS  3

enum ProfileKind : uint8_t { PROFILE_KIND_PREINFUSION, PROFILE_KIND_BREW };
enum ProfilePumpMode : uint8_t { PROFILE_PUMP_LEVEL, PROFILE_PUMP_FLOW, PROFILE_PUMP_PRESSURE };
// PROFILE_TARGET_RESISTANCE is NOT a GaggiMate target: the "Auto" pre-infusion of the menu, made by makeAutoProfile() only (the
// converter of the JSON never writes it). The phase ends when the puck resists (see PuckResistance.h); its value is not used.
enum ProfileTargetType : uint8_t {
  PROFILE_TARGET_PUMPED, PROFILE_TARGET_VOLUMETRIC, PROFILE_TARGET_RESISTANCE, PROFILE_TARGET_PRESSURE, PROFILE_TARGET_FLOW
};
enum ProfileOperator : uint8_t { PROFILE_OP_GTE, PROFILE_OP_LTE };
enum ProfileTransition : uint8_t {
  PROFILE_TRANSITION_INSTANT, PROFILE_TRANSITION_LINEAR, PROFILE_TRANSITION_EASE_IN, PROFILE_TRANSITION_EASE_OUT,
  PROFILE_TRANSITION_EASE_IN_OUT
};

struct ProfileTarget {
  uint8_t type;    // ProfileTargetType
  uint8_t op;      // ProfileOperator
  float value;     // ml, bar or ml/s
};

struct ProfilePump {
  uint8_t mode;          // ProfilePumpMode
  uint8_t level;         // % (LEVEL mode)
  float flowMlPerS;      // ml/s: the setpoint in FLOW mode, the limit in PRESSURE mode (0 = none)
  float pressureBar;     // bar: the setpoint in PRESSURE mode, the limit in FLOW mode (0 = none)
};

struct ProfilePhase {
  const char *name;
  uint8_t kind;               // ProfileKind
  uint8_t valve;              // 1 = open
  uint16_t durationSeconds;   // 0 = no limit
  uint8_t transition;         // ProfileTransition
  uint8_t adaptive;           // 1 = the transition starts from the measured value
  float transitionSeconds;    // 0 = instant
  ProfilePump pump;
  uint8_t targetCount;
  ProfileTarget targets[PROFILE_MAX_TARGETS];

  // The pump runs in this phase
  bool pumpRuns() const { return pump.mode != PROFILE_PUMP_LEVEL || pump.level > 0; }

  // The first target of a type, or 0 (writable: the machine puts the values of the user in its copy of the profile)
  ProfileTarget *find(uint8_t type) {
    for (uint8_t i = 0; i < targetCount; i++) {
      if (targets[i].type == type) {
        return &targets[i];
      }
    }
    return 0;
  }
  const ProfileTarget *find(uint8_t type) const {
    for (uint8_t i = 0; i < targetCount; i++) {
      if (targets[i].type == type) {
        return &targets[i];
      }
    }
    return 0;
  }
};

struct ShotProfile {
  const char *id;          // the "id" of the JSON (the name of the file without .json if it has none)
  const char *label;
  const char *shortName;   // shown on the screen when the profile is chosen (the "shortName" of the JSON, else the label)
  uint8_t phaseCount;
  ProfilePhase phases[PROFILE_MAX_PHASES];

  // The profile needs the pressure transducer: a pump in PRESSURE mode, a pressure limit or a pressure target
  bool usesPressure() const {
    for (uint8_t i = 0; i < phaseCount; i++) {
      const ProfilePhase &phase = phases[i];
      if (phase.pump.mode == PROFILE_PUMP_PRESSURE || (phase.pump.mode == PROFILE_PUMP_FLOW && phase.pump.pressureBar > 0.0f) ||
          phase.find(PROFILE_TARGET_PRESSURE)) {
        return true;
      }
    }
    return false;
  }
};

// Is the target reached by this value (ml, bar, ml/s)?
inline bool targetReached(const ProfileTarget &target, float value) {
  return target.op == PROFILE_OP_LTE ? value <= target.value : value >= target.value;
}

// The part of a transition done after `fraction` (0..1) of its time: 0 at the start, 1 at the end (INSTANT: 1 at once). The usual
// easing curves (quadratic).
float transitionProgress(uint8_t transition, float fraction);

// NOT generic: this is the layer that applies the settings of the menu of THIS machine (pre-infusion, wait, flow limit) to the default
// profile PROFILE_CURRENT_AUTO of Profiles.h. It finds the pre-infusion and the wait by their kind and by whether the pump runs, so it
// expects the layout of that profile. Any other profile (Gagne, a GaggiMate JSON loaded on the ESP32) does not go through it: it is
// given as it is to ExtractionController::startProfile().
//
// The AUTO profile for an extraction, from the template (the profile of docs/profiles/current_auto.json):
//   preinfusionMl: water of the pre-infusion; 0 = no pre-infusion and no wait (both phases are removed); PREINFUSION_AUTO = "Auto":
//     the pre-infusion ends when the puck resists (a PROFILE_TARGET_RESISTANCE replaces its pumped volume); after
//     its duration without that, the extraction stops
//   waitSeconds: the wait after it; 0 = no wait (the phase is removed)
//   flowLimitMlPerS: > 0 puts the main extraction in FLOW mode at that flow; 0 = the template's pump
// The volume target of the main phase is the one of the settings, given on every pass (see ExtractionController::update()).
//   preinfusionPump: > 0 replaces the level (%) of the pump in the pre-infusion; 0 = the template's
//   timeoutSeconds: > 0 replaces the duration of the pre-infusion (in volume as in "Auto"); 0 = the template's
ShotProfile makeAutoProfile(uint16_t preinfusionMl, uint16_t waitSeconds, float flowLimitMlPerS, uint8_t preinfusionPump = 0,
                            uint16_t timeoutSeconds = 0);

// The values of the AUTO profile that are the defaults of the settings (blank EEPROM): the volume in the cup of the main phase,
// the pumped volume of the pre-infusion and the duration of the wait. 0 if the profile has no such phase.
uint16_t profileVolumeMl();
uint16_t profilePreinfusionMl();
uint16_t profileWaitSeconds();
uint16_t profilePreinfusionTimeoutSeconds();   // the duration of the pre-infusion phase

// The MANUAL profile: one phase, the pump runs until a push
ShotProfile makeManualProfile();

// ----- The profiles the user chooses by turning the encoder at rest (decided 2026-12-06) -----
// Index 0 is the AUTO profile of the menu (makeAutoProfile(): pre-infusion, wait and flow limit of the settings); the others are run as
// they are in their JSON, with the target volume of the menu. PROFILE_LIST of Profiles.h (generated: every JSON that is not "utility").
uint8_t profileCount();
const ShotProfile &profileAt(uint8_t index);   // an index out of range gives the AUTO profile

// What a profile of the list aims at (asked by the user 2026-12-07): a VOLUME in the cup (the AUTO profile, the profiles of the JSON),
// nothing (MANUAL: until a push) or a TIME (as MANUAL, with the duration of the settings). MANUAL and TIME run as a manual extraction.
enum ProfileStyle : uint8_t { PROFILE_STYLE_VOLUME, PROFILE_STYLE_MANUAL, PROFILE_STYLE_TIME };
ProfileStyle profileStyle(uint8_t index);

ShotProfile makeTimeProfile(uint16_t seconds);   // the "Time" profile with its duration
uint16_t profileTimeSeconds();                   // the duration of the JSON: the default of the setting
