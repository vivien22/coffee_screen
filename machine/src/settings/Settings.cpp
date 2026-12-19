// Settings.cpp: EEPROM layout, validation of the stored values, writing of the bytes that changed.

#include "Settings.h"
#include "../Config.h"
#include "../coffee/ShotProfile.h"
#include "Flash.h"
#include <EEPROM.h>
#include <string.h>

// EEPROM layout: [magic: 1 byte][temperature: int16][volume: int16][pre-infusion: 1 byte][wait: 1 byte][flush: 1 byte][warm: 1 byte][profile: 1 byte][loss: float]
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
static const int ADDR_LOSS             = ADDR_PROFILE + 1;         // a blank EEPROM (NaN) or an out of range value = the default
static const int ADDR_STOP_DELAY       = ADDR_LOSS + (int)sizeof(float);   // same: blank = the default (no new magic needed)
static const int ADDR_STEAMING_TEMP    = ADDR_STOP_DELAY + (int)sizeof(float);   // int16: blank (-1) or out of range = the default (no new magic needed)
static const int ADDR_FLOW_LIMIT       = ADDR_STEAMING_TEMP + (int)sizeof(int16_t);   // int16 at 20: blank (-1) = off; before the journal (24)
static const int SETTINGS_SIZE         = ADDR_FLOW_LIMIT + (int)sizeof(int16_t);      // 22 bytes, all in the first 1 KB block of the data flash
static_assert(SETTINGS_SIZE == 22, "the settings area is 0..21: the journal starts at 24 (settings/Journal.h)");

// The settings of the phone: [signature][offset][standby][steaming timeout][pre-infusion pump][pre-infusion timeout][scale gain][flow gain][screen off][checksum]
// (the areas of before had no screen off, no flow gain, or no gain at all)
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

// The level of the pump in the pre-infusion: 0 (the profile's) or PREINFUSION_PUMP_MIN..100. A level stored under the minimum (42 or 43,
// the minimum of before 2026-12-08) is raised to it, not dropped to the level of the profile (often 100 %).
static int16_t pumpLevel(int value) {
  return value >= 42 && value < PREINFUSION_PUMP_MIN ? PREINFUSION_PUMP_MIN : within(value, PREINFUSION_PUMP_MIN, PUMP_LEVEL_FULL, 0);
}

// The duration of the "Time" profile: the stored one, or the default
static int16_t loadTimeSeconds() {
  int16_t seconds;
  EEPROM.get(TIME_SECONDS_ADDRESS, seconds);
  return within(seconds, TIME_MIN_SECONDS, TIME_MAX_SECONDS, profileTimeSeconds());
}

ProfileValues profileDefaults(uint8_t slot) {
  const ProfileJsonValues json = profileJsonValues(profileOfSlot(slot));
  return {DEFAULT_TEMPERATURE, (int16_t)json.volume, (int16_t)json.preinfusion, (int16_t)json.wait, DEFAULT_FLOW_LIMIT_TENTHS, 0,
          (int16_t)json.timeout, DEFAULT_LOSS_ML};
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
    record[i] = EEPROM.read(PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE + i);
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
    image[i] = EEPROM.read(SETTINGS_REMOTE_ADDRESS + i);
  }
  // The size of the area as it was written, the longest first (an older firmware wrote a shorter one); 0: never written
  int size = 0;
  for (int candidate = SETTINGS_REMOTE_SIZE; candidate >= SETTINGS_REMOTE_OLD_SIZE && size == 0; candidate--) {
    if (image[0] == REMOTE_MAGIC && image[candidate - 1] == remoteChecksum(image, candidate)) {
      size = candidate;
    }
  }
  const bool five = size > 0;

  settings.tempOffset = within(five ? image[1] : -1, 0, TEMPERATURE_OFFSET_MAX, TEMPERATURE_OFFSET);
  settings.standbyMinutes = within(five ? image[2] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_MINUTES);
  settings.steamTimeoutMinutes = within(five ? image[3] : -1, 0, STEAM_TIMEOUT_MINUTES_MAX, STEAM_TIMEOUT_MINUTES);
  settings.preinfusionPump = pumpLevel(five ? image[4] : -1);
  settings.preinfusionTimeout = within(five ? image[5] : -1, PREINFUSION_TIMEOUT_MIN_SECONDS,
                                       PREINFUSION_TIMEOUT_MAX_SECONDS, profilePreinfusionTimeoutSeconds());
  settings.scaleStopGain = within(size >= 8 ? image[6] : -1, 0, STOP_GAIN_MAX_TENTHS, SCALE_STOP_GAIN_TENTHS);
  settings.flowStopGain = within(size >= 9 ? image[7] : -1, 0, STOP_GAIN_MAX_TENTHS, STOP_DELAY_GAIN_TENTHS);
  settings.screenOffMinutes = within(size >= 10 ? image[8] : -1, 0, STANDBY_MINUTES_MAX, STANDBY_SCREEN_OFF_MINUTES);
  settings.boiler = EEPROM.read(BOILER_ADDRESS) == BOILER_OFF ? 0 : 1;
}

