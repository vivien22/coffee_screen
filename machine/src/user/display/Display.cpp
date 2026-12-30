/*
  display: drawing of the coffee screen (see Display.h). The screen driver is in Screen.h, the text engine in DisplayText.cpp, the icons
  and the pictures in DisplayIcons.cpp; this file draws the fields of the screen.
*/

#include <math.h>
#include <string.h>
#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

static Screen theScreen(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);   // private to this file: see screen() in Screen.h

Screen &screen() {
  return theScreen;
}

static NumberField temperatureField, volumeField, durationField;

// Starts the GC9A01 and clears the screen. The backlight stays off (until showDisplay()): nothing is seen while the
// screen is filled and drawn.
void beginDisplay() {
  // Set Blk Pin of the screen to Low in order to avoid artefacts before the screen is filled of black
  pinMode(PIN_TFT_BL, OUTPUT);
  setBacklight(0);   // from now on the pin is only driven by analogWrite (never digitalWrite: they do not mix)

  screen().begin(TFT_SPI_HZ);
  screen().fillScreen(COLOR_BG);
  temperatureField.valid = volumeField.valid = durationField.valid = false;
  prepareArc();   // here, in the dark: not at the first progress arc
}

// Switches the backlight on: the screen appears as it has been drawn.
void showDisplay() {
  setBacklight(255);
}

// The backlight is driven by PWM (D9 is a PWM pin of the Nano R4). The eye does not see the brightness in proportion to the power: the
// level (0 to 255, what the eye should get) is squared to give the duty cycle (quadratic curve, close to a gamma of 2), so that a fade looks
// even and the low levels are not crowded at the end.
void setBacklight(uint8_t level) {
  analogWrite(PIN_TFT_BL, (int)((uint16_t)level * level / 255));
}

// ------------------------------------------------------------
// Values

void forgetField(uint8_t field) {
  (field == 0 ? temperatureField : (field == 1 ? volumeField : durationField)).valid = false;
}

void repaintField(uint8_t field) {
  NumberField &f = (field == 0 ? temperatureField : (field == 1 ? volumeField : durationField));
  f.valid = false;
  f.repaint = true;
}

// Temperature: a decimal is added below 100 degrees (small digits only); the unit follows the number.
void drawTemperature(double value, TextSize size) {
  // Display one decimal below 100 °C; use an integer at 100 °C and above.
  const uint16_t roundedTenths = (uint16_t)(value * 10.0 + 0.5);
  const bool showDecimal = (value < 100 && roundedTenths < 1000);
  const uint16_t integerValue = showDecimal
    ? roundedTenths / 10
    : (uint16_t)(value + 0.5);

  // The decimal point is the glyph ':' of FontSmall (see Fonts.h): the number and its decimal are one text
  char text[6];
  itoa(integerValue, text, 10);
  if (showDecimal && size == TEXT_SIZE_SMALL) {
    const uint8_t length = strlen(text);
    text[length] = ':';
    text[length + 1] = (char)('0' + (roundedTenths % 10));
    text[length + 2] = 0;
  }

  if (strlen(text) > 2) {
    size = TEXT_SIZE_SMALL;   // three digits do not fit in large ones (drawNumber()): the baseline is the one of the small ones too
  }
  const int16_t baseline = (size == TEXT_SIZE_LARGE) ? TEMPERATURE_LARGE_BASELINE : TEMPERATURE_BASELINE;

  bool moved;
  const int16_t xNumberEnd = drawNumber(temperatureField, text, size, PHASE_TAG_NONE, false,
                                        TEMPERATURE_ZONE_X, TEMPERATURE_ZONE_Y, TEMPERATURE_ZONE_WIDTH, TEMPERATURE_ZONE_HEIGHT,
                                        TEMPERATURE_X, baseline, moved);

  if (moved) {
    // Degree sign (glyph '4' of FontUnit, centered on the cursor), then the unit
    putText(FONT_UNIT, xNumberEnd + TEMPERATURE_DEGREE_DX, TEMPERATURE_DEGREE_Y, COLOR_TEXT, F("4"));
    putText(FONT_UNIT, xNumberEnd + TEMPERATURE_UNIT_DX, TEMPERATURE_UNIT_BASELINE, COLOR_TEXT,
            F("0"));   // FontUnit codes: '0' = C, '2' '1' = ml, '3' = s (see Fonts.h)
  }
}

// The whole screen cleared before another one is drawn: the number fields are not valid any more. The screen is round, so its corners
// (a fifth of the pixels of the square) are never seen and are not sent: horizontal bands, each as wide as the circle at its widest row.
// A short band follows the circle closer but costs one more window; CLEAR_BAND must divide 120, so that no band straddles the middle.
// For the R4 only: a plain fillScreen() again at the ESP32 port (decided by the user 2026-12-27).
void clearScreen() {
  static const int16_t CLEAR_BAND = 8, RADIUS = 120;
  for (int16_t y = 0; y < 2 * RADIUS; y += CLEAR_BAND) {
    const int16_t dy = y < RADIUS ? RADIUS - y - CLEAR_BAND : y - RADIUS;   // from the middle to the nearest edge of the band
    const int16_t half = (int16_t)ceilf(sqrtf((float)(RADIUS * RADIUS - dy * dy)));
    screen().fillRect(RADIUS - half, y, 2 * half, CLEAR_BAND, COLOR_BG);
  }
  temperatureField.valid = volumeField.valid = durationField.valid = false;
}

