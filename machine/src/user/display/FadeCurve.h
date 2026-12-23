/*
  FadeCurve: the brightness of what fades in, the same curve for a row of values, the name of the profile screen and the ring of the settings
  mode (which reads it downwards: its part fades out).
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

// What a text that fades in starts from (0 to 255, see FADE_IN_START_PERCENT)
static const uint8_t FADE_IN_START_LEVEL = 255 * FADE_IN_START_PERCENT / 100;

// The brightness (startLevel to 255) after "elapsed" ms of a fade in that lasts "duration" ms: fast first, slow at the end (a cubic).
// elapsed is under duration: the caller draws the end of the fade itself. In whole numbers: it is asked at every frame.
inline uint8_t fadeInLevel(uint32_t elapsed, uint32_t duration, uint8_t startLevel) {
  const uint32_t remaining = 255 - elapsed * 255 / duration;
  const uint32_t eased = 255 - remaining * remaining * remaining / (255 * 255);   // 0 to 255
  return (uint8_t)(startLevel + eased * (255 - startLevel) / 255);
}
