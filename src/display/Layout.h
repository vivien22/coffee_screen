// Layout of the GC9A01 coffee screen (240 x 240): colors, sizes and POSITIONS of everything that is drawn
// Mockup: Interface_circulaire_minimaliste_92_C_38_ml_48s.png (1186 px circle -> 240 px screen)
//
//   1. Colors (background, text, icons)
//   2. Sizes and positions of icons and texts (everything is here: the code contains no coordinates)
//   3. Icons: 2-bit opacity masks, compressed (IconsData.h, included at the end), drawn with COLOR_ICON
#pragma once
#include <Arduino.h>

// ============================== 1. Colors ==============================
#define COLOR_BG                      0x1040 // mockup background (21,8,1)
#define COLOR_TEXT                    0xFFBC // cream (254,245,228)
#define COLOR_ICON                    0xFDCD // icon orange (255,186,107); edges are blended with COLOR_BG
#define COLOR_TAG                     COLOR_ICON // phase tag (PRE, WAIT): same orange as the icons

// ========================== 2. Positions ============================
// Icons: X, Y = top-left corner
#define ICON_THERMOMETER_X            49
#define ICON_THERMOMETER_Y            35
#define ICON_DROP_X                   34
#define ICON_DROP_Y                   99
// Mode letter in the drop (A = AUTO, M = MANUAL): 15 px capital in the tag font and color, centered in the drop by its own width
#define MODE_LETTER_DY                36    // from ICON_DROP_Y to its baseline (the letter sits in the middle of the round part of the drop)
#define MODE_LETTER_DX                1     // pixels to the right of the centered position
// Progress arc (AUTO extraction): a ring along the edge of the round screen, drawn clockwise from 12 o'clock in ARC_SEGMENTS steps (Config.h).
// Everything else of the screen is 4 px left of where it was before the arc (the arc is 5 px thick: it takes room on the right).
#define ARC_OUTER_RADIUS              120.0f   // the screen is 240 px wide: its edge is at 120
#define ARC_WIDTH                     5.0f    // the inner edge (115) is outside of everything else: the tag FLUSH reaches 112.9
#define ARC_BRIGHTNESS_PERCENT        80      // the arc is a little darker than the icons (100 = the color of the icons)
#define ICON_CLOCK_X                  52   // ink x 52 -> 90: compromise between the original place (x 61) and the axis of the thermometer (x 42)
#define ICON_CLOCK_Y                  167
// The welcome picture of the start-up: in the middle of the screen
#define WELCOME_X                     ((240 - ICON_WELCOME_WIDTH) / 2)
#define WELCOME_Y                     ((240 - ICON_WELCOME_HEIGHT) / 2)

// For texts, Y is the baseline of the GFX font (_BASELINE).
// Zones (_ZONE_) are erased with COLOR_BG before each value update.

// ---------- Digits: width of the cell of a digit (small and large digits) ----------
// All the digits of a font have the cell of the widest one ("4"), so that a number and the unit after it only move
// when it gets one digit longer or shorter. The decimal point keeps its own width. No glyph goes beyond its cell.
#define DIGIT_CELL_SMALL              26
#define DIGIT_CELL_LARGE              39

// ---------- Temperature: "92 °C" (left-aligned, up to 3 digits) ----------
// The row is shifted to the left so that 199 stays inside the round screen.
#define TEMPERATURE_X                 83    // left edge of the number
#define TEMPERATURE_BASELINE          71    // baseline of the number
#define TEMPERATURE_UNIT_BASELINE     68    // baseline of the "C"
#define TEMPERATURE_ERROR_BASELINE    64    // baseline of "ERR" (sensor fault): 30 px capitals, centered on the thermometer
#define TEMPERATURE_DEGREE_Y          53    // center of the degree sign
#define TEMPERATURE_ZONE_X            82    // zone erased before each update: x 82 -> 216
#define TEMPERATURE_ZONE_Y            22    // y 22 -> 74
#define TEMPERATURE_ZONE_WIDTH        134
#define TEMPERATURE_ZONE_HEIGHT       52
#define TEMPERATURE_DEGREE_DX         6     // offset of the degree center from the end of the number
#define TEMPERATURE_UNIT_DX           11    // offset of the "C" from the end of the number

