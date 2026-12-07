// RemoteSettings.cpp: see RemoteSettings.h

#include "RemoteSettings.h"
#include "../Config.h"
#include "../coffee/ShotProfile.h"
#include "../drivers/ConsoleOut.h"
#include <stdio.h>
#include <string.h>

// One setting. The numbers are in units of 1 / scale (scale 10: one decimal).
struct RemoteItem {
  const char *name;
  int16_t Settings::*field;   // 0: the loss, which is a float
  uint8_t scale;              // 1 or 10
  int16_t minimum, maximum;
  int16_t lowest;             // not 0: the value is 0 (off) or at least this
};

// The limits are those of the menu of the machine (ParameterEditor.cpp) and of SettingsStore::load()
static const RemoteItem ITEMS[] = {
  {"temp",         &Settings::temperature,         1,  VALUE_MIN,         TEMPERATURE_MAX,              0},
  {"volume",       &Settings::volume,              1,  VALUE_MIN,         VOLUME_MAX,                   0},
  {"preml",        &Settings::preinfusion,         1,  VALUE_MIN,         PREINFUSION_AUTO,             0},
  {"prewait",      &Settings::preinfusionWait,     1,  VALUE_MIN,         PREINFUSION_WAIT_MAX_SECONDS, 0},
  {"prepump",      &Settings::preinfusionPump,     1,  0,                 PUMP_LEVEL_FULL,              PREINFUSION_PUMP_MIN},
  {"pretimeout",   &Settings::preinfusionTimeout,  1,  PREINFUSION_TIMEOUT_MIN_SECONDS, PREINFUSION_TIMEOUT_MAX_SECONDS, 0},
  {"flowlimit",    &Settings::flowLimit,           10, 0,                 FLOW_LIMIT_MAX_TENTHS,        FLOW_LIMIT_MIN_TENTHS},
  {"flush",        &Settings::flush,               1,  FLUSH_MIN_SECONDS, FLUSH_MAX_SECONDS,            0},
  {"warm",         &Settings::warm,                1,  WARM_MIN_ML,       WARM_MAX_ML,                  0},
  {"steamtemp",    &Settings::steamingTemperature, 1,  VALUE_MIN,         TEMPERATURE_MAX,              0},
  {"offset",       &Settings::tempOffset,          1,  0,                 TEMPERATURE_OFFSET_MAX,       0},
  {"loss",         0,                              10, 0,                 (int16_t)(LOSS_MAX_ML * 10),  0},
  {"standby",      &Settings::standbyMinutes,      1,  0,                 STANDBY_MINUTES_MAX,          0},
  {"steamtimeout", &Settings::steamTimeoutMinutes, 1,  0,                 STEAM_TIMEOUT_MINUTES_MAX,    0},
  {"flowgain",     &Settings::flowStopGain,        10, 0,                 STOP_GAIN_MAX_TENTHS,         0},
  {"scalegain",    &Settings::scaleStopGain,       10, 0,                 STOP_GAIN_MAX_TENTHS,         0},
};
static const uint8_t ITEM_COUNT = sizeof(ITEMS) / sizeof(ITEMS[0]);

