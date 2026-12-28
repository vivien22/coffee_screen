// SettingsStore.cpp: layout of the settings and of the learned values in the data flash (see SettingsStore.h), validation of the
// stored values, writing of the bytes that changed.

#include "SettingsStore.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"
#include "Flash.h"
#include <string.h>

// The marker only tells a written zone from a blank or an older one. There is no migration of older layouts: change the value when
// the layout of the zone changes, the settings then take their defaults once (tools/mapping/flash_backup.py carries them over).
static const uint8_t SETTINGS_MAGIC = 0xAA;   // 0xAA: the records of the profiles have 9 bytes (the pressure held)
static const uint8_t LEARNED_SIGNATURE[LEARNED_SIGNATURE_SIZE] = {'L', 'R', 'N', '1'};

static_assert(TEMPERATURE_MAX <= 255 && TIME_MAX_SECONDS <= 255 && STANDBY_MINUTES_MAX <= 255 && PREINFUSION_TIMEOUT_MAX_SECONDS <= 255 &&
                WATER_LEVEL_FULL_MAX_MM < 255,
              "a setting is one byte in the data flash");

// The checksum of a record of `size` bytes (its last byte): of the bytes before it. A blank record (0xFF) and a zeroed one are refused.
static uint8_t checksum(const uint8_t *record, int size) {
  uint8_t sum = 0;
  for (int i = 0; i < size - 1; i++) {
    sum = (uint8_t)(sum + record[i]);
  }
  return (uint8_t)~sum;
}

// A value out of its limits = the default
static int16_t within(int value, int minimum, int maximum, int standard) {
  return (int16_t)((value >= minimum && value <= maximum) ? value : standard);
}

// The level of the pump in the pre-infusion: 0 (the profile's) or PREINFUSION_PUMP_MIN..100
static int16_t pumpLevel(int value) {
  return within(value, PREINFUSION_PUMP_MIN, PUMP_LEVEL_FULL, 0);
}

// False for the slot of a removed profile, or never given. Of all the profiles of the firmware: the menu leaves out those whose sensor is
// not fitted, and they keep their values.
static bool hasProfile(uint8_t slot) {
  return profileOfSlot(slot).slot == slot;
}

// Blanks what is left in the slots without a profile: the profile that takes the number later starts from its own defaults. Not that of a profile that is only
// missing for now (profileSlotKept())
static void blankFreeSlots() {
  uint8_t blank[LEARNED_RECORD_SIZE];   // the longer of the two records
  memset(blank, 0xFF, sizeof(blank));
  FlashRange ranges[2 * PROFILE_SLOTS];
  uint8_t count = 0;
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (!hasProfile(slot) && !profileSlotKept(slot)) {
      ranges[count++] = {PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, blank, PROFILE_RECORD_SIZE};
      ranges[count++] = {learnedAddress(slot, LEARNED_STOP_DELAY), blank, LEARNED_RECORD_SIZE};
    }
  }
  flashWrite(ranges, count);   // nothing to write once it is done
}

bool SettingsStore::forgetProfile(uint8_t slot) const {
  uint8_t blank[LEARNED_RECORD_SIZE];
  memset(blank, 0xFF, sizeof(blank));
  const FlashRange ranges[] = {
    {PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, blank, PROFILE_RECORD_SIZE},
    {learnedAddress(slot, LEARNED_STOP_DELAY), blank, LEARNED_RECORD_SIZE},
  };
  return flashWrite(ranges, 2).written;
}

SettingsStore::SlotRecords SettingsStore::slotRecords(uint8_t slot) const {
  SlotRecords records;
  flashGet(PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, records.values, sizeof(records.values));
  flashGet(learnedAddress(slot, LEARNED_STOP_DELAY), records.learned, sizeof(records.learned));
  return records;
}

bool SettingsStore::restoreSlot(uint8_t slot, const SlotRecords &records) const {
  const FlashRange ranges[] = {
    {PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, records.values, sizeof(records.values)},
    {learnedAddress(slot, LEARNED_STOP_DELAY), records.learned, sizeof(records.learned)},
  };
  return flashWrite(ranges, 2).written;
}

static float readFloat(int address) {
  float value;
  flashGet(address, value);
  return value;
}

// ------------------------------------------------------------
// The settings

