// RemoteSettings.cpp: see RemoteSettings.h

#include "RemoteSettings.h"
#include "../common/config/Config.h"
#include "../common/model/ShotProfile.h"
#include "../hw/platform/ConsoleOut.h"
#include <stdio.h>
#include <string.h>

// One setting. The numbers are in units of 1 / scale (scale 10: one decimal).
struct RemoteItem {
  const char *name;
  int16_t Settings::*field;   // 0: the loss, which is a float
  uint8_t scale;              // 1 or 10
  int16_t minimum, maximum;
  int16_t lowest;             // not 0: the value is 0 (off) or at least this
  uint8_t scope;              // which profiles have it (SCOPE_*); SCOPE_MACHINE: one value for the machine;
                              // SCOPE_TANK: the same, listed only with the water level sensor
};

// A profile only lists the settings it uses (asked by the user 2026-12-08), as the screen does
enum Scope : uint8_t { SCOPE_MACHINE, SCOPE_TANK, SCOPE_PROFILE, SCOPE_VOLUME, SCOPE_PREINFUSION, SCOPE_WAIT, SCOPE_LIMIT, SCOPE_TIME, SCOPE_PRESSURE };

static bool shows(const Settings &settings, uint8_t scope) {
  const ShotProfile &profile = profileAt((uint8_t)settings.profile);
  const ProfileStyle style = profileStyle((uint8_t)settings.profile);
  switch (scope) {
    case SCOPE_VOLUME:      return style == PROFILE_STYLE_VOLUME;
    case SCOPE_PREINFUSION: return profile.menu;
    case SCOPE_WAIT:        return settings.usedPreinfusion() > 0;
    case SCOPE_LIMIT:       return profile.takesFlowLimit();
    case SCOPE_TIME:        return style == PROFILE_STYLE_TIME;
    case SCOPE_PRESSURE:    return profile.takesPressure();
    default:                return true;
  }
}

// The limits are those of the menu of the machine (ParameterEditor.cpp) and of SettingsStore::load()
static const RemoteItem ITEMS[] = {
  {"boiler",       &Settings::boiler,              1,  0,                 1,                            0, SCOPE_MACHINE},
  {"temp",         &Settings::temperature,         1,  BREWING_TEMPERATURE_MIN, BREWING_TEMPERATURE_MAX, 0, SCOPE_PROFILE},
  {"volume",       &Settings::volume,              1,  VALUE_MIN,         VOLUME_MAX,                   0, SCOPE_VOLUME},
  {"time",         &Settings::timeSeconds,         1,  TIME_MIN_SECONDS,  TIME_MAX_SECONDS,             0, SCOPE_TIME},
  {"pressure",     &Settings::pressureBar,         1,  PRESSURE_TARGET_MIN_BAR, PRESSURE_TARGET_MAX_BAR, 0, SCOPE_PRESSURE},
  {"preml",        &Settings::preinfusion,         1,  VALUE_MIN,         PREINFUSION_AUTO,             0, SCOPE_PREINFUSION},
  {"prewait",      &Settings::preinfusionWait,     1,  VALUE_MIN,         PREINFUSION_WAIT_MAX_SECONDS, 0, SCOPE_WAIT},
  {"prepump",      &Settings::preinfusionPump,     1,  0,                 PUMP_LEVEL_FULL,              PREINFUSION_PUMP_MIN, SCOPE_PREINFUSION},
  {"pretimeout",   &Settings::preinfusionTimeout,  1,  PREINFUSION_TIMEOUT_MIN_SECONDS, PREINFUSION_TIMEOUT_MAX_SECONDS, 0, SCOPE_PREINFUSION},
  {"flowlimit",    &Settings::flowLimit,           10, 0,                 FLOW_LIMIT_MAX_TENTHS,        FLOW_LIMIT_MIN_TENTHS, SCOPE_LIMIT},
  {"loss",         0,                              10, 0,                 (int16_t)(LOSS_MAX_ML * 10),  0, SCOPE_PROFILE},
  {"flush",        &Settings::flush,               1,  FLUSH_MIN_SECONDS, FLUSH_MAX_SECONDS,            0, SCOPE_MACHINE},
  {"warm",         &Settings::warm,                1,  WARM_MIN_ML,       WARM_MAX_ML,                  0, SCOPE_MACHINE},
  {"steamtemp",    &Settings::steamingTemperature, 1,  VALUE_MIN,         TEMPERATURE_MAX,              0, SCOPE_MACHINE},
  {"offset",       &Settings::tempOffset,          1,  0,                 TEMPERATURE_OFFSET_MAX,       0, SCOPE_MACHINE},
  {"standby",      &Settings::standbyMinutes,      1,  0,                 STANDBY_MINUTES_MAX,          0, SCOPE_MACHINE},
  {"screenoff",    &Settings::screenOffMinutes,    1,  0,                 STANDBY_MINUTES_MAX,          0, SCOPE_MACHINE},
  {"steamtimeout", &Settings::steamTimeoutMinutes, 1,  0,                 STEAM_TIMEOUT_MINUTES_MAX,    0, SCOPE_MACHINE},
  {"tankfull",     &Settings::tankFullMm,          1,  WATER_LEVEL_FULL_MIN_MM,  WATER_LEVEL_FULL_MAX_MM,  0, SCOPE_TANK},
  {"tankempty",    &Settings::tankEmptyMm,         1,  WATER_LEVEL_EMPTY_MIN_MM, WATER_LEVEL_EMPTY_MAX_MM, 0, SCOPE_TANK},
  {"waterlook",    &Settings::waterLook,           1,  WATER_LOOK_FILL, WATER_LOOK_NUMBER,              0, SCOPE_TANK},
  {"flowgain",     &Settings::flowStopGain,        10, 0,                 STOP_GAIN_MAX_TENTHS,         0, SCOPE_MACHINE},
  {"scalegain",    &Settings::scaleStopGain,       10, 0,                 STOP_GAIN_MAX_TENTHS,         0, SCOPE_MACHINE},
};
static const uint8_t ITEM_COUNT = sizeof(ITEMS) / sizeof(ITEMS[0]);