// A stop delay: hundredths of a second (the same SET line as the others, with two decimals). The limits are those of the learning
// (STOP_DELAY_MAX_S, SCALE_STOP_DELAY_MAX_S), so that a value typed here is one the machine could have learned.
struct DelayItem {
  const char *name;
  int16_t maximum;   // hundredths of a second
  int16_t standard;
};
static const DelayItem DELAY_ITEMS[] = {
  {"flowstop",  (int16_t)(STOP_DELAY_MAX_S * 100.0f + 0.5f),       (int16_t)(STOP_DELAY_DEFAULT_S * 100.0f + 0.5f)},
  {"scalestop", (int16_t)(SCALE_STOP_DELAY_MAX_S * 100.0f + 0.5f), (int16_t)(SCALE_STOP_DELAY_DEFAULT_S * 100.0f + 0.5f)},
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

// The value of a blank EEPROM (the first three come from the profile of the AUTO extraction)
static int16_t defaultOf(const RemoteItem &item) {
  if (!item.field) return (int16_t)(DEFAULT_LOSS_ML * 10.0f + 0.5f);
  if (item.field == &Settings::temperature) return DEFAULT_TEMPERATURE;
  if (item.field == &Settings::volume) return (int16_t)profileVolumeMl();
  if (item.field == &Settings::preinfusion) return (int16_t)profilePreinfusionMl();
  if (item.field == &Settings::preinfusionWait) return (int16_t)profileWaitSeconds();
  if (item.field == &Settings::flowLimit) return DEFAULT_FLOW_LIMIT_TENTHS;
  if (item.field == &Settings::flush) return DEFAULT_FLUSH_SECONDS;
  if (item.field == &Settings::warm) return DEFAULT_WARM_ML;
  if (item.field == &Settings::steamingTemperature) return DEFAULT_STEAMING_TEMPERATURE;
  if (item.field == &Settings::tempOffset) return TEMPERATURE_OFFSET;
  if (item.field == &Settings::standbyMinutes) return STANDBY_MINUTES;
  if (item.field == &Settings::steamTimeoutMinutes) return STEAM_TIMEOUT_MINUTES;
  if (item.field == &Settings::flowStopGain) return STOP_DELAY_GAIN_TENTHS;
  if (item.field == &Settings::scaleStopGain) return SCALE_STOP_GAIN_TENTHS;
  if (item.field == &Settings::preinfusionTimeout) return (int16_t)profilePreinfusionTimeoutSeconds();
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

void printRemoteSettings(const Settings &settings, const LearnedDelay *delays, uint8_t delayCount) {
  consolePrintln("SETTINGS");
  for (uint8_t i = 0; i < ITEM_COUNT; i++) {
    const RemoteItem &item = ITEMS[i];
    char value[8], minimum[8], maximum[8], standard[8], lowest[8];
    formatValue(value, sizeof(value), valueOf(settings, item), item.scale);
    formatValue(minimum, sizeof(minimum), item.minimum, item.scale);
    formatValue(maximum, sizeof(maximum), item.maximum, item.scale);
    formatValue(standard, sizeof(standard), defaultOf(item), item.scale);
    formatValue(lowest, sizeof(lowest), item.lowest, item.scale);
    char line[80];
    snprintf(line, sizeof(line), "SET %s %s %s %s %s %s", item.name, value, minimum, maximum, standard, lowest);
    consolePrintln((const char *)line);
  }
  for (uint8_t i = 0; i < delayCount; i++) {
    const DelayItem *item = findDelayItem(delays[i].name);
    if (!item) {
      continue;
    }
    char value[8], maximum[8], standard[8], line[80];
    formatSeconds(value, sizeof(value), delays[i].seconds);
    formatSeconds(maximum, sizeof(maximum), item->maximum / 100.0f);
    formatSeconds(standard, sizeof(standard), item->standard / 100.0f);
    snprintf(line, sizeof(line), "SET %s %s 0.00 %s %s 0.00", item->name, value, maximum, standard);
    consolePrintln((const char *)line);
  }
  consolePrintln("END");
}

void printRemoteSetting(const Settings &settings, const char *name) {
  const RemoteItem *item = findItem(name);
  if (!item) {
    consolePrintln("ERR unknown name");
    return;
  }
  char value[8], line[40];
  formatValue(value, sizeof(value), valueOf(settings, *item), item->scale);
  snprintf(line, sizeof(line), "OK %s %s", item->name, value);
  consolePrintln((const char *)line);
}

void printRemoteDelay(const char *name, float seconds) {
  char value[8], line[40];
  formatSeconds(value, sizeof(value), seconds);
  snprintf(line, sizeof(line), "OK %s %s", name, value);
  consolePrintln((const char *)line);
}
