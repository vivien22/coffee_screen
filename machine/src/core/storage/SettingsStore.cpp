// SettingsStore.cpp: layout of the settings in the data flash, validation of the stored values, writing of the bytes that changed.

#include "SettingsStore.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"
#include "Flash.h"
#include <string.h>

// EEPROM layout: [magic: 1 byte][not used: 6 bytes][flush: 1 byte][warm: 1 byte][profile: 1 byte][not used: 4 bytes][stop delay: float]
// [steaming temperature: int16][not used: 2 bytes]
// The bytes not used held the temperature, the volume, the pre-infusion, the wait, the loss and the flow limit when the machine had one
// set of values for all the profiles: each profile has its record now (PROFILE_VALUES_ADDRESS), those bytes are neither read nor
// written, and the other values keep their addresses.
// The magic byte only tells a written EEPROM from a blank one. There is no migration of older layouts:
// change the magic value when the layout changes, the settings then take their defaults once.
static const uint8_t SETTINGS_MAGIC    = 0xA8;   // 0xA8: the pre-infusion is a volume (ml), it was a time (s)
static const int ADDR_MAGIC            = 0;
static const int ADDR_TEMPERATURE      = ADDR_MAGIC + 1;
static const int ADDR_VOLUME           = ADDR_TEMPERATURE + (int)sizeof(int16_t);
static const int ADDR_PREINFUSION      = ADDR_VOLUME + (int)sizeof(int16_t);
static const int ADDR_PREINFUSION_WAIT = ADDR_PREINFUSION + 1;
static const int ADDR_FLUSH            = ADDR_PREINFUSION_WAIT + 1;
static const int ADDR_WARM             = ADDR_FLUSH + 1;   // 0 (written by the older firmware) or out of range = the default
static const int ADDR_PROFILE          = ADDR_WARM + 1;    // 1 byte: unused and written as 0 before 2026-12-06 (= the AUTO profile)
static const int ADDR_LOSS             = ADDR_PROFILE + 1;         // (not used)
static const int ADDR_STOP_DELAY       = ADDR_LOSS + (int)sizeof(float);   // same: blank = the default (no new magic needed)
static const int ADDR_STEAMING_TEMP    = ADDR_STOP_DELAY + (int)sizeof(float);   // int16: blank (-1) or out of range = the default (no new magic needed)
static const int ADDR_FLOW_LIMIT       = ADDR_STEAMING_TEMP + (int)sizeof(int16_t);   // (not used) at 20; before the journal (24)
static const int SETTINGS_SIZE         = ADDR_FLOW_LIMIT + (int)sizeof(int16_t);      // 22 bytes, all in the first 1 KB block of the data flash
static_assert(SETTINGS_SIZE == 22, "the settings area is 0..21: the journal starts at 24 (storage/Journal.h)");

// The settings of the phone: [signature][offset][standby][steaming timeout][not read][not read][scale gain][flow gain][screen off][checksum]
// (the two bytes not read are the level of the pump and the timeout of the pre-infusion, which each profile has in its record now;
// saveRemote() still writes them: the area keeps its layout)
static const uint8_t REMOTE_MAGIC = 0x5E;

