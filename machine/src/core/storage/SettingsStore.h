/*
  SettingsStore: the settings (model/Settings.h) and the values the machine learns, as they are kept in the data flash.

  It knows WHERE each value is and how it is checked when read back: a magic byte tells a written flash from a blank one, a blank
  or unknown flash gives the defaults, and a stored value out of its valid range takes its default. No migration of older
  layouts. It does not decide WHEN to write: the machine and storage/StorageScheduler.h do.

  Every read and write goes through Flash.h, each save in ONE block operation of the data flash (none when nothing changed).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/Settings.h"

// Where the settings of the phone are in the EEPROM: after the journal and its curves, in what was free (tools/journal_clear.cpp
// erases up to here only). A signature, the eight values and a checksum: without both (never written: the content of such an area is
// not known) the values are the defaults.
static const int SETTINGS_REMOTE_ADDRESS = 8100;
static const int SETTINGS_REMOTE_SIZE = 10;     // the whole area up to the log of the restarts (8110)

// The stop delay learned on the scale (float, seconds; volume/ScaleVolume.h): after the settings of the phone, out of what
// journal_clear erases. Blank (NaN) or out of range = SCALE_STOP_DELAY_DEFAULT_S.
static const int SCALE_STOP_DELAY_ADDRESS = 8130;   // after the log of the restarts (storage/BootLog.h, 8110..8126)

// The stop delay learned for each profile but the AUTO one (float, seconds; decided by the user 2026-12-06: one per profile), by SLOT
// (model/ShotProfile.h: not the place in the menu), the slot 1 first. The AUTO profile keeps the one at address 14 (loadStopDelay()).
// Blank or out of range = STOP_DELAY_DEFAULT_S.
static const int PROFILE_STOP_DELAY_ADDRESS = 8140;
static const uint8_t PROFILE_STOP_DELAY_SLOTS = 8;   // slots 1..8 (the profiles use 1..7: the place of the slot 8 holds first drops)
// The loss counted from 1 bar (volume/FlowVolume.h) of each profile, by SLOT, one byte each in tenths of ml. Blank (255) or out of
// range = DEFAULT_BAR_LOSS_ML.
static const int BAR_LOSS_ADDRESS = 8172;   // .. 8179
// The first drop learned for each profile (volume/FirstDrop.h), by SLOT: two bytes, the delay from 1 bar in tenths of a second and the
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
// The pressure where the OPV opens, measured by the console line "c opv [count] save": a float (bar), in what was free after the zero of
// the transducer and its neighbours (nothing moved). Blank or out of PRESSURE_OPV_STORED_MIN_BAR..PRESSURE_CAL_STOP_BAR = none. Only shown.
static const int OPV_PRESSURE_ADDRESS = 8187;   // .. 8190
// The values of the profiles (ProfileValues), PROFILE_SLOTS records of PROFILE_RECORD_SIZE bytes (the values, then a checksum), after
// the curves of the journal (CURVE_AREA_END, storage/Journal.h)
static const int PROFILE_VALUES_ADDRESS = 8000;
static const int PROFILE_RECORD_SIZE = 12;

class SettingsStore {
  public:
    Settings load() const;

    // Writes the settings (the 22 bytes at address 0) in ONE block operation of the data flash, and none when nothing changed
    // (storage/Flash.h): it can be called as often as wanted without wearing the EEPROM. The machine calls it a moment after the
    // last change, never during an extraction (MachineControl, StorageScheduler).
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

    // The pressure of the OPV measured last (bar), 0 when none was stored
    float loadOpvPressure() const;
    bool saveOpvPressure(float bar) const;     // one block operation; false: the flash did not take it

    // The same for the delay learned on the weight of the scale (its own place, SCALE_STOP_DELAY_ADDRESS)
    float loadScaleStopDelay() const;
    void saveScaleStopDelay(float seconds) const;
};