// A learned value with two decimals, per profile (the same SET line as the others): the stop delays, in seconds (the limits are those
// of the learning, STOP_DELAY_MAX_S, SCALE_STOP_DELAY_MAX_S, so that a value typed here is one the machine could have learned), and the
// loss counted from 1 bar of the puck pressure (barloss, in ml: BAR_LOSS_MAX_ML, volume/FlowVolume.h), and the two values of the first
// drop (volume/FirstDrop.h): its delay after 1 bar (dropdelay, s) and the typical water of that interval (dropvolume, ml); 0 = not
// learned, and typing 0 forgets it.
struct DelayItem {
  const char *name;
  int16_t maximum;   // hundredths
  int16_t standard;
};
static const DelayItem DELAY_ITEMS[] = {
  {"flowstop",  (int16_t)(STOP_DELAY_MAX_S * 100.0f + 0.5f),       (int16_t)(STOP_DELAY_DEFAULT_S * 100.0f + 0.5f)},
  {"scalestop", (int16_t)(SCALE_STOP_DELAY_MAX_S * 100.0f + 0.5f), (int16_t)(SCALE_STOP_DELAY_DEFAULT_S * 100.0f + 0.5f)},
  {"barloss",   (int16_t)(BAR_LOSS_MAX_ML * 100.0f + 0.5f),        (int16_t)(DEFAULT_BAR_LOSS_ML * 100.0f + 0.5f)},
  {"dropdelay",  (int16_t)(FIRST_DROP_DELAY_MAX_S * 100.0f + 0.5f),  0},
  {"dropvolume", (int16_t)(FIRST_DROP_VOLUME_MAX_ML * 100.0f + 0.5f), 0},
  // The pressure of the OPV kept by "c opv [count] save" (bar; shown by b): not in the list, set to carry it over a new layout of the
  // data flash (tools/mapping/flash_backup.py)
  {"opv", (int16_t)(PRESSURE_CAL_STOP_BAR * 100.0f + 0.5f), 0},
};
static const uint8_t DELAY_ITEM_COUNT = sizeof(DELAY_ITEMS) / sizeof(DELAY_ITEMS[0]);

