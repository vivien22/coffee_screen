/*
  SettingsStore: the settings (model/Settings.h) and the values the machine learns, as they are kept in the data flash.

  It knows WHERE each value is and how it is checked when read back: a blank or unknown flash gives the defaults, and a stored value
  out of its valid range takes its default. No migration of older layouts. It does not decide WHEN to write: the machine and
  storage/StorageScheduler.h do.

  Two zones, in two blocks of the data flash (storage/FlashMap.h; the picture: docs/flash_map.html):

  The SETTINGS, what the user set, written only when one is changed (SETTINGS_ADDRESS, 128 bytes):
     +0   the settings of the machine, 8 bytes: [marker][flush][warm][profile: its slot][steaming temperature][duration of "Time"]
                                               [boiler off][free]
     +8   the settings of the phone, 8 bytes:  [offset][standby][steaming timeout][scale gain][flow gain][screen off][free][checksum]
     +16  the calibrations, 8 bytes:           [zero of the pressure transducer: float][pressure of the OPV: float]
     +24  the values of each profile, 9 records of 9 bytes by SLOT:
                                               [temperature][volume][pre-infusion][wait][flow limit][pressure held: bar, 0 = none]
                                               [pump][timeout][checksum]
     +105 the water of the tank, 4 bytes:     [distance full: 1 byte, mm][look of the drop][distance empty: 2 bytes, mm]
                                               no checksum: a blank or impossible value is its default
     +109 free (19 bytes)
  The marker tells a written zone from a blank or older one: without it the whole zone takes its defaults. Change SETTINGS_MAGIC
  when the layout of the zone changes.

  What the machine LEARNED, written after an extraction (LEARNED_ADDRESS, 128 bytes):
     +0   the signature of the zone, 4 bytes (LEARNED_SIGNATURE: change it when the layout of the zone changes)
     +4   the stop delay learned on the scale (float, seconds)
     +8   what was learned for each profile, 9 records of 12 bytes by SLOT:
                                               [stop delay: float, s][loss: float, ml][loss from 1 bar: tenths of ml]
                                               [first drop: its delay in tenths of s][its typical water in halves of ml][free]
     +116 free (12 bytes)
  Without its signature the zone is blanked: every learned value takes its default. A blank value (0xFF) is "not learned".
  The loss of a profile is one of its settings (Settings::loss) but the machine corrects it after a weighed cup: it is kept here, so
  that an extraction does not write the block of the settings.

  A slot is the "slot" of the JSON of the profile (model/ShotProfile.h), not its place in the menu. The two records of a slot that no
  profile of the firmware has are kept blank (load() blanks them once, at the first start without the profile).
  Every read and write goes through Flash.h, each save in ONE block operation per zone touched (none when nothing changed).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/Settings.h"
#include "FlashMap.h"

// ----- The zone of the settings
static const int MACHINE_SETTINGS_ADDRESS = SETTINGS_ADDRESS;
static const int MACHINE_SETTINGS_SIZE = 8;
enum MachineSettingsByte : uint8_t { MACHINE_MARKER, MACHINE_FLUSH, MACHINE_WARM, MACHINE_PROFILE, MACHINE_STEAMING, MACHINE_TIME, MACHINE_BOILER };
static const int BOILER_ADDRESS = MACHINE_SETTINGS_ADDRESS + MACHINE_BOILER;   // BOILER_OFF there, anything else (blank) = on
static const uint8_t BOILER_OFF = 0xB0;

static const int SETTINGS_REMOTE_ADDRESS = MACHINE_SETTINGS_ADDRESS + MACHINE_SETTINGS_SIZE;
static const int SETTINGS_REMOTE_SIZE = 8;

// The zero of the pressure transducer (its ratio of the 5 V at 0 bar) taken by the console line "c zero": blank = the nominal one.
// The pressure where the OPV opens, measured by "c opv [count] save" (bar): blank or out of range = none. Only shown.
static const int PRESSURE_ZERO_ADDRESS = SETTINGS_REMOTE_ADDRESS + SETTINGS_REMOTE_SIZE;
static const int OPV_PRESSURE_ADDRESS = PRESSURE_ZERO_ADDRESS + (int)sizeof(float);

static const int PROFILE_VALUES_ADDRESS = OPV_PRESSURE_ADDRESS + (int)sizeof(float);
static const int PROFILE_RECORD_SIZE = 9;
static const int WATER_SETTINGS_ADDRESS = PROFILE_VALUES_ADDRESS + PROFILE_SLOTS * PROFILE_RECORD_SIZE;
static const int WATER_SETTINGS_SIZE = 4;
static_assert(WATER_SETTINGS_ADDRESS + WATER_SETTINGS_SIZE <= SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE, "the settings fit in their zone");

// ----- The zone of the learned values
static const int LEARNED_SIGNATURE_SIZE = 4;
static const int SCALE_STOP_DELAY_ADDRESS = LEARNED_ADDRESS + LEARNED_SIGNATURE_SIZE;
static const int LEARNED_RECORDS_ADDRESS = SCALE_STOP_DELAY_ADDRESS + (int)sizeof(float);
static const int LEARNED_RECORD_SIZE = 12;
enum LearnedByte : uint8_t { LEARNED_STOP_DELAY = 0, LEARNED_LOSS = 4, LEARNED_BAR_LOSS = 8, LEARNED_DROP_DELAY = 9, LEARNED_DROP_VOLUME = 10 };
static_assert(LEARNED_RECORDS_ADDRESS + PROFILE_SLOTS * LEARNED_RECORD_SIZE <= LEARNED_ADDRESS + LEARNED_ZONE_SIZE, "the learned values fit in their zone");

// Where a value learned for the profile of this SLOT is
inline int learnedAddress(uint8_t slot, LearnedByte value) {
  return LEARNED_RECORDS_ADDRESS + (slot < PROFILE_SLOTS ? slot : 0) * LEARNED_RECORD_SIZE + value;
}

// Learned values to write together (saveLearned()): only those marked are written
struct LearnedUpdate {
  bool stopDelay, barLoss, firstDrop, scaleStopDelay;
  float stopDelaySeconds;        // of the flow sensors, for the profile
  float barLossMl;               // the loss counted from 1 bar of the profile
  float dropDelaySeconds;        // the first drop of the profile: -1 for a value not learned
  float dropTypicalMl;
  float scaleStopDelaySeconds;   // one for the machine
};

// Every save returns true once all its bytes are in the data flash, false when a block could not be written (storage/Flash.h)
class SettingsStore {
  public:
    // Reads the settings. A zone without its marker or signature is written again, with the defaults; what a removed profile left is blanked.
    Settings load() const;

    // Writes the settings of the machine and of the profiles (and the loss of each profile, which is in the zone of the learned values):
    // ONE block operation per zone that changed, and none when nothing changed (storage/Flash.h): it can be called as often as wanted
    // without wearing the flash. The machine calls it a moment after the last change, never during an extraction (MachineControl,
    // StorageScheduler).
    bool save(const Settings &settings) const;

    // The settings of the phone (the fields of Settings from tempOffset to waterLook but the pump and the timeout of the pre-infusion, which each profile keeps; load() reads them too). One block operation when they changed.
    bool saveRemote(const Settings &settings) const;

    // The delay (seconds of flow) by which the pump stops before the target, learned by the machine for each profile, given by its
    // place in the menu (STOP_DELAY_* in Config.h). A blank flash gives the default.
    float loadProfileStopDelay(uint8_t profile) const;
    bool saveProfileStopDelay(uint8_t profile, float seconds) const;
    // The one of the AUTO profile (the slot 0)
    float loadStopDelay() const;
    bool saveStopDelay(float seconds) const;

    // The loss counted from 1 bar of a profile, given by its place in the menu
    float loadBarLoss(uint8_t profile) const;
    bool saveBarLoss(uint8_t profile, float ml) const;
    // The first drop of a profile: -1 for a value never learned
    void loadFirstDrop(uint8_t profile, float &delaySeconds, float &typicalMl) const;
    bool saveFirstDrop(uint8_t profile, float delaySeconds, float typicalMl) const;

    // The delay learned on the weight of the scale
    float loadScaleStopDelay() const;
    bool saveScaleStopDelay(float seconds) const;

    // Several learned values (those of a profile, given by its place in the menu, and the delay of the scale) in ONE block operation
    bool saveLearned(uint8_t profile, const LearnedUpdate &update) const;

    // The slot goes to another profile (the ESP32): its settings and all that was learned for it are blanked, the next load() gives it its
    // defaults. The caller reads the settings again, else the next save() writes the old ones back. One block operation per zone.
    bool forgetProfile(uint8_t slot) const;

    // The same bytes before it, to put back if the change of profile then fails. What the slot learned is only in the flash
    struct SlotRecords {
      uint8_t values[PROFILE_RECORD_SIZE];
      uint8_t learned[LEARNED_RECORD_SIZE];
    };
    SlotRecords slotRecords(uint8_t slot) const;
    bool restoreSlot(uint8_t slot, const SlotRecords &records) const;

    // The zero of the pressure transducer: PRESSURE_ZERO_RATIO when none was taken (or out of PRESSURE_ZERO_MIN/MAX_RATIO)
    float loadPressureZero() const;
    bool savePressureZero(float ratio) const;   // one block operation

    // The pressure of the OPV measured last (bar), 0 when none was stored
    float loadOpvPressure() const;
    bool saveOpvPressure(float bar) const;     // one block operation
    bool holdsOpvPressure(float bar) const;    // the very bytes of this value are read back

  private:
    bool write(const Settings &settings, bool freshSettings, bool freshLearned) const;
};
