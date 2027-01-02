/*
  Settings: the values the user can change (temperature setpoint, volume, steaming temperature, pre-infusion volume, wait time,
  flush time, warm up volume, the profile chosen and what each profile keeps for itself), as plain data with their own logic
  (switchProfile(), the values an extraction uses). Every layer may read them.

  How they are kept in the data flash is not here: storage/SettingsStore.h.
*/

#pragma once
#include <Arduino.h>
#include "MenuValues.h"
#include "ShotProfile.h"   // profileAt()

// What each profile keeps for itself (asked by the user 2026-12-08), by SLOT. The others settings are those of the machine.
struct ProfileValues {
  int16_t temperature, volume, preinfusion, preinfusionWait, flowLimit, pressureBar, preinfusionPump, preinfusionTimeout;
  float loss;
};
// How the drop of the main screen shows the water of the tank (Settings::waterLook)
enum WaterLook : uint8_t { WATER_LOOK_FILL, WATER_LOOK_NUMBER };   // the first one is the default

static const uint8_t PROFILE_SLOTS = 9;   // the slots 0..8: one digit in "s @<slot>" (console/ConsoleCommands.cpp, the app)

struct Settings {
  // The fields marked * are the values of the profile chosen (see ProfileValues and switchProfile())
  int16_t temperature;   // * degrees C (BrewingTemp: the setpoint of the brewing)
  int16_t volume;        // ml
  int16_t preinfusion;       // ml, 0 = no pre-infusion
  int16_t preinfusionWait;   // s, 0 = no wait
  int16_t flush;             // s, duration of the flush (short push of the select button)
  float loss;                // ml, water that does not end in the cup (puck, backflush), see Config.h
  int16_t steamingTemperature;   // degrees C (SteamingTemp: the setpoint of the steaming mode)
  int16_t flowLimit;             // tenths of ml/s, the flow limit of the main extraction, 0 = off (see pump/FlowLimit.h)
  int16_t pressureBar;           // * bar, the pressure the main extraction holds, for a profile that lets it be chosen
                                 // (ShotProfile::takesPressure(): "Flat"); 0 for a profile that holds none
  int16_t warm;                  // ml, water of the warm up of the cup (long push of the select button)
  int16_t profile;               // the profile chosen by turning the encoder at rest (model/ShotProfile.h, profileAt()), the place in the menu
  int16_t utility;               // the utility chosen over it ("Clean"): its place in the menu, 0 = none (the coffees come first). In RAM only:
                                 // `profile` stays the coffee, with its values, and it is what a restart gives back

  // Not on the screen of the machine: changed from the phone (console/RemoteSettings.h), stored apart (saveRemote())
  int16_t tempOffset;            // degrees C, the probe reads this much above the water at the grouphead (TEMPERATURE_OFFSET)
  int16_t standbyMinutes;        // 0 = no standby
  int16_t steamTimeoutMinutes;   // 0 = the steaming mode is never left by itself
  int16_t preinfusionPump;       // % of the dimmer during the pre-infusion, 0 = the level of the profile
  int16_t preinfusionTimeout;    // s, the timeout of the pre-infusion, in volume as in "Auto" (default: the profile's)
  int16_t scaleStopGain;         // tenths, how fast the stop delay of the scale is learned (SCALE_STOP_GAIN_TENTHS)
  int16_t flowStopGain;          // tenths, the same for the delay of the flow sensors (STOP_DELAY_GAIN_TENTHS)
  int16_t screenOffMinutes;      // the screen goes off this long after the standby began, 0 = never
  int16_t boiler;                // 1 = the heater works, 0 = never heats (asked by the user 2026-12-08: the machine stays on during the
                                 // development without heating), stored at BOILER_ADDRESS

  // The water level sensor of the tank (drivers/WaterLevel.h): of no use without it
  int16_t tankFullMm;            // mm, from the sensor to the water at 100 %
  int16_t tankEmptyMm;           // mm, at 0 %
  int16_t waterLook;             // WaterLook: the drop that fills, or the percentage in it

  int16_t timeSeconds;           // s, the duration of the "Time" profile (set on the machine, stored apart: TIME_SECONDS_ADDRESS)

  ProfileValues stored[PROFILE_SLOTS];   // those of the other profiles, by slot (the one of the chosen profile is stale)

  // What the start button runs, and the name on the screen
  uint8_t chosenProfile() const { return (uint8_t)(utility ? utility : profile); }

  uint8_t slot() const { return profileAt((uint8_t)profile).slot; }

  // The values of the chosen profile, out of the fields and back into them
  ProfileValues current() const {
    return {temperature, volume, preinfusion, preinfusionWait, flowLimit, pressureBar, preinfusionPump, preinfusionTimeout, loss};
  }
  void apply(const ProfileValues &values) {
    temperature = values.temperature;
    volume = values.volume;
    preinfusion = values.preinfusion;
    preinfusionWait = values.preinfusionWait;
    flowLimit = values.flowLimit;
    pressureBar = values.pressureBar;
    preinfusionPump = values.preinfusionPump;
    preinfusionTimeout = values.preinfusionTimeout;
    loss = values.loss;
  }

  // Another profile (its place in the menu): the values of the one left are kept, those of the new one take the fields. In RAM only.
  void switchProfile(int16_t index) {
    stored[slot()] = current();
    profile = index;
    apply(stored[slot()]);
  }

  // All the settings of the profile chosen take their defaults, those of a profile never written, and only those. The one place that says so,
  // for the hold of the select button (ui/) as for the console ("s @<slot> defaults 1").
  void resetProfile();

  // What the extraction uses: 0 (none) when the profile does not take them
  int16_t usedPreinfusion() const { return profileAt((uint8_t)profile).menu ? preinfusion : 0; }
  int16_t usedWait() const { return profileAt((uint8_t)profile).menu ? preinfusionWait : 0; }
  int16_t usedPressure() const { return profileAt((uint8_t)profile).takesPressure() ? pressureBar : 0; }   // 0: the profile's own
  int16_t usedFlowLimit() const { return profileAt((uint8_t)profile).takesFlowLimit() ? flowLimit : 0; }

  // What the start button runs needs the pressure transducer, with the settings of the menu in it (without its pre-infusion a profile may need it no more)
  bool needsPressure() const;

  // All that the menu puts in the profile when an extraction starts: the only place where they are gathered
  MenuValues menuValues() const;
};

// Would an extraction with these settings (the profile chosen in them) use the first drop
// (ShotProfile::countsFirstDrop())? The list of the settings shows its two learned values only then.
bool usesFirstDrop(const Settings &view);

// The defaults of the profile of a slot: its JSON, and those of the machine for what a JSON does not say
ProfileValues profileDefaults(uint8_t slot);