// The checksum of an area of `size` bytes (its last byte): of the bytes before it
static uint8_t remoteChecksum(const uint8_t *image, int size) {
  uint8_t sum = 0;
  for (int i = 0; i < size - 1; i++) {
    sum = (uint8_t)(sum + image[i]);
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

// The duration of the "Time" profile: the stored one, or the default
static int16_t loadTimeSeconds() {
  int16_t seconds;
  flashGet(TIME_SECONDS_ADDRESS, seconds);
  return within(seconds, TIME_MIN_SECONDS, TIME_MAX_SECONDS, profileTimeSeconds());
}

// The record of a profile: [temperature][volume][pre-infusion][wait][limit][pump][timeout][loss: float][checksum], one byte each
// but the loss
static void packProfile(uint8_t *record, const ProfileValues &values) {
  record[0] = (uint8_t)values.temperature;
  record[1] = (uint8_t)values.volume;
  record[2] = (uint8_t)values.preinfusion;
  record[3] = (uint8_t)values.preinfusionWait;
  record[4] = (uint8_t)values.flowLimit;
  record[5] = (uint8_t)values.preinfusionPump;
  record[6] = (uint8_t)values.preinfusionTimeout;
  memcpy(record + 7, &values.loss, sizeof(float));
  record[PROFILE_RECORD_SIZE - 1] = remoteChecksum(record, PROFILE_RECORD_SIZE);
}

// False: no record there (blank, damaged). A value out of its limits is the default.
static bool loadProfile(uint8_t slot, ProfileValues &values) {
  uint8_t record[PROFILE_RECORD_SIZE];
  for (int i = 0; i < PROFILE_RECORD_SIZE; i++) {
    record[i] = flashRead(PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE + i);
  }
  if (record[PROFILE_RECORD_SIZE - 1] != remoteChecksum(record, PROFILE_RECORD_SIZE)) {
    return false;
  }
  const ProfileValues standard = profileDefaults(slot);
  values.temperature = within(record[0], VALUE_MIN, TEMPERATURE_MAX, standard.temperature);
  values.volume = within(record[1], VALUE_MIN, VOLUME_MAX, standard.volume);
  values.preinfusion = within(record[2], VALUE_MIN, PREINFUSION_AUTO, standard.preinfusion);
  values.preinfusionWait = within(record[3], VALUE_MIN, PREINFUSION_WAIT_MAX_SECONDS, standard.preinfusionWait);
  values.flowLimit = (record[4] == 0 || (record[4] >= FLOW_LIMIT_MIN_TENTHS && record[4] <= FLOW_LIMIT_MAX_TENTHS)) ? record[4] : standard.flowLimit;
  values.preinfusionPump = pumpLevel(record[5]);
  values.preinfusionTimeout = within(record[6], PREINFUSION_TIMEOUT_MIN_SECONDS, PREINFUSION_TIMEOUT_MAX_SECONDS, standard.preinfusionTimeout);
  memcpy(&values.loss, record + 7, sizeof(float));
  if (!(values.loss >= 0.0f && values.loss <= LOSS_MAX_ML)) {   // false for NaN too
    values.loss = standard.loss;
  }
  return true;
}

static void loadRemote(Settings &settings) {
  uint8_t image[SETTINGS_REMOTE_SIZE];
  for (int i = 0; i < SETTINGS_REMOTE_SIZE; i++) {
    image[i] = flashRead(SETTINGS_REMOTE_ADDRESS + i);
  }
  // Without its signature and its checksum the area was never written (or is damaged): the defaults
  const bool valid = image[0] == REMOTE_MAGIC && image[SETTINGS_REMOTE_SIZE - 1] == remoteChecksum(image, SETTINGS_REMOTE_SIZE);

  settings.tempOffset = within(valid ? image[1] : -1, 0, TEMPERATURE_OFFSET_MAX, TEMPERATURE_OFFSET);
  settings.standbyMinutes = within(valid ? image[2] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_MINUTES);
  settings.steamTimeoutMinutes = within(valid ? image[3] : -1, 0, STEAM_TIMEOUT_MINUTES_MAX, STEAM_TIMEOUT_MINUTES);
  settings.scaleStopGain = within(valid ? image[6] : -1, 0, STOP_GAIN_MAX_TENTHS, SCALE_STOP_GAIN_TENTHS);
  settings.flowStopGain = within(valid ? image[7] : -1, 0, STOP_GAIN_MAX_TENTHS, STOP_DELAY_GAIN_TENTHS);
  settings.screenOffMinutes = within(valid ? image[8] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_SCREEN_OFF_MINUTES);
  settings.boiler = flashRead(BOILER_ADDRESS) == BOILER_OFF ? 0 : 1;
}

// Reads the settings. A blank or unknown EEPROM gives the defaults (and writes them); a stored value out of its
// limits takes its default.
Settings SettingsStore::load() const {
  Settings settings = {};

  loadRemote(settings);

  settings.timeSeconds = loadTimeSeconds();

  const bool written = flashRead(ADDR_MAGIC) == SETTINGS_MAGIC;
  if (written) {
    // Saved values; one out of its range takes its default
    settings.flush = flashRead(ADDR_FLUSH);
    if (settings.flush < FLUSH_MIN_SECONDS || settings.flush > FLUSH_MAX_SECONDS) {
      settings.flush = DEFAULT_FLUSH_SECONDS;
    }
    settings.warm = flashRead(ADDR_WARM);
    if (settings.warm < WARM_MIN_ML || settings.warm > WARM_MAX_ML) {
      settings.warm = DEFAULT_WARM_ML;
    }
    // The flash holds the slot of the profile, the settings its place in the menu (a slot not in this firmware: the AUTO profile)
    settings.profile = profileIndexOfSlot(flashRead(ADDR_PROFILE));
    flashGet(ADDR_STEAMING_TEMP, settings.steamingTemperature);
    if (settings.steamingTemperature < VALUE_MIN || settings.steamingTemperature > TEMPERATURE_MAX) {
      settings.steamingTemperature = DEFAULT_STEAMING_TEMPERATURE;
    }
  } else {
    // Blank or unknown EEPROM: defaults, written at once
    settings.steamingTemperature = DEFAULT_STEAMING_TEMPERATURE;
    settings.flush = DEFAULT_FLUSH_SECONDS;
    settings.warm = DEFAULT_WARM_ML;
    settings.profile = profileIndexOfSlot(0);   // the AUTO profile
  }

  // The values of each profile: its record, or its defaults without one (blank EEPROM, damaged record)
  bool missing = !written;
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (written && loadProfile(slot, settings.stored[slot])) {
      continue;
    }
    missing = true;
    settings.stored[slot] = profileDefaults(slot);
  }
  settings.apply(settings.stored[settings.slot()]);

  if (missing) {
    save(settings);   // with the magic byte
  }
  return settings;
}

// The 22 bytes of the settings are built in RAM and written together: ONE block operation of the data flash (an erase and a program
// of 1 KB, see Flash.h) when something changed, none when nothing did. EEPROM.update() byte by byte would be one operation per byte.
void SettingsStore::save(const Settings &settings) const {
  uint8_t image[SETTINGS_SIZE];
  for (int i = 0; i < SETTINGS_SIZE; i++) {
    image[i] = flashRead(i);   // the stop delay has its own writes; the bytes not used are left as they are
  }

  image[ADDR_MAGIC] = SETTINGS_MAGIC;
  image[ADDR_FLUSH] = (uint8_t)settings.flush;
  image[ADDR_WARM] = (uint8_t)settings.warm;
  image[ADDR_PROFILE] = settings.slot();
  memcpy(image + ADDR_STEAMING_TEMP, &settings.steamingTemperature, sizeof(int16_t));

  // The profiles: the one chosen from the fields, the others as kept
  uint8_t records[PROFILE_SLOTS * PROFILE_RECORD_SIZE];
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    packProfile(records + slot * PROFILE_RECORD_SIZE, slot == settings.slot() ? settings.current() : settings.stored[slot]);
  }

  // The duration of "Time" apart, and only when it changed (a blank place already gives the default). ONE call: its block and the one
  // of the profiles are the same, erased once.
  const FlashRange ranges[] = {
    {0, image, SETTINGS_SIZE},
    {PROFILE_VALUES_ADDRESS, records, sizeof(records)},
    {TIME_SECONDS_ADDRESS, &settings.timeSeconds, sizeof(int16_t)},
  };
  flashWrite(ranges, settings.timeSeconds != loadTimeSeconds() ? 3 : 2);
}