static const DelayItem *findDelayItem(const char *name) {
  for (uint8_t i = 0; i < DELAY_ITEM_COUNT; i++) {
    if (strcmp(DELAY_ITEMS[i].name, name) == 0) {
      return &DELAY_ITEMS[i];
    }
  }
  return 0;
}

bool isDelaySetting(const char *name) { return findDelayItem(name) != 0; }

// "0.45", "1,2", "1" in hundredths. false: not a number, more than two decimals or far too large.
static bool parseHundredths(const char *text, int32_t &value) {
  int32_t whole = 0;
  uint8_t digits = 0;
  while (*text >= '0' && *text <= '9' && digits < 6) {
    whole = whole * 10 + (*text++ - '0');
    digits++;
  }
  if (digits == 0) {
    return false;
  }
  value = whole * 100;
  if (*text == '.' || *text == ',') {
    text++;
    int32_t scale = 10;
    uint8_t decimals = 0;
    while (*text >= '0' && *text <= '9' && decimals < 2) {
      value += (*text++ - '0') * scale;
      scale /= 10;
      decimals++;
    }
    if (decimals == 0) {
      return false;   // "1." alone
    }
  }
  return *text == '\0';
}

RemoteResult setDelaySetting(const char *name, const char *value, float &seconds) {
  const DelayItem *item = findDelayItem(name);
  if (!item) {
    return REMOTE_UNKNOWN_NAME;
  }
  int32_t hundredths;
  if (!parseHundredths(value, hundredths)) {
    return REMOTE_BAD_VALUE;
  }
  if (hundredths > item->maximum) {
    return REMOTE_OUT_OF_RANGE;
  }
  if (strcmp(name, "barloss") == 0) {
    hundredths = (hundredths + 5) / 10 * 10;   // kept in tenths (SettingsStore::saveBarLoss): what is answered is what stays
  } else if (strcmp(name, "dropdelay") == 0) {
    hundredths = (hundredths + 5) / 10 * 10;   // kept in tenths (SettingsStore::saveFirstDrop)
  } else if (strcmp(name, "dropvolume") == 0) {
    hundredths = (hundredths + 25) / 50 * 50;  // kept in halves of ml
  }
  seconds = hundredths / 100.0f;
  return REMOTE_OK;
}

// Hundredths as "1.25", integers only (as everywhere in the console)
static void formatSeconds(char *text, size_t size, float seconds) {
  const int hundredths = (int)(seconds * 100.0f + 0.5f);
  snprintf(text, size, "%d.%02d", hundredths / 100, hundredths % 100);
}

static const RemoteItem *findItem(const char *name) {
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (strcmp(ITEMS[i].name, name) == 0) {
      return &ITEMS[i];
    }
  }
  return 0;
}

static int16_t valueOf(const Settings &settings, const RemoteItem &item) {
  return item.field ? settings.*item.field : (int16_t)(settings.loss * 10.0f + 0.5f);   // the flow limit is already in tenths
}

