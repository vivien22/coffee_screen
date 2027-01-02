/*
  ShotProfile: the phases of an extraction, in the data layout of the GaggiMate profiles (docs/profiles/*.json, schema of GaggiMate:
  a phase has a kind, a valve, a duration, a transition, a pump and targets that end it). On the Nano R4 there is no JSON parser: the
  profiles are converted by tools/profile_to_header.py into src/common/model/Profiles.h (a constant table), and the same structures would be
  filled by a parser on the ESP32.

  What the machine understands (the rest of the format is refused by the converter):
    - kind: PREINFUSION or BREW (the two kinds of GaggiMate)
    - pump: a LEVEL (0..100 %, of the dimmer), a FLOW (ml/s, with an optional pressure LIMIT in bar) or a PRESSURE (bar, with an
      optional flow LIMIT in ml/s), as the "pump" object of GaggiMate ({target, pressure, flow}: the value that is not the target is
      the limit, 0 = none). The flow and the pressure are held by the regulation of the pump (FlowLimit.h, PressureControl.h).
      Not GaggiMate: a CONSTANT_FLOW pump ("constant-flow" in the JSON, asked by the user 2026-12-08) runs
      at full power for CONSTANT_FLOW_SETTLE_MS, measures the flow through the puck (In - Out) for CONSTANT_FLOW_MEASURE_MS, then
      keeps it from climbing above that flow (a ceiling held by FlowLimit on In - Out): as the puck erodes it resists less, and the
      pump is lowered instead of letting the flow rise. Its "flow" (> 0) caps the measured flow, its "pressure" is a limit as for FLOW.
      A HELD_FLOW pump is a GaggiMate flow of -1 ("maintain flow"), after a phase that regulates a PRESSURE only: it holds the flow the
      phase before had at its end. Here it is the flow through the puck (In - Out), on GaggiMate the one of the pump. If that phase did not
      hold its pressure, it holds HELD_FLOW_DEFAULT_ML_PER_S of the pump instead (pump/PumpController.h). Its "pressure" is a limit as for FLOW.
    - transition: how the setpoint of the pump goes from the value at the start of the phase to the one of the phase: INSTANT, or
      LINEAR / EASE_IN / EASE_OUT / EASE_IN_OUT over its duration (s). "adaptive": it starts from the MEASURED value (pressure or
      flow), else from the setpoint of the previous phase. Its duration may be water instead of seconds ("target" of the transition,
      see ProfileRamp): the ramp then moves with what arrives in the cup or with what is pumped, whatever the time it takes.
    - targets: PUMPED (the water that went into the boiler, In - Out, since the start of the phase), VOLUMETRIC (the volume in the
      cup), PRESSURE (bar, the filtered pressure) and FLOW (ml/s, In - Out), with an operator GTE or LTE. Not GaggiMate: RESISTANCE
    - duration: seconds, 0 = no limit of the phase
    - adjustable (not GaggiMate): the encoder changes the pressure of the phase while it runs, for this extraction only (asked by the user
      2026-12-26). Only with a pump that regulates a PRESSURE.
    - temperature: ignored (the temperature is the setting of the machine, decided by the user 2026-12-06)
  The plain structures (no constructor, no default value) keep them aggregates in C++11, so the table can be written as constants.
  The values of the user are put in a copy of the profile when the extraction starts, as GaggiMate adjusts its profile in memory:
  those of MenuValues.h go into the profiles marked "menu" only (makeMenuProfile()); the target volume of the menu
  replaces every VOLUMETRIC target of any profile (ExtractionController::update(), the only value of the menu that overrides a JSON).
*/

#pragma once
#include <stdint.h>
#include "../config/Config.h"   // PREINFUSION_AUTO
#include "MenuValues.h"

#define PROFILE_MAX_PHASES   10
#define PROFILE_MAX_TARGETS  3

