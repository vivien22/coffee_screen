/*
  DisplayText: the text engine of the display. Every text of the screen is drawn by putText(), and every number by drawNumber(): the
  glyphs of Fonts.h (masks of 4 bits per pixel, anti-aliased) blended with the background, sent as blocks that replace what was there.
  The brightness of the texts (setTextBrightness() in Display.h) dims them toward the background (the frames of a fade).

  Used by the files of the display only (Display.cpp, DisplayIcons.cpp, DisplayGraph.cpp): the rest of the firmware draws through Display.h.
*/

#pragma once
#include <Arduino.h>
#include "Display.h"
#include "Fonts.h"

// ---------- Fonts (Poppins Bold, anti-aliased: 16 levels of opacity, see Fonts.h) ----------
#define FONT_SMALL (&FontSmall)   // digits, small size
#define FONT_LARGE (&FontLarge)   // digits, large size
#define FONT_UNIT  (&FontUnit)    // units: C, ml/s, degree sign, heater dot, g, %, bar (codes '0'..';', see Fonts.h)
#define FONT_TAG   (&FontTag)     // phase tag: PRE, WAIT, mode letter (15 px capitals)
#define FONT_ERROR_SMALL (&FontErrorSmall)   // "ERR" of a probe fault (30 px capitals)
#define FONT_ERROR_LARGE (&FontErrorLarge)   // "ERR" of a probe fault in the steaming mode (45 px capitals)
#define FONT_WORD  (&FontWord)    // "Off" and "Auto" of the pre-infusion setting (size of the small digits, codes '0'..'5')
#define FONT_NAME  (&FontName)    // the short names of the profiles: 0-9 A-Z a-z at their ASCII codes, '@' = space
#define FONT_TOP_NAME (&FontTopName)   // the same codes and ';' = #, small: the name at the top of the main screen, the lines over a past coffee
#define FONT_DROP  (&FontDrop)    // the level of the tank inside the drop ("100" = ":;;")
#define FONT_MINI  (&FontMini)    // a pressure and the degree sign beside it (codes in Fonts.h)

// The text of putText(): a string of flash on the board (F("...")), a plain pointer in the tests on the PC
#ifdef ARDUINO_STUB
typedef const char *Text;
#else
typedef const __FlashStringHelper *Text;
#endif

// What a number field shows, to erase only what is needed (see drawNumber)
struct NumberField {
  int16_t xEnd;     // where the number ended: the unit follows
  int16_t baseline; // the same digits higher or lower are another look
  uint8_t size;     // TextSize of the digits
  uint8_t tag;      // PhaseTag shown next to it
  bool valid;       // false: the field is not known to show anything (start, or something else was drawn over it)
  bool repaint;     // the next drawing paints number, unit and tag over what is there, without erasing the zone first (repaintField)
  char text[8];     // the number of the last picture drawn as it is (the old number of a roll), see drawNumber
};

// A glyph of a font. All the fonts start at '0'.
inline const GFXglyph *glyphOf(const GFXfont *font, char c) {
  return &font->glyph[c - '0'];
}

// A text with a font, the cursor at x on the baseline, drawn on the background (see DisplayText.cpp)
// The rectangle putText() paints for this text (right and bottom excluded); false when it has no ink
bool textBox(const GFXfont *font, int16_t x, int16_t baseline, Text text, int16_t &left, int16_t &top, int16_t &right,
             int16_t &bottom);
// Two digits of FontMini in one opaque window, each moved sideways from its middle by its offset and fading as it goes away (gone at
// 'travel'): a frame of the horizontal roll of the number of a profile
void drawRolledDigits(int16_t left, int16_t top, uint8_t width, uint8_t height, int16_t baseline, uint8_t first, int16_t firstOffset,
                      uint8_t second, int16_t secondOffset, uint8_t travel, uint16_t color);
// The level of the tank inside the drop, %, centred; dx, dy: how far that drop is from the place of ICON_DROP. In Display.cpp.
void drawDropNumber(uint8_t percent, int16_t dx, int16_t dy);
void putText(const GFXfont *font, int16_t x, int16_t baseline, uint16_t color, Text text);

// A number in a field (see DisplayText.cpp): returns the x position after it, where the unit goes; moved: the unit must be drawn again
int16_t drawNumber(NumberField &field, const char *text, TextSize size, PhaseTag tag, bool force,
                   int16_t zoneX, int16_t zoneY, int16_t zoneWidth, int16_t zoneHeight,
                   int16_t x, int16_t baseline, bool &moved, bool threeLarge = false, uint8_t progress = DISPLAY_ROLL_DONE);

// COLOR_ICON blended with COLOR_BG, opacity 0 (background) to 15 (full color), computed by the compiler: nothing is calculated on the
// board (the icons, the progress arc). The colors are RGB565 (5 bits red, 6 green, 5 blue); each channel is
// background + (icon - background) * opacity / 15.
#define BLEND_CHANNEL(shift, mask, opacity) \
  ((int)((COLOR_BG >> (shift)) & (mask)) + \
   ((int)((COLOR_ICON >> (shift)) & (mask)) - (int)((COLOR_BG >> (shift)) & (mask))) * (opacity) / 15)
#define BLEND_COLOR(opacity) \
  ((uint16_t)((BLEND_CHANNEL(11, 0x1F, opacity) << 11) | (BLEND_CHANNEL(5, 0x3F, opacity) << 5) | BLEND_CHANNEL(0, 0x1F, opacity)))

// Erases a zone of a field (a rectangle of COLOR_BG) except where the progress arc may be (DisplayArc.cpp)
void eraseZone(int16_t x, int16_t y, int16_t width, int16_t height);

// A color between two: amount 0 (from) to 16 (to). In Display.cpp.
uint16_t mixColors(uint16_t from, uint16_t to, uint8_t amount);

// How much of a pixel is in a disc with a smooth edge, 0 to 16. Lengths in 1/8 px; squared: of the distance from its middle to the one of the
// pixel. In DisplayArc.cpp.
uint8_t discCoverage(int32_t squared, int16_t radius);

// A color moved toward COLOR_BG by the brightness of the texts (setTextBrightness; an icon at the brightness of a fade). At the full
// brightness the color comes back as it is. The brightness itself is private to DisplayText.cpp.
uint16_t dimColor(uint16_t color);
