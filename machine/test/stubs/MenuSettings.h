// The settings of the menu a test starts an extraction with: those it does not name are the ones of the profile
#pragma once
#include "src/common/model/MenuValues.h"

static inline MenuValues menu(uint16_t preinfusionMl, uint16_t waitSeconds, float flowLimitMlPerS = 0.0f, uint8_t preinfusionPump = 0,
                              uint16_t timeoutSeconds = 0, float pressureBar = 0.0f) {
  return MenuValues(preinfusionMl, waitSeconds, flowLimitMlPerS, preinfusionPump, timeoutSeconds, pressureBar);
}