// Reads the settings. A blank or unknown EEPROM gives the defaults (and writes them); a stored value out of its
// limits is brought back to the nearest limit.
Settings SettingsStore::load() const {
  Settings settings = {};

  loadRemote(settings);

  settings.timeSeconds = loadTimeSeconds();

  const bool written = EEPROM.read(ADDR_MAGIC) == SETTINGS_MAGIC;
  if (written) {
    // Saved values, clamped to their valid range
    EEPROM.get(ADDR_TEMPERATURE, settings.temperature);
    EEPROM.get(ADDR_VOLUME, settings.volume);
    settings.temperature = constrain(settings.temperature, VALUE_MIN, TEMPERATURE_MAX);
    settings.volume = constrain(settings.volume, VALUE_MIN, VOLUME_MAX);
    const int preinfusion = EEPROM.read(ADDR_PREINFUSION);
    settings.preinfusion = (preinfusion == PREINFUSION_AUTO) ? PREINFUSION_AUTO : constrain(preinfusion, VALUE_MIN, PREINFUSION_MAX_ML);
    settings.preinfusionWait = constrain(EEPROM.read(ADDR_PREINFUSION_WAIT), VALUE_MIN, PREINFUSION_WAIT_MAX_SECONDS);
    settings.flush = EEPROM.read(ADDR_FLUSH);
    if (settings.flush < FLUSH_MIN_SECONDS || settings.flush > FLUSH_MAX_SECONDS) {
      settings.flush = DEFAULT_FLUSH_SECONDS;
    }
    settings.warm = EEPROM.read(ADDR_WARM);
    if (settings.warm < WARM_MIN_ML || settings.warm > WARM_MAX_ML) {
      settings.warm = DEFAULT_WARM_ML;
    }
    // The flash holds the slot of the profile, the settings its place in the menu (a slot not in this firmware: the AUTO profile)
    settings.profile = profileIndexOfSlot(EEPROM.read(ADDR_PROFILE));
    EEPROM.get(ADDR_STEAMING_TEMP, settings.steamingTemperature);
    if (settings.steamingTemperature < VALUE_MIN || settings.steamingTemperature > TEMPERATURE_MAX) {
      settings.steamingTemperature = DEFAULT_STEAMING_TEMPERATURE;
    }
    EEPROM.get(ADDR_FLOW_LIMIT, settings.flowLimit);
    if (settings.flowLimit != 0 && (settings.flowLimit < FLOW_LIMIT_MIN_TENTHS || settings.flowLimit > FLOW_LIMIT_MAX_TENTHS)) {
      settings.flowLimit = DEFAULT_FLOW_LIMIT_TENTHS;   // blank (-1) or out of range: the default (0 = no limit)
    }
    EEPROM.get(ADDR_LOSS, settings.loss);
    if (!(settings.loss >= 0.0f && settings.loss <= LOSS_MAX_ML)) {   // false for NaN too
      settings.loss = DEFAULT_LOSS_ML;
    }
  } else {
    // Blank or unknown EEPROM: defaults, written at once
    settings.temperature = DEFAULT_TEMPERATURE;
    settings.steamingTemperature = DEFAULT_STEAMING_TEMPERATURE;
    settings.volume = profileVolumeMl();
    settings.preinfusion = profilePreinfusionMl();
    settings.preinfusionWait = profileWaitSeconds();
    settings.flush = DEFAULT_FLUSH_SECONDS;
    settings.warm = DEFAULT_WARM_ML;
    settings.loss = DEFAULT_LOSS_ML;
    settings.flowLimit = DEFAULT_FLOW_LIMIT_TENTHS;
    settings.profile = profileIndexOfSlot(0);   // the AUTO profile
  }

  // The values of each profile. A profile without a record gets its defaults; on a machine that had ONE set of values for all (before
  // 2026-12-08), its temperature and loss go to every profile, the rest to "Ascaso" and "Const Flow", which shared them.
  const ProfileValues shared = settings.current();
  bool missing = !written;
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (written && loadProfile(slot, settings.stored[slot])) {
      continue;
    }
    missing = true;
    ProfileValues values = profileDefaults(slot);
    if (written) {
      values.temperature = shared.temperature;
      values.loss = shared.loss;
      if (slot == 0 || slot == 4) {   // "Ascaso" and "Const Flow"
        values = shared;
      }
    }
    settings.stored[slot] = values;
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
    image[i] = EEPROM.read(i);   // the stop delay has its own writes; the places of the values now kept per profile are left as they are
  }
  if (image[ADDR_MAGIC] != SETTINGS_MAGIC) {   // a blank EEPROM: the former places take the values too
    memcpy(image + ADDR_TEMPERATURE, &settings.temperature, sizeof(int16_t));
    memcpy(image + ADDR_VOLUME, &settings.volume, sizeof(int16_t));
    image[ADDR_PREINFUSION] = (uint8_t)settings.preinfusion;
    image[ADDR_PREINFUSION_WAIT] = (uint8_t)settings.preinfusionWait;
    memcpy(image + ADDR_LOSS, &settings.loss, sizeof(float));
    memcpy(image + ADDR_FLOW_LIMIT, &settings.flowLimit, sizeof(int16_t));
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
  const bool boilerChanged = (EEPROM.read(BOILER_ADDRESS) == BOILER_OFF) != (boiler == BOILER_OFF);
  const FlashRange ranges[] = {
    {SETTINGS_REMOTE_ADDRESS, image, SETTINGS_REMOTE_SIZE},
    {BOILER_ADDRESS, &boiler, 1},
  };
  flashWrite(ranges, boilerChanged ? 2 : 1);
}