// Steaming mode: the temperature in large digits (integer), left-aligned next to the thermometer; the unit follows it.
void drawSteamTemperature(double value, bool error) {
  if (error) {
    screen().fillRect(STEAM_ZONE_X, STEAM_ZONE_Y, STEAM_ZONE_WIDTH, STEAM_ZONE_HEIGHT, COLOR_BG);
    temperatureField.valid = false;
    temperatureField.repaint = false;   // the number that comes after erases ERR, even when a fade ended on ERR
    putText(FONT_ERROR_LARGE, STEAM_ERROR_X, STEAM_ERROR_BASELINE, COLOR_TEXT, F("011"));   // FontError codes: E R R
    return;
  }
  char text[6];
  itoa(value < 0 ? 0 : (int)(value + 0.5), text, 10);
  bool moved;
  const int16_t xEnd = drawNumber(temperatureField, text, TEXT_SIZE_LARGE, PHASE_TAG_NONE, false,
                                  STEAM_ZONE_X, STEAM_ZONE_Y, STEAM_ZONE_WIDTH, STEAM_ZONE_HEIGHT,
                                  STEAM_X, STEAM_BASELINE, moved, true);
  if (moved) {
    putText(FONT_UNIT, xEnd + TEMPERATURE_DEGREE_DX, STEAM_DEGREE_Y, COLOR_TEXT, F("4"));
    putText(FONT_UNIT, xEnd + TEMPERATURE_UNIT_DX, STEAM_UNIT_BASELINE, COLOR_TEXT, F("0"));
  }
}

// "ERR" in white, in 30 px capitals: FontErrorSmall ('0' = E, '1' = R). The field remembers it as a look of its own: it is erased and
// drawn again only if something else was drawn there since (it would blink), and a number that comes after is drawn in full.
void drawTemperatureError() {
  if (temperatureField.valid && temperatureField.tag == PHASE_TAG_ERROR) {
    return;
  }
  eraseZone(TEMPERATURE_ZONE_X, TEMPERATURE_ZONE_Y, TEMPERATURE_ZONE_WIDTH, TEMPERATURE_ZONE_HEIGHT);
  temperatureField.valid = true;
  temperatureField.tag = PHASE_TAG_ERROR;
  temperatureField.repaint = false;
  putText(FONT_ERROR_SMALL, TEMPERATURE_X, TEMPERATURE_ERROR_BASELINE, COLOR_TEXT, F("011"));
}

// The width of a text by its advances
static int16_t widthOf(const GFXfont *font, const char *codes) {
  int16_t width = 0;
  for (const char *c = codes; *c; c++) {
    width += pgm_read_byte(&glyphOf(font, *c)->xAdvance);
  }
  return width;
}

// The letters of a phase tag. FontTag only holds those of its words, under codes of its own (see Fonts.h).
static const char *tagCodes(PhaseTag tag) {
  switch (tag) {
    case PHASE_TAG_LIMIT:              return "85<56";
    case PHASE_TAG_WARM:               return "341<";
    case PHASE_TAG_TIME:               return "65<2";
    case PHASE_TAG_WATER_PUMP:
    case PHASE_TAG_STEPS_PUMP:         return "09<0";
    case PHASE_TAG_WATER_PAUSE:
    case PHASE_TAG_STEPS_PAUSE:        return "049:2";
    case PHASE_TAG_PREINFUSION:
    case PHASE_TAG_PREINFUSION_TENTHS: return "012";     // PRE
    case PHASE_TAG_CALIBRATION:        return "=48";     // CAL
    case PHASE_TAG_FLUSH:              return "789:;";
    default:                           return "3456";    // WAIT
  }
}

static void drawTag(PhaseTag tag, int16_t x, int16_t baseline) {
  putText(FONT_TAG, x, baseline, COLOR_TAG, reinterpret_cast<Text>(tagCodes(tag)));
}