// The record of a profile: [temperature][volume][pre-infusion][wait][limit][pressure][pump][timeout][checksum]
static void packProfile(uint8_t *record, const ProfileValues &values) {
  record[0] = (uint8_t)values.temperature;
  record[1] = (uint8_t)values.volume;
  record[2] = (uint8_t)values.preinfusion;
  record[3] = (uint8_t)values.preinfusionWait;
  record[4] = (uint8_t)values.flowLimit;
  record[5] = (uint8_t)values.pressureBar;
  record[6] = (uint8_t)values.preinfusionPump;
  record[7] = (uint8_t)values.preinfusionTimeout;
  record[PROFILE_RECORD_SIZE - 1] = checksum(record, PROFILE_RECORD_SIZE);
}

// False: no record there (blank, damaged). A value out of its limits is the default. The loss is with the learned values
// (learned false: that zone is not valid, the default).
static bool loadProfile(uint8_t slot, ProfileValues &values, bool learned) {
  uint8_t record[PROFILE_RECORD_SIZE];
  flashGet(PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, record, sizeof(record));
  if (record[PROFILE_RECORD_SIZE - 1] != checksum(record, PROFILE_RECORD_SIZE)) {
    return false;
  }
  const ProfileValues standard = profileDefaults(slot);
  values.temperature = within(record[0], BREWING_TEMPERATURE_MIN, BREWING_TEMPERATURE_MAX, standard.temperature);
  values.volume = within(record[1], VALUE_MIN, VOLUME_MAX, standard.volume);
  values.preinfusion = within(record[2], VALUE_MIN, PREINFUSION_AUTO, standard.preinfusion);
  values.preinfusionWait = within(record[3], VALUE_MIN, PREINFUSION_WAIT_MAX_SECONDS, standard.preinfusionWait);
  values.flowLimit = (record[4] == 0 || (record[4] >= FLOW_LIMIT_MIN_TENTHS && record[4] <= FLOW_LIMIT_MAX_TENTHS)) ? record[4] : standard.flowLimit;
  // A profile that holds no pressure keeps 0: its default, whatever is written
  values.pressureBar = within(record[5], PRESSURE_TARGET_MIN_BAR, PRESSURE_TARGET_MAX_BAR, standard.pressureBar);
  if (standard.pressureBar == 0) {
    values.pressureBar = 0;
  }
  values.preinfusionPump = pumpLevel(record[6]);
  values.preinfusionTimeout = within(record[7], PREINFUSION_TIMEOUT_MIN_SECONDS, PREINFUSION_TIMEOUT_MAX_SECONDS, standard.preinfusionTimeout);
  values.loss = learned ? readFloat(learnedAddress(slot, LEARNED_LOSS)) : standard.loss;
  if (!(values.loss >= 0.0f && values.loss <= LOSS_MAX_ML)) {   // false for NaN (blank) too
    values.loss = standard.loss;
  }
  return true;
}

// The settings of the phone: without its checksum the record was never written (or is damaged): the defaults
static void loadRemote(Settings &settings) {
  uint8_t record[SETTINGS_REMOTE_SIZE];
  flashGet(SETTINGS_REMOTE_ADDRESS, record, sizeof(record));
  const bool valid = record[SETTINGS_REMOTE_SIZE - 1] == checksum(record, SETTINGS_REMOTE_SIZE);

  settings.tempOffset = within(valid ? record[0] : -1, 0, TEMPERATURE_OFFSET_MAX, TEMPERATURE_OFFSET);
  settings.standbyMinutes = within(valid ? record[1] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_MINUTES);
  settings.steamTimeoutMinutes = within(valid ? record[2] : -1, 0, STEAM_TIMEOUT_MINUTES_MAX, STEAM_TIMEOUT_MINUTES);
  settings.scaleStopGain = within(valid ? record[3] : -1, 0, STOP_GAIN_MAX_TENTHS, SCALE_STOP_GAIN_TENTHS);
  settings.flowStopGain = within(valid ? record[4] : -1, 0, STOP_GAIN_MAX_TENTHS, STOP_DELAY_GAIN_TENTHS);
  settings.screenOffMinutes = within(valid ? record[5] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_SCREEN_OFF_MINUTES);
}

// The water of the tank. Its place was free in the zone, so blank, before these settings existed: the marker of the zone stays the
// same, a blank value is its default. written false: the zone is not valid.
static void loadWater(Settings &settings, bool written) {
  uint8_t record[WATER_SETTINGS_SIZE];
  flashGet(WATER_SETTINGS_ADDRESS, record, sizeof(record));
  settings.tankFullMm = within(written ? record[0] : -1, WATER_LEVEL_FULL_MIN_MM, WATER_LEVEL_FULL_MAX_MM, WATER_LEVEL_FULL_MM);
  settings.waterLook = within(written ? record[1] : -1, WATER_LOOK_FILL, WATER_LOOK_NUMBER, WATER_LOOK_FILL);
  settings.tankEmptyMm = within(written ? record[2] | record[3] << 8 : -1, WATER_LEVEL_EMPTY_MIN_MM, WATER_LEVEL_EMPTY_MAX_MM, WATER_LEVEL_EMPTY_MM);
}

