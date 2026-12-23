// DisplayIcons.cpp: the icons and the pictures of the display (compressed, see IconsData.h), see Display.h.

#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

// ------------------------------------------------------------
// Icons

// COLOR_ICON blended with COLOR_BG: BLEND_COLOR() in DisplayText.h

// The bits of a compressed icon (PROGMEM), most significant bit first
struct IconBits {
  const uint8_t *next;   // next byte to load
  uint8_t current;       // the bits of the byte not read yet, in the high bits
  uint8_t left;          // how many of them

  uint8_t get(uint8_t count) {
    uint8_t value = 0;
    while (count--) {
      if (!left) {
        current = pgm_read_byte(next++);
        left = 8;
      }
      value = (value << 1) | (current >> 7);
      current <<= 1;
      left--;
    }
    return value;
  }
};

// Draw an icon stored as 4-bit opacity (16 levels), compressed (PROGMEM), row by row. The data is a stream of tokens
// (tools/display/compress_icons.cpp writes it from tools/display/icons_raw.h):
// the first two bits are the kind of the token:
//     00 nnnnn           nnnnn + 1 pixels of level 0 (the background)
//     11 nnnn            nnnn + 1 pixels of level 15 (the full color)
//     01 llll            one pixel of level llll (an edge pixel)
//     10 llll mmmmmm     mmmmmm + 1 pixels of level llll (the large areas of the welcome picture)
// Level 0 (background) is not drawn: the screen is already filled with COLOR_BG. Level l is l/15 of the icon color.
//
// A run is drawn as one burst of one color (a window of one row, then the pixels), not pixel by pixel: setting
// a window costs more than a pixel, so the runs of the icons and of the welcome picture are drawn several times
// faster. A run that reaches the end of a row goes on in the next one (a burst per row).
// firstRow: the rows above it are not drawn (the water of the drop).
static void drawIcon(int16_t x, int16_t y, const uint8_t *data, uint8_t width, uint8_t height, uint8_t firstRow = 0) {
  IconBits bits = {data, 0, 0};
  uint8_t row = 0, column = 0;   // the next pixel of the icon

  screen().startWrite();
  while (row < height) {
    const uint8_t kind = bits.get(2);
    uint8_t level = 0, run = 1;
    if (kind == 0) run = bits.get(5) + 1;
    else if (kind == 3) { level = 15; run = bits.get(4) + 1; }
    else {
      level = bits.get(4);
      if (kind == 2) run = bits.get(6) + 1;
    }

    while (run) {
      const uint8_t part = (run < width - column) ? run : (uint8_t)(width - column);   // up to the end of the row
      if (level && row >= firstRow) {
        screen().setAddrWindow(x + column, y + row, part, 1);
        const uint16_t color = BLEND_COLOR(level);
        screen().pushColor(dimColor(color), part);
      }
      run -= part;
      column += part;
      if (column == width) {   // next row
        column = 0;
        row++;
      }
    }
  }
  screen().endWrite();
}

// The welcome picture, at start-up: drawn while the backlight is off, so that it appears complete, then the
// backlight goes on. It stays until endWelcome().
void beginWelcome() {
  drawIcon(WELCOME_X, WELCOME_Y, ICON_WELCOME, ICON_WELCOME_WIDTH, ICON_WELCOME_HEIGHT);   // drawn in the dark
  // The backlight rises to full in BACKLIGHT_FADE_IN_MS, like the other fades of the backlight (same curve). This runs in setup(), where the
  // loop does not exist yet and finishWelcome() waits anyway: a plain delay() is fine here (a fixed number of steps, no clock needed).
  const uint8_t steps = (uint8_t)(BACKLIGHT_FADE_IN_MS / 5UL > 100UL ? 100UL : BACKLIGHT_FADE_IN_MS / 5UL);
  for (uint8_t step = 1; step < steps; step++) {
    setBacklight((uint8_t)((uint16_t)step * 255 / steps));
    delay(BACKLIGHT_FADE_IN_MS / steps);
  }
  setBacklight(255);
}

// The end of the welcome picture: the backlight goes off and only the square of the picture is cleared (the rest of
// the screen is already clear: 6 times less to send than a whole screen, and nothing is seen anyway). The real screen
// is then drawn in the dark, and shown at once by showDisplay().
void endWelcome() {
  setBacklight(0);
  screen().fillRect(WELCOME_X, WELCOME_Y, ICON_WELCOME_WIDTH, ICON_WELCOME_HEIGHT, COLOR_BG);
}