// Volume in ml, with its tag (PRE, CAL...) when there is one. The tag is redrawn only if redrawTag, or if it follows a unit that moves. PHASE_TAG_GRAMS: no tag, the unit
// is "g" (the weight in the cup); it is another look of the field, so a change between ml and g draws the whole field again.
void drawVolume(uint16_t value, TextSize size, PhaseTag tag, bool redrawTag, uint8_t progress) {
  const bool weight = (tag == PHASE_TAG_WEIGHT);
  const bool grams = (tag == PHASE_TAG_GRAMS) || weight;
  const bool percent = (tag == PHASE_TAG_BATTERY);
  const bool mlTenths = (tag == PHASE_TAG_TENTHS) || (tag == PHASE_TAG_PREINFUSION_TENTHS);
  const bool inTenths = weight || mlTenths;
  const bool hasTag = (tag != PHASE_TAG_NONE) && !grams && !percent && (tag != PHASE_TAG_TENTHS);

  // PRE while the water runs follows the "ml" (their right edges are aligned): it is always over the unit, never over a digit, so it is
  // erased, moved and drawn with the unit, and left alone as long as the unit does not move.
  const bool tagFollowsUnit = (tag == PHASE_TAG_PREINFUSION_TENTHS);

  // Any other tag has a fixed place. Already drawn, it is kept when only the number changes: the zone of the number stops where the
  // tag starts.
  const bool keepTag = hasTag && !tagFollowsUnit && !redrawTag;
  int16_t zoneWidth = VOLUME_ZONE_WIDTH;
  if (keepTag) {
    zoneWidth = VOLUME_TAG_X - VOLUME_ZONE_X;
  }

  // Small because another row is being set: around the middle of the large digits. Not with the tag of a phase, which would be in the way
  // of the unit, nor for a value too long for large digits (below), which keeps its baseline.
  const int16_t lift = (size == TEXT_SIZE_SMALL && !hasTag) ? VOLUME_SMALL_LIFT : 0;

  // A weight (and the ml of an extraction) is given in tenths, signed (an int16_t): the minus is the glyph ';', the point the glyph ':' (what follows it is drawn
  // in small digits, see drawNumber). From 100 the whole number is in small digits (large ones do not fit), from 1000 the
  // decimal goes.
  char text[8];
  bool decimal = false;
  if (inTenths) {
    const int16_t tenths = (int16_t)value;
    const uint16_t magnitude = (uint16_t)(tenths < 0 ? -tenths : tenths);
    char *out = text;
    if (tenths < 0) {
      *out++ = ';';
    }
    decimal = magnitude < 10000;
    itoa(decimal ? magnitude / 10 : (magnitude + 5) / 10, out, 10);
    if (decimal) {
      const uint8_t length = strlen(text);
      text[length] = ':';
      text[length + 1] = (char)('0' + magnitude % 10);
      text[length + 2] = 0;
    }
    if (magnitude >= 1000) {
      size = TEXT_SIZE_SMALL;
    }
  } else {
    itoa(value, text, 10);
  }

  bool moved;
  const int16_t xNumberEnd = drawNumber(volumeField, text, size, tag, hasTag && redrawTag,
                                        VOLUME_ZONE_X, VOLUME_ZONE_Y, zoneWidth, VOLUME_ZONE_HEIGHT,
                                        mlTenths ? VOLUME_TENTHS_X : VOLUME_X, VOLUME_BASELINE - lift, moved, decimal, progress);   // (the large digits are kept)

  if (moved && percent) {
    putText(FONT_UNIT, xNumberEnd + VOLUME_UNIT_DX, VOLUME_UNIT_BASELINE - lift, COLOR_TEXT, F("8"));   // FontUnit code: %
  } else if (moved && grams) {
    putText(FONT_UNIT, xNumberEnd + VOLUME_UNIT_DX, VOLUME_GRAM_BASELINE - lift, COLOR_TEXT, F("7"));   // FontUnit code: g
  } else if (moved) {
    // The "ml" (small or large digits) can reach under the tag, in a part of the field that the zone
    // above does not cover: erased too, below the tag.
    if (keepTag) {
      eraseZone(VOLUME_TAG_X, VOLUME_TAG_BASELINE + 1,
                   VOLUME_ZONE_X + VOLUME_ZONE_WIDTH - VOLUME_TAG_X,
                   VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT - (VOLUME_TAG_BASELINE + 1));
    }

    putText(FONT_UNIT, xNumberEnd + (mlTenths ? VOLUME_TENTHS_UNIT_DX : VOLUME_UNIT_DX), VOLUME_UNIT_BASELINE - lift, COLOR_TEXT, F("21"));
  }

  if (tagFollowsUnit) {
    if (moved) {   // (a field drawn whole counts as moved)
      drawTag(tag, xNumberEnd + VOLUME_TENTHS_UNIT_DX + VOLUME_TAG_UNIT_DX, VOLUME_TAG_BASELINE);
    }
  } else if (hasTag && redrawTag) {
    drawTag(tag, VOLUME_TAG_X, VOLUME_TAG_BASELINE);
  }
}

// ----- The layout of a utility -----

void drawUtilityTag(PhaseTag tag, bool visible) {
  if (visible) {
    const int16_t width = widthOf(FONT_TAG, tagCodes(tag));
    drawTag(tag, (UTILITY_NUMBER_X + UTILITY_COUNTER_END - width + 1) / 2, UTILITY_TAG_BASELINE);
  } else {
    eraseZone(UTILITY_ZONE_X, UTILITY_TAG_ZONE_Y, UTILITY_ZONE_WIDTH, UTILITY_TAG_ZONE_HEIGHT);
  }
}

// The number of the first row, then its tag when the row is drawn whole. Rows of their own: the number never touches the tag. Returns where
// what follows the number goes.
static int16_t drawCounter(const char *number, PhaseTag tag, bool redrawTag, uint8_t progress, bool &moved) {
  const bool repaint = volumeField.repaint;   // (a frame of a fade over the last one: nothing is erased)
  const int16_t xEnd = drawNumber(volumeField, number, TEXT_SIZE_LARGE, tag, redrawTag,
                                  UTILITY_ZONE_X, UTILITY_COUNTER_ZONE_Y, UTILITY_ZONE_WIDTH, UTILITY_ZONE_HEIGHT,
                                  UTILITY_NUMBER_X, UTILITY_COUNTER_BASELINE, moved, false, progress);
  if (redrawTag && !repaint) {
    drawUtilityTag(tag, false);
  }
  if (redrawTag && tag != PHASE_TAG_STEPS && tag != PHASE_TAG_NONE) {
    drawUtilityTag(tag, true);
  }
  return xEnd;
}

// Only the first digit changes from one step to the next: the slash and the count are drawn with the whole field.
void drawSteps(uint8_t step, uint8_t count, PhaseTag tag, bool redrawTag) {
  const char number[2] = {(char)('0' + step % 10), 0};
  const char total[2] = {(char)('0' + count % 10), 0};
  bool moved;
  int16_t x = drawCounter(number, tag, redrawTag, DISPLAY_ROLL_DONE, moved);
  if (moved) {
    x += UTILITY_SLASH_DX;
    putText(FONT_LARGE, x, UTILITY_SLASH_BASELINE, COLOR_TEXT, F("<"));   // FontLarge code: the slash
    x += widthOf(FONT_LARGE, "<") + UTILITY_SLASH_DX;
    // In the middle of its cell, as the digits of drawNumber()
    putText(FONT_LARGE, x + (DIGIT_CELL_LARGE - widthOf(FONT_LARGE, total)) / 2, UTILITY_COUNTER_BASELINE, COLOR_TEXT,
            reinterpret_cast<Text>(total));
  }
}