// Reads the settings. A blank or unknown zone gives the defaults (and writes them); a stored value out of its limits takes its
// default.
Settings SettingsStore::load() const {
  Settings settings = {};

  uint8_t signature[LEARNED_SIGNATURE_SIZE];
  flashGet(LEARNED_ADDRESS, signature, sizeof(signature));
  const bool learned = memcmp(signature, LEARNED_SIGNATURE, sizeof(signature)) == 0;

  uint8_t machine[MACHINE_SETTINGS_SIZE];
  flashGet(MACHINE_SETTINGS_ADDRESS, machine, sizeof(machine));
  const bool written = machine[MACHINE_MARKER] == SETTINGS_MAGIC;
  if (!written) {
    memset(machine, 0xFF, sizeof(machine));   // what is in an unknown zone is not read: every value below takes its default
  }

  settings.flush = within(machine[MACHINE_FLUSH], FLUSH_MIN_SECONDS, FLUSH_MAX_SECONDS, DEFAULT_FLUSH_SECONDS);
  settings.warm = within(machine[MACHINE_WARM], WARM_MIN_ML, WARM_MAX_ML, DEFAULT_WARM_ML);
  // The flash holds the slot of the profile, the settings its place in the menu (a slot not in this firmware: the AUTO profile)
  settings.profile = profileIndexOfSlot(machine[MACHINE_PROFILE]);
  settings.steamingTemperature = within(machine[MACHINE_STEAMING], VALUE_MIN, TEMPERATURE_MAX, DEFAULT_STEAMING_TEMPERATURE);
  settings.timeSeconds = within(machine[MACHINE_TIME], TIME_MIN_SECONDS, TIME_MAX_SECONDS, profileTimeSeconds());
  settings.boiler = machine[MACHINE_BOILER] == BOILER_OFF ? 0 : 1;

  if (written) {
    loadRemote(settings);
  } else {
    settings.tempOffset = TEMPERATURE_OFFSET;
    settings.standbyMinutes = STANDBY_MINUTES;
    settings.steamTimeoutMinutes = STEAM_TIMEOUT_MINUTES;
    settings.scaleStopGain = SCALE_STOP_GAIN_TENTHS;
    settings.flowStopGain = STOP_DELAY_GAIN_TENTHS;
    settings.screenOffMinutes = STANDBY_SCREEN_OFF_MINUTES;
  }
  loadWater(settings, written);

  // The values of each profile: its record, or its defaults without one (blank zone, damaged record)
  bool missing = !written;
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (hasProfile(slot) && written && loadProfile(slot, settings.stored[slot], learned)) {
      continue;
    }
    settings.stored[slot] = profileDefaults(slot);
    if (!hasProfile(slot)) {
      continue;
    }
    missing = true;
    if (learned) {   // the loss the machine corrected stays the one of the profile, whatever happened to the block of the settings
      const float loss = readFloat(learnedAddress(slot, LEARNED_LOSS));
      if (loss >= 0.0f && loss <= LOSS_MAX_ML) {
        settings.stored[slot].loss = loss;
      }
    }
  }
  settings.apply(settings.stored[settings.slot()]);

  if (missing || !learned) {
    write(settings, !written, !learned);
  }
  blankFreeSlots();
  return settings;
}

bool SettingsStore::save(const Settings &settings) const {
  return write(settings, false, false);
}