enum ProfileKind : uint8_t { PROFILE_KIND_PREINFUSION, PROFILE_KIND_BREW };
// PROFILE_PUMP_CONSTANT_FLOW has no profile today: kept on purpose for one to come (the user, 2026-12-27), it is not dead code
enum ProfilePumpMode : uint8_t { PROFILE_PUMP_LEVEL, PROFILE_PUMP_FLOW, PROFILE_PUMP_PRESSURE, PROFILE_PUMP_CONSTANT_FLOW,
                                 PROFILE_PUMP_HELD_FLOW };
// PROFILE_TARGET_RESISTANCE is NOT a GaggiMate target: the phase ends when the puck resists (see PuckResistance.h); its value is not
// used. Written by makeMenuProfile() for the "Auto" pre-infusion of the menu, or by the JSON ("resistance", decided by the user 2026-12-24).
// Only in a PREINFUSION phase whose pump runs (the converter refuses it elsewhere). It needs no sensor: without the pressure the flow tells it.
enum ProfileTargetType : uint8_t {
  PROFILE_TARGET_PUMPED, PROFILE_TARGET_VOLUMETRIC, PROFILE_TARGET_RESISTANCE, PROFILE_TARGET_PRESSURE, PROFILE_TARGET_FLOW
};
enum ProfileOperator : uint8_t { PROFILE_OP_GTE, PROFILE_OP_LTE };
enum ProfileTransition : uint8_t {
  PROFILE_TRANSITION_INSTANT, PROFILE_TRANSITION_LINEAR, PROFILE_TRANSITION_EASE_IN, PROFILE_TRANSITION_EASE_OUT,
  PROFILE_TRANSITION_EASE_IN_OUT
};
// What makes a ramp move (the "target" of the GaggiMate transition), always counted from the start of the phase
enum ProfileRamp : uint8_t {
  PROFILE_RAMP_TIME,     // "time": the seconds
  PROFILE_RAMP_CUP,      // "volumetric": what arrives in the cup (g on the scale, else ml of the flow sensors)
  PROFILE_RAMP_PUMPED    // "pumped": the water that goes into the boiler (In - Out, ml)
};

struct ProfileTarget {
  uint8_t type;    // ProfileTargetType
  uint8_t op;      // ProfileOperator
  float value;     // ml, bar or ml/s
};

struct ProfilePump {
  uint8_t mode;          // ProfilePumpMode
  uint8_t level;         // % (LEVEL mode)
  float flowMlPerS;      // ml/s: the setpoint in FLOW mode, the limit in PRESSURE mode, the cap of the measure in CONSTANT_FLOW (0 = none)
  float pressureBar;     // bar: the setpoint in PRESSURE mode, the limit in FLOW, CONSTANT_FLOW and HELD_FLOW modes (0 = none)
};

struct ProfilePhase {
  const char *name;
  uint8_t kind;               // ProfileKind
  uint8_t valve;              // 1 = open
  uint16_t durationSeconds;   // 0 = no limit; in a utility, the wait for the start button (the pump off)
  uint8_t transition;         // ProfileTransition
  uint8_t adaptive;           // 1 = the transition starts from the measured value
  uint8_t rampOver;           // ProfileRamp
  uint8_t adjustable;         // 1 = the encoder changes its pressure while it runs (ExtractionController::turnPressure())
  float transitionSeconds;    // the length of the ramp, in s, or in ml / g when it follows the water; 0 = see PhaseSetpoint::followsWater()
  ProfilePump pump;
  uint8_t targetCount;
  ProfileTarget targets[PROFILE_MAX_TARGETS];

  // The pump runs in this phase
  bool pumpRuns() const { return pump.mode != PROFILE_PUMP_LEVEL || pump.level > 0; }