// Whole ml: with a decimal, large digits and their unit would not fit in the round screen
void drawUtilityWater(uint16_t ml, PhaseTag tag, bool redrawTag, uint8_t progress) {
  char number[6];
  itoa(ml, number, 10);
  bool moved;
  const int16_t xEnd = drawCounter(number, tag, redrawTag, progress, moved);
  if (moved && ml < 1000) {   // (four digits leave no room for the unit before the ring)
    putText(FONT_UNIT, xEnd + VOLUME_UNIT_DX, UTILITY_ML_BASELINE, COLOR_TEXT, F("21"));
  }
}

void drawUtilityTime(uint16_t seconds, uint8_t progress) {
  char number[6];
  itoa(seconds, number, 10);
  bool moved;
  const int16_t xEnd = drawNumber(durationField, number, TEXT_SIZE_LARGE, PHASE_TAG_NONE, false,
                                  UTILITY_ZONE_X, UTILITY_TIME_ZONE_Y, UTILITY_ZONE_WIDTH, UTILITY_ZONE_HEIGHT,
                                  UTILITY_NUMBER_X, UTILITY_TIME_BASELINE, moved, false, progress);
  if (moved) {
    putText(FONT_UNIT, xEnd + DURATION_UNIT_DX, UTILITY_TIME_BASELINE, COLOR_TEXT, F("3"));
  }
}

// "Off" and "Auto" are words, not numbers: drawn with putText() (one opaque block, the rectangle of the word), at the size of the small
// digits and on the baseline of the number. "Auto" (86 px) is wider than the room left of the tag, but its letters stay under the tag
// (they are lower than the large digits), where the "ml" goes too.
void drawPreinfusionSetting(uint16_t value, bool redrawTag) {
  if (value != 0 && value != PREINFUSION_AUTO) {
    drawVolume(value, TEXT_SIZE_LARGE, PHASE_TAG_PREINFUSION, redrawTag);
    return;
  }

  // A frame of a fade over the last one (repaintField): the word covers what it replaces, nothing is erased (it would blink)
  const bool repaint = volumeField.repaint;
  volumeField.repaint = false;
  if (!repaint) {
    // The number (or the other word) and its "ml" go: up to the tag, and under it (as in drawVolume)
    eraseZone(VOLUME_ZONE_X, VOLUME_ZONE_Y, redrawTag ? VOLUME_ZONE_WIDTH : VOLUME_TAG_X - VOLUME_ZONE_X, VOLUME_ZONE_HEIGHT);
    if (!redrawTag) {
      eraseZone(VOLUME_TAG_X, VOLUME_TAG_BASELINE + 1,
                VOLUME_ZONE_X + VOLUME_ZONE_WIDTH - VOLUME_TAG_X,
                VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT - (VOLUME_TAG_BASELINE + 1));
    }
  }
  volumeField.valid = false;   // the next number is drawn whole, its zone erased first

  putText(FONT_WORD, VOLUME_X, VOLUME_BASELINE, COLOR_TEXT, value == 0 ? F("011") : F("2345"));   // FontWord codes: O f f, A u t o

  if (redrawTag) {
    drawTag(PHASE_TAG_PREINFUSION, VOLUME_TAG_X, VOLUME_TAG_BASELINE);
  }
}