// The two zones are built in RAM and written together: ONE block operation of the data flash (an erase and a program of 1 KB, see
// Flash.h) for each zone where something changed, none when nothing did. fresh: the zone is not read first, what this function does not
// write is blank (the settings of the phone and the calibrations; every learned value but the losses).
bool SettingsStore::write(const Settings &settings, bool freshSettings, bool freshLearned) const {
  uint8_t zone[SETTINGS_ZONE_SIZE];
  uint8_t learned[LEARNED_ZONE_SIZE];
  memset(zone, 0xFF, sizeof(zone));
  memset(learned, 0xFF, sizeof(learned));
  if (!freshSettings) {
    flashGet(SETTINGS_ADDRESS, zone, sizeof(zone));
  }
  if (!freshLearned) {
    flashGet(LEARNED_ADDRESS, learned, sizeof(learned));
  }

  uint8_t *machine = zone + (MACHINE_SETTINGS_ADDRESS - SETTINGS_ADDRESS);
  machine[MACHINE_MARKER] = SETTINGS_MAGIC;
  machine[MACHINE_FLUSH] = (uint8_t)settings.flush;
  machine[MACHINE_WARM] = (uint8_t)settings.warm;
  machine[MACHINE_PROFILE] = settings.slot();
  machine[MACHINE_STEAMING] = (uint8_t)settings.steamingTemperature;
  machine[MACHINE_TIME] = (uint8_t)settings.timeSeconds;

  // The profiles: the one chosen from the fields, the others as kept. The loss of each goes with what the machine learned.
  memcpy(learned, LEARNED_SIGNATURE, sizeof(LEARNED_SIGNATURE));
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (!hasProfile(slot)) {
      continue;   // it stays blank
    }
    const ProfileValues values = slot == settings.slot() ? settings.current() : settings.stored[slot];
    packProfile(zone + (PROFILE_VALUES_ADDRESS - SETTINGS_ADDRESS) + slot * PROFILE_RECORD_SIZE, values);
    memcpy(learned + (learnedAddress(slot, LEARNED_LOSS) - LEARNED_ADDRESS), &values.loss, sizeof(float));
  }

  const FlashRange ranges[] = {
    {LEARNED_ADDRESS, learned, sizeof(learned)},
    {SETTINGS_ADDRESS, zone, sizeof(zone)},
  };
  return flashWrite(ranges, 2).written;
}

// The boiler and the water of the tank are in the same block: ONE operation. On is left blank.
bool SettingsStore::saveRemote(const Settings &settings) const {
  uint8_t record[SETTINGS_REMOTE_SIZE] = {
    (uint8_t)settings.tempOffset, (uint8_t)settings.standbyMinutes, (uint8_t)settings.steamTimeoutMinutes,
    (uint8_t)settings.scaleStopGain, (uint8_t)settings.flowStopGain, (uint8_t)settings.screenOffMinutes, 0xFF, 0
  };
  record[SETTINGS_REMOTE_SIZE - 1] = checksum(record, SETTINGS_REMOTE_SIZE);
  const uint8_t boiler = settings.boiler ? 0xFF : BOILER_OFF;
  const uint8_t water[WATER_SETTINGS_SIZE] = {
    (uint8_t)settings.tankFullMm, (uint8_t)settings.waterLook, (uint8_t)settings.tankEmptyMm, (uint8_t)(settings.tankEmptyMm >> 8)
  };
  const FlashRange ranges[] = {
    {SETTINGS_REMOTE_ADDRESS, record, SETTINGS_REMOTE_SIZE},
    {BOILER_ADDRESS, &boiler, 1},
    {WATER_SETTINGS_ADDRESS, water, WATER_SETTINGS_SIZE},
  };
  return flashWrite(ranges, 3).written;
}

float SettingsStore::loadPressureZero() const {
  const float ratio = readFloat(PRESSURE_ZERO_ADDRESS);
  return ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO ? ratio : PRESSURE_ZERO_RATIO;   // false for NaN (blank) too
}

bool SettingsStore::savePressureZero(float ratio) const {
  return flashWrite(PRESSURE_ZERO_ADDRESS, &ratio, sizeof(ratio)).written;
}

float SettingsStore::loadOpvPressure() const {
  const float bar = readFloat(OPV_PRESSURE_ADDRESS);
  return bar >= PRESSURE_OPV_STORED_MIN_BAR && bar <= PRESSURE_CAL_STOP_BAR ? bar : 0.0f;   // false for NaN (blank) too
}

bool SettingsStore::saveOpvPressure(float bar) const {
  return flashWrite(OPV_PRESSURE_ADDRESS, &bar, sizeof(bar)).written;
}

bool SettingsStore::holdsOpvPressure(float bar) const {
  const float held = readFloat(OPV_PRESSURE_ADDRESS);
  return memcmp(&held, &bar, sizeof(bar)) == 0;
}

// ------------------------------------------------------------
// What the machine learned

static uint8_t slotOf(uint8_t profile) {
  return profileAt(profile).slot;
}

float SettingsStore::loadProfileStopDelay(uint8_t profile) const {
  const float seconds = readFloat(learnedAddress(slotOf(profile), LEARNED_STOP_DELAY));
  return seconds >= 0.0f && seconds <= STOP_DELAY_MAX_S ? seconds : STOP_DELAY_DEFAULT_S;   // false for NaN (blank) too
}

float SettingsStore::loadStopDelay() const {
  return loadProfileStopDelay(profileIndexOfSlot(0));
}