// The standby: the welcome picture replaces the whole screen. The screen is cleared and the picture drawn without touching the
// backlight: the caller has switched it off (ScreenController, fade) and lights it again. The values that were on the screen are gone: the
// number fields are not valid any more, so the real screen is drawn in full when it comes back.
void showStandbyPicture() {
  clearScreen();
  drawIcon(WELCOME_X, WELCOME_Y, ICON_WELCOME, ICON_WELCOME_WIDTH, ICON_WELCOME_HEIGHT);
}

// The fixed icons: thermometer, drop and clock.
void drawIcons() {
  drawIcon(ICON_THERMOMETER_X, ICON_THERMOMETER_Y, ICON_THERMOMETER, ICON_THERMOMETER_WIDTH, ICON_THERMOMETER_HEIGHT);
  drawIcon(ICON_DROP_X,        ICON_DROP_Y,        ICON_DROP,        ICON_DROP_WIDTH,        ICON_DROP_HEIGHT);
  drawIcon(ICON_CLOCK_X,       ICON_CLOCK_Y,       ICON_CLOCK,       ICON_CLOCK_WIDTH,       ICON_CLOCK_HEIGHT);
}

void drawTopIcons(bool compact) {
  if (compact) {
    drawIcon(COMPACT_ICON_AXIS - ICON_GAUGE_WIDTH / 2, COMPACT_GAUGE_Y, ICON_GAUGE, ICON_GAUGE_WIDTH, ICON_GAUGE_HEIGHT);
    drawIcon(COMPACT_ICON_AXIS - ICON_THERMOMETER_SMALL_WIDTH / 2, COMPACT_THERMOMETER_Y, ICON_THERMOMETER_SMALL,
             ICON_THERMOMETER_SMALL_WIDTH, ICON_THERMOMETER_SMALL_HEIGHT);
  } else {
    drawIcon(ICON_THERMOMETER_X, ICON_THERMOMETER_Y, ICON_THERMOMETER, ICON_THERMOMETER_WIDTH, ICON_THERMOMETER_HEIGHT);
  }
}

// What dresses the steaming screen (drawn once, never touched by the temperature): the thermometer left of the temperature, the
// volutes of steam above it. The text under it is drawSteamTag(): "STEAM" (without a pressure to show there), or "COOLDOWN" on
// the same screen after the steaming.
void drawSteamIcon() {
  drawIcon(STEAM_ICON_X, STEAM_ICON_Y, ICON_THERMOMETER, ICON_THERMOMETER_WIDTH, ICON_THERMOMETER_HEIGHT);
  drawIcon(STEAM_WISPS_X, STEAM_WISPS_Y, ICON_STEAM, ICON_STEAM_WIDTH, ICON_STEAM_HEIGHT);
}

void drawSteamTag(bool cooldown) {
  screen().fillRect(STEAM_TAG_ZONE_X, STEAM_TAG_ZONE_Y, STEAM_TAG_ZONE_WIDTH, STEAM_TAG_ZONE_HEIGHT, COLOR_BG);
  if (cooldown) {
    putText(FONT_TAG, COOLDOWN_TAG_X, STEAM_TAG_BASELINE, COLOR_TAG, F("=>>8?>3@"));   // FontTag codes: C O O L D O W N
  } else {
    putText(FONT_TAG, STEAM_TAG_X, STEAM_TAG_BASELINE, COLOR_TAG, F(":624<"));         // FontTag codes: S T E A M
  }
}

// The water stands on the bottom of the inside of the drop: the rows of ICON_WATER from the bottom up, in proportion (a row per 4 or 5 %),
// one at least as soon as there is water, the tip at 100 %.
uint8_t dropWaterRows(uint8_t percent) {
  return (uint8_t)((percent * ICON_WATER_HEIGHT + 99) / 100);
}

// The drop icon and what is inside it. Not visible = both are erased (blinking).
void drawDrop(bool visible, DropInside inside, uint8_t value) {
  screen().fillRect(ICON_DROP_X, ICON_DROP_Y, ICON_DROP_WIDTH, ICON_DROP_HEIGHT, COLOR_BG);
  if (visible) {
    drawIcon(ICON_DROP_X, ICON_DROP_Y, ICON_DROP, ICON_DROP_WIDTH, ICON_DROP_HEIGHT);
    if (inside == DROP_WATER) {
      drawIcon(DROP_WATER_X, DROP_WATER_Y, ICON_WATER, ICON_WATER_WIDTH, ICON_WATER_HEIGHT, ICON_WATER_HEIGHT - value);
    } else if (inside == DROP_NUMBER) {
      drawDropNumber(value);
    }
  }
}