// The characters of FontName are the ASCII ones from '0' to 'z', the space is '@', the slash ':' (see tools/display/generate_fonts.py); anything
// else is dropped
static void nameCodes(const char *name, char *codes, uint8_t size) {
  uint8_t n = 0;
  for (const char *c = name; *c && n + 1 < size; c++) {
    if (*c == ' ') {
      codes[n++] = '@';
    } else if (*c == '/') {
      codes[n++] = ':';
    } else if ((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z')) {
      codes[n++] = *c;
    }
  }
  codes[n] = '\0';
}

int16_t profileNameWidth(const char *name) {
  char codes[12];
  nameCodes(name, codes, sizeof(codes));
  return widthOf(FONT_NAME, codes);
}

void drawDropNumber(uint8_t percent, int16_t dx, int16_t dy) {
  char codes[4];
  if (percent >= 100) {
    strcpy(codes, ":;;");   // FontDrop codes: the smaller 1, 0, 0
  } else {
    itoa(percent, codes, 10);
  }
  putText(FONT_DROP, DROP_NUMBER_X + dx - widthOf(FONT_DROP, codes) / 2, (percent >= 100 ? DROP_100_BASELINE : DROP_NUMBER_BASELINE) + dy,
          COLOR_ICON, reinterpret_cast<Text>(codes));
}

// "PROFILE" in the letters of the tags (FontTag codes: P R O F I L E), centred by its advances
void drawProfileTitle() {
  static const char codes[] = "01>7582";
  putText(FONT_TAG, 120 - widthOf(FONT_TAG, codes) / 2, PROFILE_TITLE_BASELINE, COLOR_TAG, reinterpret_cast<Text>(codes));
}

// A text centred on the screen in place of the one its zone holds. Only what is AROUND the rectangle of the new one is erased, the text
// itself is an opaque block: no blank moment. A text without ink leaves the zone empty.
struct TextZone {
  int16_t x, y, width, height;
};
static void replaceText(const GFXfont *font, int16_t baseline, uint16_t color, const char *codes, const TextZone &zone) {
  const int16_t x = 120 - widthOf(font, codes) / 2;
  // (on the board putText() reads its text with pgm_read_byte(), which reads the RAM as well on the R4)
  const Text text = reinterpret_cast<Text>(codes);

  int16_t left, top, right, bottom;
  if (!textBox(font, x, baseline, text, left, top, right, bottom)) {
    screen().fillRect(zone.x, zone.y, zone.width, zone.height, COLOR_BG);
    return;
  }

  const int16_t zoneRight = zone.x + zone.width;
  const int16_t zoneBottom = zone.y + zone.height;
  screen().fillRect(zone.x, zone.y, zone.width, top - zone.y, COLOR_BG);
  screen().fillRect(zone.x, bottom, zone.width, zoneBottom - bottom, COLOR_BG);
  screen().fillRect(zone.x, top, left - zone.x, bottom - top, COLOR_BG);
  screen().fillRect(right, top, zoneRight - right, bottom - top, COLOR_BG);
  putText(font, x, baseline, color, text);
}

// erase: another name replaces the one on the screen, even when the profiles scroll fast.
void drawProfileName(const char *name, bool erase) {
  char codes[12];
  nameCodes(name, codes, sizeof(codes));
  const int16_t width = widthOf(FONT_NAME, codes);
  if (width > PROFILE_NAME_MAX_WIDTH) {
    codes[0] = '\0';   // too wide: no name
  }

  if (erase) {
    static const TextZone ZONE = {PROFILE_NAME_ZONE_X, PROFILE_NAME_ZONE_Y, PROFILE_NAME_ZONE_WIDTH, PROFILE_NAME_ZONE_HEIGHT};
    replaceText(FONT_NAME, PROFILE_NAME_BASELINE, COLOR_TEXT, codes, ZONE);
  } else {
    putText(FONT_NAME, 120 - width / 2, PROFILE_NAME_BASELINE, COLOR_TEXT, reinterpret_cast<Text>(codes));
  }
}

void drawScaleWord(ScaleWord word, bool visible) {
  if (word == WORD_NONE) {
    return;
  }
  char codes[16];
  nameCodes(word == WORD_SLOW ? "Slow" : word == WORD_NORMAL ? "Normal" : word == WORD_FAST ? "Fast" : "Low  pressure", codes, sizeof(codes));   // (two spaces: the one of this font is thin)
  const Text text = reinterpret_cast<Text>(codes);

  const bool slow = word == WORD_SLOW || word == WORD_SLOW_LOW_PRESSURE;
  const int16_t x = slow ? SCALE_SLOW_X : word == WORD_FAST ? SCALE_FAST_X : 120 - widthOf(FONT_TOP_NAME, codes) / 2;
  const int16_t baseline = slow ? SCALE_SLOW_BASELINE : word == WORD_FAST ? SCALE_FAST_BASELINE : SCALE_NORMAL_BASELINE;
  if (visible) {
    putText(FONT_TOP_NAME, x, baseline, COLOR_TAG, text);
    return;
  }
  int16_t left, top, right, bottom;
  if (textBox(FONT_TOP_NAME, x, baseline, text, left, top, right, bottom)) {
    screen().fillRect(left, top, right - left, bottom - top, COLOR_BG);
  }
}

// The two lines over a past coffee and the name of the profile in use replace each other
void drawTopName(const char *name, bool erase, bool alert) {
  static const TextZone ZONE = {TOP_ZONE_X, TOP_ZONE_Y, TOP_ZONE_WIDTH, UNDER_NAME_Y - TOP_ZONE_Y};
  const uint16_t color = alert ? COLOR_TAG : mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL);
  char codes[12];
  nameCodes(name, codes, sizeof(codes));

  if (erase) {
    replaceText(FONT_TOP_NAME, TOP_NAME_BASELINE, color, codes, ZONE);
  } else {
    putText(FONT_TOP_NAME, 120 - widthOf(FONT_TOP_NAME, codes) / 2, TOP_NAME_BASELINE, color, reinterpret_cast<Text>(codes));
  }
}

void drawPastCoffeeLines(uint8_t number, const char *profile) {
  static const TextZone NUMBER_ZONE = {TOP_ZONE_X, TOP_ZONE_Y, TOP_ZONE_WIDTH, PAST_PROFILE_ZONE_Y - TOP_ZONE_Y};
  static const TextZone PROFILE_ZONE = {PAST_PROFILE_ZONE_X, PAST_PROFILE_ZONE_Y, PAST_PROFILE_ZONE_WIDTH, PAST_PROFILE_ZONE_HEIGHT};
  const uint16_t color = mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL);
  char codes[12] = ";";   // the '#' of FontTopName

  itoa(number, codes + 1, 10);
  replaceText(FONT_TOP_NAME, PAST_NUMBER_BASELINE, color, codes, NUMBER_ZONE);

  nameCodes(profile ? profile : "", codes, sizeof(codes));
  replaceText(FONT_TOP_NAME, PAST_PROFILE_BASELINE, color, codes, PROFILE_ZONE);
}

uint16_t mixColors(uint16_t from, uint16_t to, uint8_t amount) {
  uint16_t out = 0;
  const uint8_t shifts[3] = {11, 5, 0};
  const uint8_t masks[3] = {0x1F, 0x3F, 0x1F};
  for (uint8_t i = 0; i < 3; i++) {
    const int16_t start = (from >> shifts[i]) & masks[i], end = (to >> shifts[i]) & masks[i];
    out |= (uint16_t)(start + (end - start) * amount / 16) << shifts[i];
  }
  return out;
}

// A color between COLOR_BG and color: amount 0..16
static uint16_t towardColor(uint16_t color, uint8_t amount) {
  return mixColors(COLOR_BG, color, amount);
}

// A dot, anti-aliased: each pixel of its square gets the part of it inside the circle (4 x 4 points per pixel). The square (that of
// the larger dot, whatever the radius) is sent as ONE block: it replaces the previous dot without erasing it first.
static void drawDot(int16_t cx, int16_t cy, uint8_t radius, uint16_t color) {
  const int16_t r = PROFILE_DOT_RADIUS + 1;
  uint16_t line[2 * PROFILE_DOT_RADIUS + 3];
  screen().startWrite();
  screen().openWindow(cx - r, cy - r, 2 * r + 1, 2 * r + 1);
  for (int16_t y = -r; y <= r; y++) {
    for (int16_t x = -r; x <= r; x++) {
      uint8_t inside = 0;
      for (uint8_t sy = 0; sy < 4; sy++) {
        for (uint8_t sx = 0; sx < 4; sx++) {
          // the points at the quarters of the pixel, in eighths of a pixel from the centre of the dot
          const int16_t px = 8 * x - 3 + 2 * sx, py = 8 * y - 3 + 2 * sy;
          inside += (px * px + py * py <= 64 * radius * radius) ? 1 : 0;
        }
      }
      line[x + r] = towardColor(color, inside);
    }
    screen().pushPixels(line, 2 * r + 1);
  }
  screen().endWrite();
}