float SettingsStore::loadBarLoss(uint8_t profile) const {
  const uint8_t tenths = flashRead(learnedAddress(slotOf(profile), LEARNED_BAR_LOSS));
  return tenths <= (uint8_t)(BAR_LOSS_MAX_ML * 10.0f) ? tenths / 10.0f : DEFAULT_BAR_LOSS_ML;
}

void SettingsStore::loadFirstDrop(uint8_t profile, float &delaySeconds, float &typicalMl) const {
  const uint8_t tenths = flashRead(learnedAddress(slotOf(profile), LEARNED_DROP_DELAY));
  const uint8_t halves = flashRead(learnedAddress(slotOf(profile), LEARNED_DROP_VOLUME));
  // Not learned: blank (255), and 0 too, which is no delay and no volume of a real drop (a byte once zeroed must not move the cup)
  delaySeconds = tenths > 0 && tenths <= (uint8_t)(FIRST_DROP_DELAY_MAX_S * 10.0f) ? tenths / 10.0f : -1.0f;
  typicalMl = halves > 0 && halves <= (uint8_t)(FIRST_DROP_VOLUME_MAX_ML * 2.0f) ? halves / 2.0f : -1.0f;
}

float SettingsStore::loadScaleStopDelay() const {
  const float seconds = readFloat(SCALE_STOP_DELAY_ADDRESS);
  return seconds >= 0.0f && seconds <= SCALE_STOP_DELAY_MAX_S ? seconds : SCALE_STOP_DELAY_DEFAULT_S;   // false for NaN (blank) too
}

// The values marked, in one call of flashWrite(): they are in the same block
bool SettingsStore::saveLearned(uint8_t profile, const LearnedUpdate &update) const {
  const uint8_t slot = slotOf(profile);
  const uint8_t barLoss = (uint8_t)(constrain(update.barLossMl, 0.0f, BAR_LOSS_MAX_ML) * 10.0f + 0.5f);
  const uint8_t drop[2] = {
    update.dropDelaySeconds < 0.0f ? (uint8_t)0xFF : (uint8_t)(constrain(update.dropDelaySeconds, 0.0f, FIRST_DROP_DELAY_MAX_S) * 10.0f + 0.5f),
    update.dropTypicalMl < 0.0f ? (uint8_t)0xFF : (uint8_t)(constrain(update.dropTypicalMl, 0.0f, FIRST_DROP_VOLUME_MAX_ML) * 2.0f + 0.5f)};
  static_assert(LEARNED_DROP_VOLUME == LEARNED_DROP_DELAY + 1, "the two bytes of the first drop are written together");

  FlashRange ranges[4];
  uint8_t count = 0;
  if (update.stopDelay) {
    ranges[count++] = {learnedAddress(slot, LEARNED_STOP_DELAY), &update.stopDelaySeconds, sizeof(float)};
  }
  if (update.barLoss) {
    ranges[count++] = {learnedAddress(slot, LEARNED_BAR_LOSS), &barLoss, 1};
  }
  if (update.firstDrop) {
    ranges[count++] = {learnedAddress(slot, LEARNED_DROP_DELAY), drop, sizeof(drop)};
  }
  if (update.scaleStopDelay) {
    ranges[count++] = {SCALE_STOP_DELAY_ADDRESS, &update.scaleStopDelaySeconds, sizeof(float)};
  }
  return flashWrite(ranges, count).written;
}

bool SettingsStore::saveProfileStopDelay(uint8_t profile, float seconds) const {
  LearnedUpdate update = {};
  update.stopDelay = true;
  update.stopDelaySeconds = seconds;
  return saveLearned(profile, update);
}

bool SettingsStore::saveStopDelay(float seconds) const {
  return saveProfileStopDelay(profileIndexOfSlot(0), seconds);
}

bool SettingsStore::saveBarLoss(uint8_t profile, float ml) const {
  LearnedUpdate update = {};
  update.barLoss = true;
  update.barLossMl = ml;
  return saveLearned(profile, update);
}

bool SettingsStore::saveFirstDrop(uint8_t profile, float delaySeconds, float typicalMl) const {
  LearnedUpdate update = {};
  update.firstDrop = true;
  update.dropDelaySeconds = delaySeconds;
  update.dropTypicalMl = typicalMl;
  return saveLearned(profile, update);
}

bool SettingsStore::saveScaleStopDelay(float seconds) const {
  LearnedUpdate update = {};
  update.scaleStopDelay = true;
  update.scaleStopDelaySeconds = seconds;
  return saveLearned(0, update);
}
