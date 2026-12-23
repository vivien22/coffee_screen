// FadeLevel.h: the brightness of what fades in after a change of parameter, a row (ScreenController) or a part of the ring (ProgressRing):
// the same curve, so that both come up together.

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"

// elapsed: since the start of the fade in, less than FADE_IN_MS. From FADE_IN_START_PERCENT to 255, ease-out: fast first, slow at the end.
static inline uint8_t fadeInLevel(uint32_t elapsed) {
  const uint32_t remaining = 255 - elapsed * 255 / (FADE_IN_MS ? FADE_IN_MS : 1);
  const uint32_t eased = 255 - remaining * remaining * remaining / (255 * 255);   // 0 to 255
  const uint32_t start = 255 * FADE_IN_START_PERCENT / 100;
  return (uint8_t)(start + eased * (255 - start) / 255);
}