void drawProfileDots(uint8_t index, uint8_t count) {
  for (uint8_t k = 0; k < count; k++) {
    const int16_t x = profileDotX(k, count);
    const bool chosen = k == index;
    drawDot(x, PROFILE_DOTS_Y, chosen ? PROFILE_DOT_RADIUS : PROFILE_DOT_RADIUS - 1,
            chosen ? COLOR_TAG : towardColor(COLOR_TEXT, 4));
  }
}

// The number of the profile under the chosen dot. progress under 255: a frame of the horizontal roll, the previous number leaving on
// one side and the new one coming in on the other (direction 1: they move to the left, as a turn forward); x is where the window is.
void drawProfileNumber(int16_t x, uint8_t number, uint8_t previous, int8_t direction, uint8_t progress) {
  const int16_t left = x - PROFILE_NUMBER_WINDOW / 2;
  const int16_t rowLeft = 120 - PROFILE_NUMBER_ROW_HALF;
  // What is beside the window is erased (it moves with the dot), the window itself is one opaque block
  screen().fillRect(rowLeft, PROFILE_NUMBER_ZONE_Y, left - rowLeft, PROFILE_NUMBER_ZONE_HEIGHT, COLOR_BG);
  screen().fillRect(left + PROFILE_NUMBER_WINDOW, PROFILE_NUMBER_ZONE_Y,
               120 + PROFILE_NUMBER_ROW_HALF - left - PROFILE_NUMBER_WINDOW, PROFILE_NUMBER_ZONE_HEIGHT, COLOR_BG);
  const int16_t shift = (int16_t)((int32_t)PROFILE_NUMBER_TRAVEL * progress / 255);
  drawRolledDigits(left, PROFILE_NUMBER_ZONE_Y, PROFILE_NUMBER_WINDOW, PROFILE_NUMBER_ZONE_HEIGHT, PROFILE_NUMBER_BASELINE,
                   previous, (int16_t)(-direction * shift), number, (int16_t)(direction * (PROFILE_NUMBER_TRAVEL - shift)),
                   PROFILE_NUMBER_TRAVEL, COLOR_TAG);
}

// The flow limit: tenths of ml/s, "2:5 ml/s" (the decimal point is the glyph ':' of FontSmall, as in drawTemperature), in the volume
// field with the tag LIMIT. The tag is drawn only if redrawTag; the number is drawn again only when it changed (drawNumber).
static void drawLimit(const char *text, Text unit, bool redrawTag);

void drawFlowLimit(uint16_t tenths, bool redrawTag) {
  char text[6];
  itoa(tenths / 10, text, 10);
  const uint8_t length = strlen(text);
  text[length] = ':';
  text[length + 1] = (char)('0' + (tenths % 10));
  text[length + 2] = 0;
  drawLimit(text, F("2163"), redrawTag);   // m l / s
}

// The pressure the main extraction holds (asked by the user 2026-12-24): whole bar, "6 bar", in the same place and with the same tag
// LIMIT as the flow limit; the unit tells them apart.
void drawPressureLimit(uint16_t bar, bool redrawTag) {
  char text[6];
  itoa(bar, text, 10);
  drawLimit(text, F("9:;"), redrawTag);    // b a r
}

static void drawLimit(const char *text, Text unit, bool redrawTag) {
  const bool keepTag = !redrawTag;
  int16_t zoneWidth = VOLUME_ZONE_WIDTH;
  if (keepTag) {
    zoneWidth = VOLUME_TAG_X - VOLUME_ZONE_X;
  }
  bool moved;
  const int16_t xNumberEnd = drawNumber(volumeField, text, TEXT_SIZE_SMALL, PHASE_TAG_LIMIT, redrawTag,
                                        VOLUME_ZONE_X, VOLUME_ZONE_Y, zoneWidth, VOLUME_ZONE_HEIGHT,
                                        VOLUME_X, VOLUME_BASELINE, moved);
  if (moved) {
    if (keepTag) {
      eraseZone(VOLUME_TAG_X, VOLUME_TAG_BASELINE + 1,
                   VOLUME_ZONE_X + VOLUME_ZONE_WIDTH - VOLUME_TAG_X,
                   VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT - (VOLUME_TAG_BASELINE + 1));
    }
    putText(FONT_UNIT, xNumberEnd + VOLUME_UNIT_DX, VOLUME_UNIT_BASELINE, COLOR_TEXT, unit);
  }
  if (redrawTag) {
    drawTag(PHASE_TAG_LIMIT, VOLUME_TAG_X, VOLUME_TAG_BASELINE);
  }
}

// Left edge of the tag of the duration field
static int16_t durationTagX(PhaseTag tag) {
  return tag == PHASE_TAG_WARM ? DURATION_WARM_TAG_X : DURATION_TAG_X;
}