  // The sensors the phase needs (ProfileSensor bits, see below):
  //   pressure: a pump in PRESSURE mode, a pressure limit or a pressure target
  //   flow Out: a constant flow or a held one, which holds In - Out while it moves the pump
  uint8_t requiredSensors() const;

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

// The sensors a profile may need and a machine may lack (bits). What every machine has (the probe, the flow In) is not listed, and
// neither is the scale: it comes and goes during the day, a profile never depends on it.
enum ProfileSensor : uint8_t {
  PROFILE_SENSOR_PRESSURE = 1,   // the transducer (PRESSURE_SENSOR)
  PROFILE_SENSOR_FLOW_OUT = 2    // the water back through the OPV, measured by the Out sensor (always fitted)
};

inline uint8_t ProfilePhase::requiredSensors() const {
  // (a held flow follows a phase that regulates a pressure, which needs the transducer anyway)
  const bool pressureLimit = pump.mode != PROFILE_PUMP_LEVEL && pump.mode != PROFILE_PUMP_PRESSURE && pump.pressureBar > 0.0f;

  uint8_t sensors = 0;
  if (pump.mode == PROFILE_PUMP_PRESSURE || pressureLimit || find(PROFILE_TARGET_PRESSURE)) {
    sensors |= PROFILE_SENSOR_PRESSURE;
  }
  if (pump.mode == PROFILE_PUMP_CONSTANT_FLOW || pump.mode == PROFILE_PUMP_HELD_FLOW) {
    sensors |= PROFILE_SENSOR_FLOW_OUT;
  }
  return sensors;
}

struct ShotProfile {
  const char *id;          // the "id" of the JSON (the name of the file without .json if it has none)
  const char *label;
  const char *shortName;   // shown on the screen when the profile is chosen (the "shortName" of the JSON, else the label)
  uint8_t menu;            // 1 = the pre-infusion and wait (and flow limit, see takesFlowLimit()) set by the user apply to it (makeMenuProfile())
  uint8_t utility : 1;         // 1 = not a coffee ("Clean"): last in the menu, no settings of its own, nothing of it is kept (no journal, nothing
                           // learned, no result on the screen). Everything that differs is read from this one flag
  uint8_t unheated : 1;        // 1 = a utility whose "temperature" is 0: no heat while it runs ("Descale", ExtractionController::descaling())
  uint8_t slot;            // its number in the data flash ("slot" of the JSON, 0 = AUTO): NOT its place in the menu, see profileIndexOfSlot()
  uint8_t phaseCount;
  ProfilePhase phases[PROFILE_MAX_PHASES];

  // A flow limit of the user applies: not to a profile that does not take the settings, nor to a constant flow, which sets its own
  // flow (asked by the user 2026-12-08)
  bool takesFlowLimit() const {
    for (uint8_t i = 0; i < phaseCount; i++) {
      if (phases[i].pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
        return false;
      }
    }
    return menu != 0;
  }

  // The pressure its main extraction holds, when the user may choose it (the setting "pressure", asked by the user 2026-12-24): a
  // profile that takes the settings of the menu and whose main extraction regulates a pressure ("Flat"). 0: not such a profile.
  // Read from the phases: nothing to declare in the JSON.
  float heldPressureBar() const {
    for (uint8_t i = 0; menu && i < phaseCount; i++) {
      if (phases[i].kind == PROFILE_KIND_BREW && phases[i].pump.mode == PROFILE_PUMP_PRESSURE) {
        return phases[i].pump.pressureBar;
      }
    }
    return 0.0f;
  }
  bool takesPressure() const { return heldPressureBar() > 0.0f; }

  // The first drop can be found as "1 bar, then a learned delay" (volume/FirstDrop.h), read from the phases as they will run (the
  // copy made with the settings of the menu: a wait of 0 s is not there): nothing to declare in the JSON.
  //   - a VOLUMETRIC target: the cup is counted (MANUAL, Time and a profile that only ends on time or pressure have nothing to correct)
  //   - the pump runs in EVERY phase: a soak with the pump off (the wait of the menu, Bloom) lets the drop come when the puck has
  //     drained, so a delay after 1 bar says nothing of it
  // The pressure transducer is needed too: without a pressure 1 bar is never seen and nothing happens.
  bool countsFirstDrop() const {
    bool volumetric = false;
    for (uint8_t i = 0; i < phaseCount; i++) {
      if (!phases[i].pumpRuns()) {
        return false;
      }
      volumetric = volumetric || phases[i].find(PROFILE_TARGET_VOLUMETRIC) != 0;
    }
    return volumetric;
  }