float SettingsStore::loadStopDelay() const {
  float seconds;
  EEPROM.get(ADDR_STOP_DELAY, seconds);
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
  EEPROM.get(profileStopDelayAddress(slot), seconds);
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
  const uint8_t tenths = EEPROM.read(BAR_LOSS_ADDRESS + profileAt(profile).slot);
  return tenths <= (uint8_t)(BAR_LOSS_MAX_ML * 10.0f) ? tenths / 10.0f : DEFAULT_BAR_LOSS_ML;
}

void SettingsStore::saveBarLoss(uint8_t profile, float ml) const {
  const uint8_t tenths = (uint8_t)(constrain(ml, 0.0f, BAR_LOSS_MAX_ML) * 10.0f + 0.5f);
  flashWrite(BAR_LOSS_ADDRESS + profileAt(profile).slot, &tenths, sizeof(tenths));
}

void SettingsStore::loadFirstDrop(uint8_t profile, float &delaySeconds, float &typicalMl) const {
  const int address = FIRST_DROP_ADDRESSES[profileAt(profile).slot & 7];
  const uint8_t tenths = EEPROM.read(address);
  const uint8_t halves = EEPROM.read(address + 1);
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
  EEPROM.get(PRESSURE_ZERO_ADDRESS, ratio);
  if (!(ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO)) {   // false for NaN (blank) too
    ratio = PRESSURE_ZERO_RATIO;
  }
  return ratio;
}

void SettingsStore::savePressureZero(float ratio) const {
  flashWrite(PRESSURE_ZERO_ADDRESS, &ratio, sizeof(ratio));
}

float SettingsStore::loadScaleStopDelay() const {
  float seconds;
  EEPROM.get(SCALE_STOP_DELAY_ADDRESS, seconds);
  if (!(seconds >= 0.0f && seconds <= SCALE_STOP_DELAY_MAX_S)) {   // false for NaN too
    seconds = SCALE_STOP_DELAY_DEFAULT_S;
  }
  return seconds;
}

void SettingsStore::saveScaleStopDelay(float seconds) const {
  flashWrite(SCALE_STOP_DELAY_ADDRESS, &seconds, sizeof(seconds));
}