void SettingsStore::saveRemote(const Settings &settings) const {
  uint8_t image[SETTINGS_REMOTE_SIZE] = {
    REMOTE_MAGIC, (uint8_t)settings.tempOffset, (uint8_t)settings.standbyMinutes, (uint8_t)settings.steamTimeoutMinutes,
    (uint8_t)settings.preinfusionPump, (uint8_t)settings.preinfusionTimeout, (uint8_t)settings.scaleStopGain,
    (uint8_t)settings.flowStopGain, (uint8_t)settings.screenOffMinutes, 0
  };
  image[SETTINGS_REMOTE_SIZE - 1] = remoteChecksum(image, SETTINGS_REMOTE_SIZE);
  // The boiler apart (the area is full), in the same block: ONE operation. Written only to switch it off or back on: on stays blank.
  const uint8_t boiler = settings.boiler ? 0xFF : BOILER_OFF;
  const bool boilerChanged = (flashRead(BOILER_ADDRESS) == BOILER_OFF) != (boiler == BOILER_OFF);
  const FlashRange ranges[] = {
    {SETTINGS_REMOTE_ADDRESS, image, SETTINGS_REMOTE_SIZE},
    {BOILER_ADDRESS, &boiler, 1},
  };
  flashWrite(ranges, boilerChanged ? 2 : 1);
}

float SettingsStore::loadStopDelay() const {
  float seconds;
  flashGet(ADDR_STOP_DELAY, seconds);
  if (!(seconds >= 0.0f && seconds <= STOP_DELAY_MAX_S)) {   // false for NaN too
    seconds = STOP_DELAY_DEFAULT_S;
  }
  return seconds;
}

void SettingsStore::saveStopDelay(float seconds) const {
  flashWrite(ADDR_STOP_DELAY, &seconds, sizeof(seconds));   // one block operation if the value changed, none otherwise
}

// The AUTO profile (slot 0) has its stop delay among the settings, the others have one per slot
static int profileStopDelayAddress(uint8_t slot) {
  return PROFILE_STOP_DELAY_ADDRESS + (slot - 1) * (int)sizeof(float);
}

