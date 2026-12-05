/*
  ShotProfile: the phases of an extraction, in the data layout of the GaggiMate profiles (docs/profiles/*.json, schema of GaggiMate:
  a phase has a kind, a valve, a duration, a pump and targets that end it). On the Nano R4 there is no JSON parser: the profiles are
  converted by tools/profile_to_header.py into src/coffee/Profiles.h (a constant table), and the same structures would be filled by a
  parser on the ESP32.

  What the machine understands (the rest of the format is refused by the converter):
    - kind: PREINFUSION or BREW (the two kinds of GaggiMate)
    - pump: a LEVEL (0..100 %, of the dimmer) or a FLOW (ml/s: the level is corrected to keep the flow, see FlowLimit.h)
    - targets: PUMPED (the water that went into the boiler, In - Out, since the start) and VOLUMETRIC (the volume in the cup),
      with an operator GTE or LTE
    - duration: seconds, 0 = no limit of the phase
  The plain structures (no constructor, no default value) keep them aggregates in C++11, so the table can be written as constants.
  The values of the user (pre-infusion volume, wait, flow limit) are put in a copy of the profile when the extraction starts
  (makeAutoProfile()), as GaggiMate adjusts its profile in memory.
*/

#pragma once
#include <stdint.h>
#include "../Config.h"   // PREINFUSION_AUTO

#define PROFILE_MAX_PHASES   4
#define PROFILE_MAX_TARGETS  3

enum ProfileKind : uint8_t { PROFILE_KIND_PREINFUSION, PROFILE_KIND_BREW };
enum ProfilePumpMode : uint8_t { PROFILE_PUMP_LEVEL, PROFILE_PUMP_FLOW };
// PROFILE_TARGET_RESISTANCE is NOT a GaggiMate target: the "Auto" pre-infusion of the menu, made by makeAutoProfile() only (the
// converter of the JSON never writes it). The phase ends when the puck resists (see PuckResistance.h); its value is not used. With a
// pressure transducer it would become a GaggiMate "pressure" target.
enum ProfileTargetType : uint8_t { PROFILE_TARGET_PUMPED, PROFILE_TARGET_VOLUMETRIC, PROFILE_TARGET_RESISTANCE };
enum ProfileOperator : uint8_t { PROFILE_OP_GTE, PROFILE_OP_LTE };

struct ProfileTarget {
  uint8_t type;    // ProfileTargetType
  uint8_t op;      // ProfileOperator
  float value;     // ml
};

struct ProfilePump {
  uint8_t mode;          // ProfilePumpMode
  uint8_t level;         // % (LEVEL mode)
  float flowMlPerS;      // ml/s (FLOW mode)
};

struct ProfilePhase {
  const char *name;
  uint8_t kind;               // ProfileKind
  uint8_t valve;              // 1 = open
  uint16_t durationSeconds;   // 0 = no limit
  ProfilePump pump;
  uint8_t targetCount;
  ProfileTarget targets[PROFILE_MAX_TARGETS];

  // The pump runs in this phase
  bool pumpRuns() const { return pump.mode == PROFILE_PUMP_FLOW || pump.level > 0; }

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
  const char *label;
  uint8_t phaseCount;
  ProfilePhase phases[PROFILE_MAX_PHASES];
};

// Is the target reached by this value (ml)?
inline bool targetReached(const ProfileTarget &target, float value) {
  return target.op == PROFILE_OP_LTE ? value <= target.value : value >= target.value;
}

// NOT generic: this is the layer that applies the settings of the menu of THIS machine (pre-infusion, wait, flow limit) to the default
// profile PROFILE_CURRENT_AUTO of Profiles.h. It finds the pre-infusion and the wait by their kind and by whether the pump runs, so it
// expects the layout of that profile. Any other profile (a GaggiMate JSON loaded on the ESP32) does not go through it: it is given as
// it is to ExtractionController::startProfile().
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