// ---------- Steaming mode: the temperature alone, large digits, in the middle of the screen ----------
// The thermometer icon on the left, then "135 °C": 3 large digits (117 px) and the unit (33 px): 185 px wide with the icon, centered.
#define STEAM_X                       63    // left edge of the number (left-aligned)
#define STEAM_BASELINE                143    // baseline of the number (47 px high: centered on the screen)
#define STEAM_UNIT_BASELINE           140    // baseline of the "C"
#define STEAM_DEGREE_Y                125    // center of the degree sign
#define STEAM_ZONE_X                  58    // zone erased before each update: x 58 -> 228 (the icon, up to x 53, is not touched)
#define STEAM_ZONE_Y                  94    // y 94 -> 146
#define STEAM_ZONE_WIDTH              170
#define STEAM_ZONE_HEIGHT             52
#define STEAM_ICON_X                  28    // the thermometer icon, left of the number, centered on the screen
#define STEAM_ICON_Y                  99
#define STEAM_WISPS_X                 102   // the steam icon (volutes, 36 px wide), centered on the screen
#define STEAM_WISPS_Y                 50
#define STEAM_TAG_X                   86    // the text "STEAM" (69 px wide), centered on the screen
#define STEAM_TAG_BASELINE            183
#define COOLDOWN_TAG_X                57    // the text "COOLDOWN" (127 px wide) in place of "STEAM", centered on the screen
#define STEAM_TAG_ZONE_X              20    // zone of the text, erased when STEAM becomes COOLDOWN: x 20 -> 220, y 165 -> 187
#define STEAM_TAG_ZONE_Y              165
#define STEAM_TAG_ZONE_WIDTH          200
#define STEAM_TAG_ZONE_HEIGHT         22
#define STEAM_ERROR_X                 60    // "ERR" (sensor fault), 45 px capitals: 119 x 45 px, centered
#define STEAM_ERROR_BASELINE          142

// --------------------- Blinking dot for PID output ---------------------
#define TEMPERATURE_DOT_X       76
#define TEMPERATURE_DOT_Y       39
// The same dot in the steaming mode: at the same place relative to the thermometer icon. Its right edge (x 59) enters the zone of the
// steaming temperature (from x 58) by two columns: it is drawn again after each drawing of that temperature.
#define STEAM_DOT_X             (STEAM_ICON_X + TEMPERATURE_DOT_X - ICON_THERMOMETER_X)
#define STEAM_DOT_Y             (STEAM_ICON_Y + TEMPERATURE_DOT_Y - ICON_THERMOMETER_Y)

// ---------- Volume: "38 ml" (left-aligned, up to 3 digits) ----------
#define VOLUME_X                      76    // left edge of the number
#define VOLUME_BASELINE               145   // baseline of the number
#define VOLUME_UNIT_BASELINE          144   // baseline of "ml"
#define VOLUME_ZONE_X                 75    // zone erased before each update: x 75 -> 240 (3 digits max, the drop is not touched)
#define VOLUME_ZONE_Y                 96    // y 96 -> 148
#define VOLUME_ZONE_WIDTH             165
#define VOLUME_ZONE_HEIGHT            52
#define VOLUME_UNIT_DX                5     // offset of "ml" from the end of the number
// "PRE" tag (pre-infusion volume): top right of the volume field, above the "ml". Fixed position,
// small or large digits (up to "50", pre-infusion maximum).
#define VOLUME_TAG_X                  160   // left edge of the tag
#define VOLUME_TAG_BASELINE           113   // baseline of the tag

// ---------- Duration: "48 s" (left-aligned, up to 3 digits) ----------
#define DURATION_X                    (ICON_CLOCK_X + 43)   // left edge of the number
#define DURATION_BASELINE             201   // baseline of the number
#define DURATION_UNIT_BASELINE        201   // baseline of the "s"
#define DURATION_ZONE_X               (DURATION_X - 1)   // zone erased before each update: x 94 -> 240 (the clock, up to x 90, is not touched)
#define DURATION_ZONE_Y               152   // y 152 -> 204
#define DURATION_ZONE_WIDTH           (240 - DURATION_ZONE_X)
#define DURATION_ZONE_HEIGHT          52
#define DURATION_UNIT_DX              1     // offset of the "s" from the end of the number
// Phase tag ("PRE", "WAIT", "FLUSH"): top right of the field, above the "s". Its position is fixed,
// small or large digits (countdown, or setting being edited): it does not move when the number
// changes width, and it clears "10s" in both sizes (a tag next to the small "10s" would overlap it,
// and "FLUSH" would not fit on the round screen there).
#define DURATION_TAG_X                (DURATION_X + 63)   // left edge of the tag (one pixel left of what it was: FLUSH must stay inside the progress arc)
#define DURATION_TAG_BASELINE         169                 // baseline of the tag
#define DURATION_WARM_TAG_X           (DURATION_TAG_X - 7)  // "WARM" is 7 px wider than "FLUSH": it starts further left, to end at the same place
#define DURATION_TAG_HEIGHT           15                  // height of the letters of the tag (erased when the tag blinks)

// ============================ 3. Icons (compressed 2-bit opacity) ============================
// 0 = background, 1 = 1/3 of the icon color, 2 = 2/3, 3 = full color. The data (size of each icon, then a bit
// stream of runs, read by drawIcon() in Display.cpp) is generated from tools/icons_raw.h by
// ./tools/compress_icons.sh: edit the icons there, not here.
#include "IconsData.h"