float SettingsStore::loadProfileStopDelay(uint8_t profile) const {
  const uint8_t slot = profileAt(profile).slot;
  if (slot == 0) {
    return loadStopDelay();
  }
  float seconds;
  flashGet(profileStopDelayAddress(slot), seconds);
  if (!(seconds >= 0.0f && seconds <= STOP_DELAY_MAX_S)) {   // false for NaN too
    seconds = STOP_DELAY_DEFAULT_S;
  }
  return seconds;
}

void SettingsStore::saveProfileStopDelay(uint8_t profile, float seconds) const {
  const uint8_t slot = profileAt(profile).slot;
  if (slot == 0) {
    saveStopDelay(seconds);
  } else {
    flashWrite(profileStopDelayAddress(slot), &seconds, sizeof(seconds));
  }
}

float SettingsStore::loadBarLoss(uint8_t profile) const {
  const uint8_t tenths = flashRead(BAR_LOSS_ADDRESS + profileAt(profile).slot);
  return tenths <= (uint8_t)(BAR_LOSS_MAX_ML * 10.0f) ? tenths / 10.0f : DEFAULT_BAR_LOSS_ML;
}

void SettingsStore::saveBarLoss(uint8_t profile, float ml) const {
  const uint8_t tenths = (uint8_t)(constrain(ml, 0.0f, BAR_LOSS_MAX_ML) * 10.0f + 0.5f);
  flashWrite(BAR_LOSS_ADDRESS + profileAt(profile).slot, &tenths, sizeof(tenths));
}

void SettingsStore::loadFirstDrop(uint8_t profile, float &delaySeconds, float &typicalMl) const {
  const int address = FIRST_DROP_ADDRESSES[profileAt(profile).slot & 7];
  const uint8_t tenths = flashRead(address);
  const uint8_t halves = flashRead(address + 1);
  // Not learned: blank (255), and 0 too, which is no delay and no volume of a real drop (a byte once zeroed must not move the cup)
  delaySeconds = tenths > 0 && tenths <= (uint8_t)(FIRST_DROP_DELAY_MAX_S * 10.0f) ? tenths / 10.0f : -1.0f;
  typicalMl = halves > 0 && halves <= (uint8_t)(FIRST_DROP_VOLUME_MAX_ML * 2.0f) ? halves / 2.0f : -1.0f;
}

void SettingsStore::saveFirstDrop(uint8_t profile, float delaySeconds, float typicalMl) const {
  const uint8_t bytes[2] = {
      delaySeconds < 0.0f ? (uint8_t)0xFF : (uint8_t)(constrain(delaySeconds, 0.0f, FIRST_DROP_DELAY_MAX_S) * 10.0f + 0.5f),
      typicalMl < 0.0f ? (uint8_t)0xFF : (uint8_t)(constrain(typicalMl, 0.0f, FIRST_DROP_VOLUME_MAX_ML) * 2.0f + 0.5f)};
  flashWrite(FIRST_DROP_ADDRESSES[profileAt(profile).slot & 7], bytes, sizeof(bytes));
}

float SettingsStore::loadPressureZero() const {
  float ratio;
  flashGet(PRESSURE_ZERO_ADDRESS, ratio);
  if (!(ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO)) {   // false for NaN (blank) too
    ratio = PRESSURE_ZERO_RATIO;
  }
  return ratio;
}

void SettingsStore::savePressureZero(float ratio) const {
  flashWrite(PRESSURE_ZERO_ADDRESS, &ratio, sizeof(ratio));
}

float SettingsStore::loadOpvPressure() const {
  float bar;
  flashGet(OPV_PRESSURE_ADDRESS, bar);
  return bar >= PRESSURE_OPV_STORED_MIN_BAR && bar <= PRESSURE_CAL_STOP_BAR ? bar : 0.0f;   // false for NaN (blank) too
}

bool SettingsStore::saveOpvPressure(float bar) const {
  float before, after;
  flashGet(OPV_PRESSURE_ADDRESS, before);
  // No block operation is the right answer only when the value was already there
  const bool written = flashWrite(OPV_PRESSURE_ADDRESS, &bar, sizeof(bar)) > 0 || memcmp(&before, &bar, sizeof(bar)) == 0;
  flashGet(OPV_PRESSURE_ADDRESS, after);
  return written && memcmp(&after, &bar, sizeof(bar)) == 0;
}

float SettingsStore::loadScaleStopDelay() const {
  float seconds;
  flashGet(SCALE_STOP_DELAY_ADDRESS, seconds);
  if (!(seconds >= 0.0f && seconds <= SCALE_STOP_DELAY_MAX_S)) {   // false for NaN too
    seconds = SCALE_STOP_DELAY_DEFAULT_S;
  }
  return seconds;
}

void SettingsStore::saveScaleStopDelay(float seconds) const {
  flashWrite(SCALE_STOP_DELAY_ADDRESS, &seconds, sizeof(seconds));
}
