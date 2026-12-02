// Settings.cpp: EEPROM layout, validation of the stored values, writing of the bytes that changed.

#include "Settings.h"
#include "../Config.h"
#include "../coffee/ShotProfile.h"
#include "Flash.h"
#include <EEPROM.h>
#include <string.h>

// EEPROM layout: [magic: 1 byte][temperature: int16][volume: int16][pre-infusion: 1 byte][wait: 1 byte][flush: 1 byte][mode: 1 byte][MANUAL time: 1 byte][loss: float]
// The magic byte only tells a written EEPROM from a blank one. There is no migration of older layouts:
// change the magic value when the layout changes, the settings then take their defaults once.
static const uint8_t SETTINGS_MAGIC    = 0xA8;   // 0xA8: the pre-infusion is a volume (ml), it was a time (s)
static const int ADDR_MAGIC            = 0;
static const int ADDR_TEMPERATURE      = ADDR_MAGIC + 1;
static const int ADDR_VOLUME           = ADDR_TEMPERATURE + (int)sizeof(int16_t);
static const int ADDR_PREINFUSION      = ADDR_VOLUME + (int)sizeof(int16_t);
static const int ADDR_PREINFUSION_WAIT = ADDR_PREINFUSION + 1;
static const int ADDR_FLUSH            = ADDR_PREINFUSION_WAIT + 1;
static const int ADDR_MANUAL           = ADDR_FLUSH + 1;   // 1 = MANUAL, anything else (0, blank 0xFF) = AUTO: no new magic needed
static const int ADDR_MANUAL_SECONDS   = ADDR_MANUAL + 1;  // a value out of range (blank 0xFF) = 0: no new magic needed
static const int ADDR_LOSS             = ADDR_MANUAL_SECONDS + 1;   // a blank EEPROM (NaN) or an out of range value = the default
static const int ADDR_STOP_DELAY       = ADDR_LOSS + (int)sizeof(float);   // same: blank = the default (no new magic needed)
static const int ADDR_STEAMING_TEMP    = ADDR_STOP_DELAY + (int)sizeof(float);   // int16: blank (-1) or out of range = the default (no new magic needed)
static const int ADDR_FLOW_LIMIT       = ADDR_STEAMING_TEMP + (int)sizeof(int16_t);   // int16 at 20: blank (-1) = off; before the journal (24)
static const int SETTINGS_SIZE         = ADDR_FLOW_LIMIT + (int)sizeof(int16_t);      // 22 bytes, all in the first 1 KB block of the data flash
static_assert(SETTINGS_SIZE == 22, "the settings area is 0..21: the journal starts at 24 (settings/Journal.h)");

// Reads the settings. A blank or unknown EEPROM gives the defaults (and writes them); a stored value out of its
// limits is brought back to the nearest limit.
Settings SettingsStore::load() const {
  Settings settings;

  if (EEPROM.read(ADDR_MAGIC) == SETTINGS_MAGIC) {
    // Saved values, clamped to their valid range
    EEPROM.get(ADDR_TEMPERATURE, settings.temperature);
    EEPROM.get(ADDR_VOLUME, settings.volume);
    settings.temperature = constrain(settings.temperature, VALUE_MIN, TEMPERATURE_MAX);
    settings.volume = constrain(settings.volume, VALUE_MIN, VOLUME_MAX);
    settings.preinfusion = constrain(EEPROM.read(ADDR_PREINFUSION), VALUE_MIN, PREINFUSION_MAX_ML);
    settings.preinfusionWait = constrain(EEPROM.read(ADDR_PREINFUSION_WAIT), VALUE_MIN, PREINFUSION_WAIT_MAX_SECONDS);
    settings.flush = constrain(EEPROM.read(ADDR_FLUSH), VALUE_MIN, FLUSH_MAX_SECONDS);
    settings.manual = (EEPROM.read(ADDR_MANUAL) == 1);
    const uint8_t manualSeconds = EEPROM.read(ADDR_MANUAL_SECONDS);
    settings.manualSeconds = (manualSeconds <= MANUAL_MAX_SECONDS) ? manualSeconds : DEFAULT_MANUAL_SECONDS;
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
    settings.manual = false;
    settings.manualSeconds = DEFAULT_MANUAL_SECONDS;
    settings.loss = DEFAULT_LOSS_ML;
    settings.flowLimit = DEFAULT_FLOW_LIMIT_TENTHS;
    save(settings);   // with the magic byte
  }

  return settings;
}

// The 22 bytes of the settings are built in RAM and written together: ONE block operation of the data flash (an erase and a program
// of 1 KB, see Flash.h) when something changed, none when nothing did. EEPROM.update() byte by byte would be one operation per byte.
void SettingsStore::save(const Settings &settings) const {
  uint8_t image[SETTINGS_SIZE];
  for (int i = 0; i < (int)sizeof(float); i++) {
    image[ADDR_STOP_DELAY + i] = EEPROM.read(ADDR_STOP_DELAY + i);   // the stop delay has its own writes: kept as it is
  }

  image[ADDR_MAGIC] = SETTINGS_MAGIC;
  memcpy(image + ADDR_TEMPERATURE, &settings.temperature, sizeof(int16_t));
  memcpy(image + ADDR_VOLUME, &settings.volume, sizeof(int16_t));
  image[ADDR_PREINFUSION] = (uint8_t)settings.preinfusion;
  image[ADDR_PREINFUSION_WAIT] = (uint8_t)settings.preinfusionWait;
  image[ADDR_FLUSH] = (uint8_t)settings.flush;
  image[ADDR_MANUAL] = settings.manual ? 1 : 0;
  image[ADDR_MANUAL_SECONDS] = (uint8_t)settings.manualSeconds;
  memcpy(image + ADDR_LOSS, &settings.loss, sizeof(float));
  memcpy(image + ADDR_STEAMING_TEMP, &settings.steamingTemperature, sizeof(int16_t));
  memcpy(image + ADDR_FLOW_LIMIT, &settings.flowLimit, sizeof(int16_t));

  flashWrite(0, image, SETTINGS_SIZE);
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