  // The volume target that ends the extraction during this phase, or 0 (writable, as ProfilePhase::find()): the one of the phase, and
  // for a phase of the pre-infusion without one, the target of the main phase that follows. A puck that lets everything through fills
  // the cup during the pre-infusion too: the extraction must not go on past its target (asked by the user 2026-12-24). A main
  // phase without a volume target has none, on purpose: the profile ends it on something else.
  ProfileTarget *volumeTarget(uint8_t phaseIndex) {
    ProfileTarget *target = phases[phaseIndex].find(PROFILE_TARGET_VOLUMETRIC);
    if (phases[phaseIndex].kind != PROFILE_KIND_PREINFUSION) {
      return target;
    }

    for (uint8_t i = phaseIndex + 1; !target && i < phaseCount; i++) {
      target = phases[i].find(PROFILE_TARGET_VOLUMETRIC);
    }
    return target;
  }

  // The time (s) of the phases before this one: phaseCount gives the whole programme. For a profile that runs on time alone
  // ("Time", a utility)
  uint16_t secondsBefore(uint8_t phaseIndex) const {
    uint16_t seconds = 0;
    for (uint8_t i = 0; i < phaseIndex; i++) {
      seconds += phases[i].durationSeconds;
    }
    return seconds;
  }

  // A phase ends on the water pumped: how long the programme of a utility lasts is not known, its durations are then only safeties
  bool pumpsVolumes() const {
    for (uint8_t i = 0; i < phaseCount; i++) {
      if (phases[i].find(PROFILE_TARGET_PUMPED)) {
        return true;
      }
    }
    return false;
  }

  // The phases before this one in which the pump runs: phaseCount gives those of the whole programme. They are the steps of a utility
  // that the screen counts ("3/5")
  uint8_t pumpPhasesBefore(uint8_t phaseIndex) const {
    uint8_t count = 0;
    for (uint8_t i = 0; i < phaseIndex; i++) {
      count += phases[i].pumpRuns() ? 1 : 0;
    }
    return count;
  }