// The value of a blank EEPROM: for what a profile keeps, the default of the profile listed (its JSON)
static int16_t defaultOf(const Settings &settings, const RemoteItem &item) {
  const ProfileValues profile = profileDefaults(settings.slot());
  if (!item.field) return (int16_t)(profile.loss * 10.0f + 0.5f);
  if (item.field == &Settings::temperature) return profile.temperature;
  if (item.field == &Settings::volume) return profile.volume;
  if (item.field == &Settings::preinfusion) return profile.preinfusion;
  if (item.field == &Settings::preinfusionWait) return profile.preinfusionWait;
  if (item.field == &Settings::flowLimit) return profile.flowLimit;
  if (item.field == &Settings::preinfusionTimeout) return profile.preinfusionTimeout;
  if (item.field == &Settings::timeSeconds) return (int16_t)profileTimeSeconds();
  if (item.field == &Settings::pressureBar) return profile.pressureBar;
  if (item.field == &Settings::flush) return DEFAULT_FLUSH_SECONDS;
  if (item.field == &Settings::warm) return DEFAULT_WARM_ML;
  if (item.field == &Settings::steamingTemperature) return DEFAULT_STEAMING_TEMPERATURE;
  if (item.field == &Settings::tempOffset) return TEMPERATURE_OFFSET;
  if (item.field == &Settings::standbyMinutes) return STANDBY_MINUTES;
  if (item.field == &Settings::steamTimeoutMinutes) return STEAM_TIMEOUT_MINUTES;
  if (item.field == &Settings::screenOffMinutes) return STANDBY_SCREEN_OFF_MINUTES;
  if (item.field == &Settings::flowStopGain) return STOP_DELAY_GAIN_TENTHS;
  if (item.field == &Settings::scaleStopGain) return SCALE_STOP_GAIN_TENTHS;
  if (item.field == &Settings::tankFullMm) return WATER_LEVEL_FULL_MM;
  if (item.field == &Settings::tankEmptyMm) return WATER_LEVEL_EMPTY_MM;
  if (item.field == &Settings::waterLook) return WATER_LOOK_FILL;
  if (item.field == &Settings::boiler) return 1;
  return 0;   // prepump: the level of the profile
}

// "93", "45.5", "45,5" in units of 1 / scale. false: not a number, negative, too many decimals or far too large.
static bool parseValue(const char *text, uint8_t scale, int32_t &value) {
  int32_t whole = 0;
  uint8_t digits = 0;
  while (*text >= '0' && *text <= '9' && digits < 6) {
    whole = whole * 10 + (*text++ - '0');
    digits++;
  }
  if (digits == 0) {
    return false;
  }
  value = whole * scale;
  if ((*text == '.' || *text == ',') && text[1] >= '0' && text[1] <= '9') {
    const int32_t decimal = text[1] - '0';
    if (scale == 1 && decimal != 0) {
      return false;   // a whole number is expected
    }
    value += scale == 10 ? decimal : 0;
    text += 2;
  }
  return *text == '\0';
}

RemoteResult setRemoteSetting(Settings &settings, const char *name, const char *value) {
  const RemoteItem *item = findItem(name);
  if (!item) {
    return REMOTE_UNKNOWN_NAME;
  }
  int32_t number;
  if (!parseValue(value, item->scale, number)) {
    return REMOTE_BAD_VALUE;
  }
  if (number < item->minimum || number > item->maximum || (number > 0 && number < item->lowest)) {
    return REMOTE_OUT_OF_RANGE;
  }

  if (item->field) {
    settings.*item->field = (int16_t)number;   // the flow limit is kept in tenths, as it is given here
  } else {
    settings.loss = number / 10.0f;
  }
  return REMOTE_OK;
}

// A number in units of 1 / scale, as text
static void formatValue(char *text, size_t size, int16_t value, uint8_t scale) {
  if (scale == 10) {
    snprintf(text, size, "%d.%d", value / 10, value % 10);
  } else {
    snprintf(text, size, "%d", value);
  }
}

// One "SET" line
static void printItem(const Settings &settings, const RemoteItem &item) {
  char value[8], minimum[8], maximum[8], standard[8], lowest[8];
  formatValue(value, sizeof(value), valueOf(settings, item), item.scale);
  formatValue(minimum, sizeof(minimum), item.minimum, item.scale);
  formatValue(maximum, sizeof(maximum), item.maximum, item.scale);
  formatValue(standard, sizeof(standard), defaultOf(settings, item), item.scale);
  formatValue(lowest, sizeof(lowest), item.lowest, item.scale);
  char line[80];
  snprintf(line, sizeof(line), "SET %s %s %s %s %s %s", item.name, value, minimum, maximum, standard, lowest);
  consolePrintln((const char *)line);
}

