/*
  settings: the values the user can change and save (temperature setpoint, volume,
  steaming temperature, pre-infusion volume, wait time, flush time and warm up volume).
  Stored in EEPROM with a magic byte: a blank or unknown EEPROM gives the defaults, and the
  loaded values are always clamped to their valid range. No migration of older layouts.
*/

#pragma once
#include <Arduino.h>
#include "../coffee/ShotProfile.h"   // profileAt()

// What each profile keeps for itself (asked by the user 2026-12-08), by SLOT. The others settings are those of the machine.
struct ProfileValues {
  int16_t temperature, volume, preinfusion, preinfusionWait, flowLimit, preinfusionPump, preinfusionTimeout;
  float loss;
};
static const uint8_t PROFILE_SLOTS = 8;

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
  int16_t warm;                  // ml, water of the warm up of the cup (long push of the select button)
  int16_t profile;               // the profile chosen by turning the encoder at rest (coffee/ShotProfile.h, profileAt()), the place in the menu

  // Not on the screen of the machine: changed from the phone (settings/RemoteSettings.h), stored apart (saveRemote())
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

  int16_t timeSeconds;           // s, the duration of the "Time" profile (set on the machine, stored apart: TIME_SECONDS_ADDRESS)

  ProfileValues stored[PROFILE_SLOTS];   // those of the other profiles, by slot (the one of the chosen profile is stale)

  uint8_t slot() const { return profileAt((uint8_t)profile).slot; }

  // The values of the chosen profile, out of the fields and back into them
  ProfileValues current() const {
    return {temperature, volume, preinfusion, preinfusionWait, flowLimit, preinfusionPump, preinfusionTimeout, loss};
  }
  void apply(const ProfileValues &values) {
    temperature = values.temperature;
    volume = values.volume;
    preinfusion = values.preinfusion;
    preinfusionWait = values.preinfusionWait;
    flowLimit = values.flowLimit;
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

  // What the extraction uses: 0 (none) when the profile does not take them
  int16_t usedPreinfusion() const { return profileAt((uint8_t)profile).menu ? preinfusion : 0; }
  int16_t usedWait() const { return profileAt((uint8_t)profile).menu ? preinfusionWait : 0; }
  int16_t usedFlowLimit() const { return profileAt((uint8_t)profile).takesFlowLimit() ? flowLimit : 0; }
};

// The defaults of the profile of a slot: its JSON, and those of the machine for what a JSON does not say
ProfileValues profileDefaults(uint8_t slot);

// Where the settings of the phone are in the EEPROM: after the journal and its curves, in what was free (tools/journal_clear.cpp
// erases up to here only). A signature, the eight values and a checksum: without both (never written: the content of such an area is
// not known) the eight values are the defaults. The shorter areas of before (7 bytes: five values; 8 bytes: with the gain of the
// scale; 9 bytes: with both gains) are still read: their values are kept, the missing ones take their defaults.
static const int SETTINGS_REMOTE_ADDRESS = 8100;
static const int SETTINGS_REMOTE_SIZE = 10;     // the whole area up to the log of the restarts (8110)
static const int SETTINGS_REMOTE_OLD_SIZE = 7;   // the shortest area still read

// The stop delay learned on the scale (float, seconds; coffee/ScaleVolume.h): after the settings of the phone, out of what
// journal_clear erases. Blank (NaN) or out of range = SCALE_STOP_DELAY_DEFAULT_S.
static const int SCALE_STOP_DELAY_ADDRESS = 8130;   // after the log of the restarts (settings/BootLog.h, 8110..8126)

