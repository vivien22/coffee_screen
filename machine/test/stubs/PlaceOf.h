// Where a profile of the firmware is in the menu, by the "id" of its JSON
#pragma once
#include <cstring>
#include "src/common/model/ShotProfile.h"

static inline uint8_t profilePlace(const char *id) {
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (strcmp(profileAt(i).id, id) == 0) return i;
  }
  return 0xFF;
}