static void printDelayLine(const LearnedDelay &delay) {
  const DelayItem *item = findDelayItem(delay.name);
  if (!item) {
    return;
  }
  char value[8], maximum[8], standard[8], line[80];
  formatSeconds(value, sizeof(value), delay.seconds);
  formatSeconds(maximum, sizeof(maximum), item->maximum / 100.0f);
  formatSeconds(standard, sizeof(standard), item->standard / 100.0f);
  snprintf(line, sizeof(line), "SET %s %s 0.00 %s %s 0.00", item->name, value, maximum, standard);
  consolePrintln((const char *)line);
}

void printRemoteSettings(const Settings &settings, const LearnedDelay *delays, uint8_t delayCount, uint8_t chosenSlot, bool waterSensor) {
  consolePrintln("SETTINGS");
  // The profiles of the menu, the one the settings are listed for. A utility has no settings and no slot of its own: it is not among them,
  // and when it is the one chosen a line of its own says so (the profile marked is then the coffee that comes back after it).
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (profileAt(i).utility) {
      continue;
    }
    char line[60];
    snprintf(line, sizeof(line), "PROFILE %u %u %s", (unsigned)profileAt(i).slot,
             (unsigned)(profileAt(i).slot == (chosenSlot < PROFILE_SLOTS ? chosenSlot : settings.slot())), profileAt(i).shortName);
    consolePrintln((const char *)line);
  }
  if (settings.utility) {
    char line[32];
    snprintf(line, sizeof(line), "UTILITY %s", profileAt(settings.chosenProfile()).shortName);
    consolePrintln((const char *)line);
  }
  char edit[16];
  snprintf(edit, sizeof(edit), "EDIT %u", (unsigned)settings.slot());
  consolePrintln((const char *)edit);

  // What this profile keeps (and uses), then what is common to the machine. The stop delay of the flow meters is per profile.
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (ITEMS[i].scope != SCOPE_MACHINE && ITEMS[i].scope != SCOPE_TANK && shows(settings, ITEMS[i].scope)) {
      printItem(settings, ITEMS[i]);
    }
  }
  for (uint8_t i = 0; i < delayCount; i++) {
    if (strcmp(delays[i].name, "flowstop") == 0 && shows(settings, SCOPE_VOLUME)) {
      printDelayLine(delays[i]);
    }
    // The count from 1 bar is made for every profile but MANUAL
    if (strcmp(delays[i].name, "barloss") == 0 && profileStyle((uint8_t)settings.profile) != PROFILE_STYLE_MANUAL) {
      printDelayLine(delays[i]);
    }
    // The first drop: given only for a profile that uses it (ConsoleCommands::handleSettingsLine())
    if (strncmp(delays[i].name, "drop", 4) == 0) {
      printDelayLine(delays[i]);
    }
  }
  consolePrintln("MACHINE");
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    if (ITEMS[i].scope == SCOPE_MACHINE || (ITEMS[i].scope == SCOPE_TANK && waterSensor)) {
      printItem(settings, ITEMS[i]);
    }
  }
  for (uint8_t i = 0; i < delayCount; i++) {
    if (strcmp(delays[i].name, "scalestop") == 0) {
      printDelayLine(delays[i]);
    }
  }
  consolePrintln("END");
}

bool remoteSettingText(const Settings &settings, const char *name, char *text, size_t size) {
  const RemoteItem *item = findItem(name);
  if (!item) {
    return false;
  }
  char value[8];
  formatValue(value, sizeof(value), valueOf(settings, *item), item->scale);
  snprintf(text, size, "%s %s", item->name, value);
  return true;
}

void printRemoteSetting(const Settings &settings, const char *name) {
  char line[40] = "OK ";
  if (!remoteSettingText(settings, name, line + 3, sizeof(line) - 3)) {
    consolePrintln("ERR unknown name");
    return;
  }
  consolePrintln((const char *)line);
}

void printRemoteDelay(const char *name, float seconds) {
  char value[8], line[40];
  formatSeconds(value, sizeof(value), seconds);
  snprintf(line, sizeof(line), "OK %s %s", name, value);
  consolePrintln((const char *)line);
}