// The stop delay learned for each profile but the AUTO one (float, seconds; decided by the user 2026-12-06: one per profile), by SLOT
// (coffee/ShotProfile.h: not the place in the menu), the slot 1 first. The AUTO profile keeps the one at address 6 (loadStopDelay()).
// Blank or out of range = STOP_DELAY_DEFAULT_S.
static const int PROFILE_STOP_DELAY_ADDRESS = 8140;
static const uint8_t PROFILE_STOP_DELAY_SLOTS = 8;   // slots 1..8 (the profiles use 1..7: the place of the slot 8 holds first drops)
// The loss counted from 1 bar (coffee/FlowVolume.h) of each profile, by SLOT, one byte each in tenths of ml. Blank (255) or out of
// range = DEFAULT_BAR_LOSS_ML.
static const int BAR_LOSS_ADDRESS = 8172;   // .. 8179
// The first drop learned for each profile (coffee/FirstDrop.h), by SLOT: two bytes, the delay from 1 bar in tenths of a second and the
// typical water of that interval in halves of ml. Blank (255) = not learned. The data flash had no 16 free bytes in a row: the pairs
// are in the free places left between the other values (8096..8099, 8127..8128 after the log of the restarts, 8134..8139 after the
// scale delay, 8168..8171 = the unused slot 8 of the stop delays).
static const int FIRST_DROP_ADDRESSES[8] = {8096, 8098, 8127, 8134, 8136, 8138, 8168, 8170};
// The zero of the pressure transducer (its ratio of the 5 V at 0 bar) taken by the console line "c zero": a float, blank = the nominal
static const int PRESSURE_ZERO_ADDRESS = 8180;
// The duration of the "Time" profile (int16, seconds): blank or out of TIME_MIN_SECONDS..TIME_MAX_SECONDS = the one of its JSON
static const int TIME_SECONDS_ADDRESS = 8184;
// The boiler switched off from the phone or the page (Settings::boiler): BOILER_OFF there, anything else (blank) = on
static const int BOILER_ADDRESS = 8186;
static const uint8_t BOILER_OFF = 0xB0;
// The values of the profiles (ProfileValues), PROFILE_SLOTS records of PROFILE_RECORD_SIZE bytes (the values, then a checksum), after
// the curves of the journal (CURVE_AREA_END, settings/Journal.h)
static const int PROFILE_VALUES_ADDRESS = 8000;
static const int PROFILE_RECORD_SIZE = 12;

class SettingsStore {
  public:
    Settings load() const;

    // Writes the settings (the 22 bytes at address 0) in ONE block operation of the data flash, and none when nothing changed
    // (settings/Flash.h): it can be called as often as wanted without wearing the EEPROM. The machine calls it a moment after the
    // last change, never during an extraction (CoffeeMachine).
    void save(const Settings &settings) const;

    // The delay (seconds of flow) by which the pump stops before the target, learned by the machine (STOP_DELAY_* in
    // Config.h). Not a setting of the user: it has its own place, after the loss. A blank EEPROM gives the default.
    // The settings of the phone (the last eight of Settings; load() reads them too). One block operation when they changed.
    void saveRemote(const Settings &settings) const;

    float loadStopDelay() const;
    void saveStopDelay(float seconds) const;

    // The same for a profile, given by its place in the menu (kept under its slot; the AUTO profile: loadStopDelay() / saveStopDelay())
    float loadProfileStopDelay(uint8_t profile) const;
    void saveProfileStopDelay(uint8_t profile, float seconds) const;

    // The loss counted from 1 bar of a profile, given by its place in the menu
    float loadBarLoss(uint8_t profile) const;
    void saveBarLoss(uint8_t profile, float ml) const;
    // The first drop of a profile (FIRST_DROP_ADDRESSES): -1 for a value never learned
    void loadFirstDrop(uint8_t profile, float &delaySeconds, float &typicalMl) const;
    void saveFirstDrop(uint8_t profile, float delaySeconds, float typicalMl) const;

    // The zero of the pressure transducer: PRESSURE_ZERO_RATIO when none was taken (or out of PRESSURE_ZERO_MIN/MAX_RATIO)
    float loadPressureZero() const;
    void savePressureZero(float ratio) const;   // one block operation

    // The same for the delay learned on the weight of the scale (its own place, SCALE_STOP_DELAY_ADDRESS)
    float loadScaleStopDelay() const;
    void saveScaleStopDelay(float seconds) const;
};