// Duration in seconds, with its tag (WAIT, FLUSH) when there is one.
void drawDuration(uint16_t value, TextSize size, PhaseTag tag, bool redrawTag, uint8_t progress) {
  const int16_t tagX = durationTagX(tag);
  // Two large digits would run into the tag (the flush goes up to 10 s): small ones, as for the three digits of a long value
  if (value > (tag != PHASE_TAG_NONE ? 9 : 99)) {
    size = TEXT_SIZE_SMALL;
  }
  const int16_t drop = (size == TEXT_SIZE_LARGE) ? DURATION_LARGE_DROP : 0;

  // The tag already drawn is kept when only the number changes: the zone of the number stops where the
  // tag starts. But a third digit is a block that covers the left of the tag (TIME alone has such a number, which does not change under it).
  redrawTag = redrawTag || value > 99;
  const bool keepTag = (tag != PHASE_TAG_NONE) && !redrawTag;
  int16_t zoneWidth = DURATION_ZONE_WIDTH;
  if (keepTag) {
    zoneWidth = tagX - DURATION_ZONE_X;
  }

  char text[6];
  itoa(value, text, 10);

  bool moved;
  const int16_t xNumberEnd = drawNumber(durationField, text, size, tag, tag != PHASE_TAG_NONE && redrawTag,
                                        DURATION_ZONE_X, DURATION_ZONE_Y, zoneWidth, DURATION_ZONE_HEIGHT,
                                        DURATION_X, DURATION_BASELINE + drop, moved, false, progress);

  if (moved) {
    // The "s" (or the old one) can be under the tag, in a part of the field that the zone above does not cover: with large digits, and with
    // small ones too (the "s" of a number of two digits reaches x 165, the tag starts at x 158)
    if (keepTag) {
      eraseZone(tagX, DURATION_TAG_BASELINE + 1,
                   DURATION_ZONE_X + DURATION_ZONE_WIDTH - tagX,
                   DURATION_ZONE_Y + DURATION_ZONE_HEIGHT - (DURATION_TAG_BASELINE + 1));
    }

    putText(FONT_UNIT, xNumberEnd + DURATION_UNIT_DX, DURATION_UNIT_BASELINE + drop, COLOR_TEXT, F("3"));
  }

  if (tag != PHASE_TAG_NONE && redrawTag) {
    drawTag(tag, tagX, DURATION_TAG_BASELINE);
  }
}

// Only the tag (used for the blinking of FLUSH).
void drawPhaseTag(PhaseTag tag, bool visible) {
  const int16_t tagX = durationTagX(tag);
  if (visible) {
    drawTag(tag, tagX, DURATION_TAG_BASELINE);
  } else {
    // Only the rows of the letters: the number and its unit are not touched
    eraseZone(tagX, DURATION_TAG_BASELINE - DURATION_TAG_HEIGHT,
                 DURATION_ZONE_X + DURATION_ZONE_WIDTH - tagX, DURATION_TAG_HEIGHT);
  }
}

// The small dot next to the temperature that shows the heater is on (it blinks with the heater). steaming: the place of the steaming screen.
void drawHeaterIndicator(bool visible, bool steaming) {
  // Glyph '5' of FontUnit, centered on the cursor: drawn in the background color it erases the dot
  putText(FONT_UNIT, steaming ? STEAM_DOT_X : TEMPERATURE_DOT_X, steaming ? STEAM_DOT_Y : TEMPERATURE_DOT_Y,
          visible ? COLOR_TEXT : COLOR_BG, F("5"));
}

// ------------------------------------------------------------
// The pressure transducer: the row over the graph of an extraction and the pressure of the steaming screen (FontMini codes:
// '0'..'9', ':' point, ';' minus, '<' '=' '>' = b a r, '@' degree sign, 'A' strut)

static int16_t steamPressureLeft = 0, steamPressureRight = 0;

// The width of a text of FontMini (its advances)
static int16_t miniWidth(const char *codes) {
  int16_t width = 0;
  for (const char *c = codes; *c; c++) {
    width += pgm_read_byte(&glyphOf(FONT_MINI, *c)->xAdvance);
  }
  return width;
}

// The text of a pressure: the strut, the number and "bar" (a gap of MINI_UNIT_GAP: spaces of 1 px are not in the font, the unit is
// drawn by a second putText)
static void pressureNumber(float bar, bool valid, char *text) {
  text[0] = 'A';
  if (!valid) {
    strcpy(text + 1, ";;");
    return;
  }
  const float shown = bar < 0.0f ? 0.0f : bar;
  // Always the tenths (asked by the user 2026-12-11: also from 10 bar, where the safety and the OPV are); the transducer reads at most
  // about 12.9 bar, so "99.9" is a bound that is never reached
  long tenths = (long)(shown * 10.0f + 0.5f);
  tenths = tenths > 999 ? 999 : tenths;
  itoa((int)(tenths / 10), text + 1, 10);
  const size_t length = strlen(text);
  text[length] = ':';
  text[length + 1] = (char)('0' + tenths % 10);
  text[length + 2] = 0;
}

// The right edge of the ink of a text of FontMini drawn from x (putText() paints up to there; it can be left or right of the advance):
// what follows is erased from there, so that no pixel of an older text stays between the ink and the advance
static int16_t miniInkRight(int16_t x, const char *codes) {
  int16_t right = x;
  for (const char *c = codes; *c; c++) {
    const GFXglyph *glyph = glyphOf(FONT_MINI, *c);
    const int16_t inkRight = x + (int8_t)pgm_read_byte(&glyph->xOffset) + pgm_read_byte(&glyph->width);
    right = inkRight > right ? inkRight : right;
    x += pgm_read_byte(&glyph->xAdvance);
  }
  return right;
}

// The text "9.2 bar": the number of pressureNumber(), a gap, then its unit, which has the strut too: the rectangle painted is the
// height of the row
static const char PRESSURE_UNIT[] = "A<=>";

// Where the unit starts when the number is drawn from x
static int16_t pressureUnitX(int16_t x, const char *number) {
  return x + miniWidth(number) + MINI_UNIT_GAP;
}