  // The sensors the profile needs (ProfileSensor bits), read from what its phases do: nothing to declare in the JSON. A utility does without the
  // transducer, whatever its phases regulate: the flow sensors take its place (ExtractionController::wayBlocked())
  uint8_t requiredSensors() const {
    if (utility) {
      return PROFILE_SENSOR_FLOW_OUT;
    }
    uint8_t sensors = 0;
    for (uint8_t i = 0; i < phaseCount; i++) {
      sensors |= phases[i].requiredSensors();
    }
    return sensors;
  }
  bool needsPressure() const { return (requiredSensors() & PROFILE_SENSOR_PRESSURE) != 0; }
};

// Is the target reached by this value (ml, bar, ml/s)?
inline bool targetReached(const ProfileTarget &target, float value) {
  return target.op == PROFILE_OP_LTE ? value <= target.value : value >= target.value;
}

// The part of a transition done after `fraction` (0..1) of its time: 0 at the start, 1 at the end (INSTANT: 1 at once). The usual
// easing curves (quadratic).
float transitionProgress(uint8_t transition, float fraction);

// NOT generic: this is the layer that applies the settings of the menu of THIS machine (MenuValues.h) to a profile
// marked "menu": true (PROFILE_CURRENT_AUTO of Profiles.h, "Bloom" and "Flat"). It finds the pre-infusion and the wait by their kind
// and by whether the pump runs, so it expects the layout of current_auto.json. Any other profile (Adaptive, a GaggiMate JSON loaded on the
// ESP32) does not go through it: it is given as it is to ExtractionController::startProfile().
//
// The profile for an extraction, from the template `source` (makeAutoProfile(): docs/profiles/current_auto.json):
// "values" says what each setting does to it. The volume target of the main phase is the one of the settings, given on every pass (see
// ExtractionController::update()).
ShotProfile makeMenuProfile(const ShotProfile &source, const MenuValues &values);
bool menuProfileNeedsPressure(const ShotProfile &source, const MenuValues &values);   // ShotProfile::needsPressure() of makeMenuProfile()
ShotProfile makeAutoProfile(const MenuValues &values);   // makeMenuProfile() of the AUTO profile

// The values of the AUTO profile that are the defaults of the settings (blank EEPROM): the volume in the cup of the main phase,
// the pumped volume of the pre-infusion and the duration of the wait. 0 if the profile has no such phase.
uint16_t profileVolumeMl();
uint16_t profilePreinfusionMl();
uint16_t profileWaitSeconds();
uint16_t profilePreinfusionTimeoutSeconds();   // the duration of the pre-infusion phase

// The profile with this slot, in the menu or not; unknown: the AUTO one
const ShotProfile &profileOfSlot(uint8_t slot);
// The values written in a profile, the defaults of its settings: what the JSON does not say is taken from the AUTO profile
struct ProfileJsonValues { uint16_t volume, preinfusion, wait, timeout; };
ProfileJsonValues profileJsonValues(const ShotProfile &profile);

// The MANUAL profile: one phase, the pump runs until a push
ShotProfile makeManualProfile();

// ----- The profiles the user chooses by turning the encoder at rest (decided 2026-12-06) -----
// An INDEX is a place in the menu: the profiles of PROFILE_LIST of Profiles.h (generated: the coffees in alphabetical order of
// their short names, then the utilities) that this machine can run, i.e. whose sensors are all fitted (Config.h). It can change from
// one firmware to the next. What is written in the data flash (the choice of the user, the learned stop
// delay, the journal) is the SLOT of the profile, which never changes (asked by the user 2026-12-08).
uint8_t profileCount();
const ShotProfile &profileAt(uint8_t index);   // an index out of range gives the AUTO profile
uint8_t profileIndexOfSlot(uint8_t slot);      // the place in the menu; a slot that no profile of the menu has: the AUTO profile's
const char *profileNameOfSlot(uint8_t slot);   // the short name, in the menu or not (an old line of the journal); unknown: the AUTO one

// What a profile of the list aims at (asked by the user 2026-12-07): a VOLUME in the cup (the AUTO profile, the profiles of the JSON),
// nothing (MANUAL: until a push) or a TIME (as MANUAL, with the duration of the settings), or the end of its programme (UTILITY). All but VOLUME run as a manual
// extraction.
enum ProfileStyle : uint8_t { PROFILE_STYLE_VOLUME, PROFILE_STYLE_MANUAL, PROFILE_STYLE_TIME, PROFILE_STYLE_UTILITY };
ProfileStyle profileStyle(uint8_t index);

// ----- The profiles come from Profiles.h, compiled in, unless a list is given: the ESP32 reads its own from files (storage/ProfileFilesXiao.h).
// At the start or at rest only: every place in the menu may change, and nothing of the old list may be in use.
static const uint8_t PROFILE_PLACES = 12;   // the most profiles a list has: the dots of the profile screen have room for no more
// The coffees in the order of the menu, then the utilities; one of them must be "current_auto". The profiles stay where they are as long as
// the list is in use. false: refused (no "current_auto", or too many), the list in use stays.
// keptSlots: a bit per slot without a profile now, but whose profile is expected back (its file is damaged): its values stay in the flash
bool profileUseList(const ShotProfile *const *profiles, uint8_t count, uint16_t keptSlots = 0);
bool profileSlotKept(uint8_t slot);
const ShotProfile *const *builtInProfiles(uint8_t &count);   // those of Profiles.h, in the same order
bool profileInMenu(const ShotProfile &profile);              // false: a sensor it needs is not fitted

ShotProfile makeTimeProfile(uint16_t seconds);   // the "Time" profile with its duration
uint16_t profileTimeSeconds();                   // the duration of the JSON: the default of the setting
