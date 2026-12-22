#pragma once
// Set one field of the saved settings: SAVE(store, flush, 8)
#define SAVE(store, field, value) do { Settings _t = (store).load(); _t.field = (value); (store).save(_t); } while (0)

// A machine never used: the settings and what was learned take their defaults at the next load() (the journal is left as it is)
#include <string.h>
#include "src/core/storage/FlashMap.h"
static inline void blankSettings() {
  memset(EEPROM.mem + SETTINGS_ADDRESS, 0xFF, SETTINGS_ZONE_SIZE);
  memset(EEPROM.mem + LEARNED_ADDRESS, 0xFF, LEARNED_ZONE_SIZE);
}