// The right edge of the ink of the whole text drawn from x
static int16_t pressureRight(int16_t x, const char *number) {
  return miniInkRight(pressureUnitX(x, number), PRESSURE_UNIT);
}

// Drawn over what is there, from left to right: the number, the gap (erased), the unit
static void putPressure(int16_t x, int16_t baseline, const char *number) {
  const int16_t numberInk = miniInkRight(x, number);
  const int16_t unitX = pressureUnitX(x, number);
  putText(FONT_MINI, x, baseline, COLOR_TEXT, reinterpret_cast<Text>(number));
  if (unitX > numberInk) {
    eraseZone(numberInk, baseline - MINI_ROW_TOP, unitX - numberInk, MINI_ROW_HEIGHT);
  }
  putText(FONT_MINI, unitX, baseline, COLOR_TEXT, reinterpret_cast<Text>(PRESSURE_UNIT));
}

// Everything under the name of the profile, whatever the top of the screen holds there
static void eraseTop() {
  eraseZone(UNDER_NAME_X, UNDER_NAME_Y, UNDER_NAME_WIDTH, UNDER_NAME_HEIGHT);
  // The graph, wider than that (the place may hold it)
  eraseZone(GRAPH_X, GRAPH_Y, UNDER_NAME_X - GRAPH_X, GRAPH_HEIGHT + GRAPH_DOT_REACH);
  eraseZone(UNDER_NAME_X + UNDER_NAME_WIDTH, GRAPH_Y, GRAPH_X + GRAPH_WIDTH - UNDER_NAME_X - UNDER_NAME_WIDTH,
            GRAPH_HEIGHT + GRAPH_DOT_REACH);
}

void drawTemperatureTop() {
  eraseTop();
  temperatureField.valid = false;   // the temperature is drawn again in full
  drawThermometer();
}

// The row over the graph of an extraction that runs. What the temperature shows, in whole degrees: the caller gives each tenth, the text is
// drawn when it changes
static const int16_t LIVE_NOTHING = -2, LIVE_FAULT = -1;
static int16_t liveDegrees = LIVE_NOTHING;
static int16_t livePressureEnd = LIVE_PRESSURE_X;   // where the text of the pressure ended: what is left of a longer one is erased

void eraseLiveRow() {
  eraseZone(LIVE_ZONE_X, LIVE_ZONE_Y, LIVE_ZONE_WIDTH, LIVE_ZONE_HEIGHT);
}

void drawLiveTop() {
  eraseTop();
  eraseZone(TOP_ZONE_X, TOP_ZONE_Y, TOP_ZONE_WIDTH, UNDER_NAME_Y - TOP_ZONE_Y);   // the name of the profile
  eraseLiveRow();
  livePressureEnd = LIVE_PRESSURE_X;
  liveDegrees = LIVE_NOTHING;
}

void drawLivePressure(float bar, bool valid) {
  char number[8];
  pressureNumber(bar, valid, number);
  const int16_t end = pressureRight(LIVE_PRESSURE_X, number);

  // Drawn over what is there, then what is left of a longer text is erased
  putPressure(LIVE_PRESSURE_X, LIVE_BASELINE, number);
  if (end < livePressureEnd) {
    eraseZone(end, LIVE_BASELINE - MINI_ROW_TOP, livePressureEnd - end, MINI_ROW_HEIGHT);
  }
  livePressureEnd = end;
}

void drawLiveTemperature(double celsius, bool error) {
  const int16_t degrees = error ? LIVE_FAULT : (int16_t)((celsius < 0.0 ? 0.0 : celsius) + 0.5);
  if (degrees == liveDegrees) {
    return;
  }
  liveDegrees = degrees;

  const uint16_t color = mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL);
  char number[7];
  int16_t end = LIVE_TEMPERATURE_X;
  eraseZone(LIVE_TEMPERATURE_X, LIVE_ZONE_Y, LIVE_ZONE_X + LIVE_ZONE_WIDTH - LIVE_TEMPERATURE_X, LIVE_ZONE_HEIGHT);
  if (error) {
    strcpy(number, ";;");   // (FontTopName has no minus)
    putText(FONT_MINI, end, LIVE_BASELINE, color, reinterpret_cast<Text>(number));
    end += miniWidth(number);
  } else {
    itoa(degrees, number, 10);
    putText(FONT_TOP_NAME, end, LIVE_BASELINE, color, reinterpret_cast<Text>(number));
    end += widthOf(FONT_TOP_NAME, number);
  }
  putText(FONT_MINI, end + LIVE_DEGREE_DX, LIVE_BASELINE - LIVE_DEGREE_LIFT, color, F("@"));
  putText(FONT_TOP_NAME, end + LIVE_CELSIUS_DX, LIVE_BASELINE, color, F("C"));
}

void drawSteamPressure(float bar, bool valid) {
  const int16_t top = STEAM_PRESSURE_BASELINE - MINI_ROW_TOP;
  char number[8];
  pressureNumber(bar, valid, number);
  const int16_t width = pressureUnitX(0, number) + miniWidth(PRESSURE_UNIT);
  const int16_t left = 120 - width / 2;
  const int16_t right = pressureRight(left, number);   // the strut of the number is at left: the ink goes from left to there
  // the old text is erased where the new one does not paint (its rectangles: the number, then the gap and the unit)
  if (steamPressureRight > steamPressureLeft) {
    if (steamPressureLeft < left) eraseZone(steamPressureLeft, top, left - steamPressureLeft, MINI_ROW_HEIGHT);
    if (steamPressureRight > right) eraseZone(right, top, steamPressureRight - right, MINI_ROW_HEIGHT);
  }
  putPressure(left, STEAM_PRESSURE_BASELINE, number);
  steamPressureLeft = left;
  steamPressureRight = right;
}
