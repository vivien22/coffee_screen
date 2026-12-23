// Layout of the GC9A01 coffee screen (240 x 240): colors, sizes and POSITIONS of everything that is drawn
// Mockup: Interface_circulaire_minimaliste_92_C_38_ml_48s.png (1186 px circle -> 240 px screen)
// Everything but the welcome picture and the progress arc is at 88 % of the size it has on that mockup, around the middle of the screen
// (asked by the user 2026-12-05: more room between the content and the arc).
//
//   1. Colors (background, text, icons)
//   2. Sizes and positions of icons and texts (everything is here: the code contains no coordinates)
//   3. Icons: 4-bit opacity masks (16 levels), compressed (IconsData.h, included at the end), drawn with COLOR_ICON
#pragma once
#include <Arduino.h>

// ============================== 1. Colors ==============================
#define COLOR_BG                      0x1040 // mockup background (21,8,1)
#define COLOR_TEXT                    0xFFBC // cream (254,245,228)
#define COLOR_ICON                    0xFDAA // icon orange (about 255,182,82, asked as 255,180,80; was 0xFD07 (255,160,60), 0xFDCD pale (255,186,107)); edges are blended with COLOR_BG
#define COLOR_TAG                     COLOR_ICON // phase tag (PRE, WAIT): same orange as the icons

// ========================== 2. Positions ============================
// Icons: X, Y = top-left corner
#define ICON_THERMOMETER_X            60
#define ICON_THERMOMETER_Y            45
#define ICON_DROP_X                   47
#define ICON_DROP_Y                   102
// Inside the drop, the level of the tank (asked by the user 2026-12-23, look validated on a picture): the percentage (FontDrop, 13 px,
// 10 px for 100), or ICON_WATER, the inside of the drop less a gap of 2.7 px, the one inside the thermometer.
// The number is an opaque block: on the rows 20 to 29 of the icon, where the inside is 19 px wide or more, it never cuts the outline.
#define DROP_NUMBER_X                 (ICON_DROP_X + 15)
#define DROP_NUMBER_BASELINE          (ICON_DROP_Y + 30)
#define DROP_100_BASELINE             (ICON_DROP_Y + 29)
#define DROP_WATER_X                  (ICON_DROP_X + 7)
#define DROP_WATER_Y                  (ICON_DROP_Y + 10)
// The name of the profile in use, at the top of the main screen (asked by the user 2026-12-23): FontTopName, 12 px, centred. Its ink is on
// the rows 22 to 34 (31 without a tail), over everything that the temperature row, the pressure row or the graph draw or erase: it is drawn
// once with the screen, and again only after the lines of a past coffee, which take its place. The rows of an extraction
// are erased from the next row on (COMPACT_ZONE_Y): it cannot go lower.
// Its corners go a little further than the rest of the content: 102 px from the middle for "Const Flow", 10 px inside the ring.
#define TOP_NAME_BASELINE             32
#define TOP_NAME_LEVEL                9     // its color: 9/16 of the way from the background to the text (7/16 was a little too dark for the user)
// The place of the name and of the number of a past coffee (PAST_* below), erased around the one that comes. Down to COMPACT_ZONE_Y.
// Its upper corners are at 111 px from the middle: it cannot be wider without touching the ring.
#define TOP_ZONE_X                    80
#define TOP_ZONE_Y                    16
#define TOP_ZONE_WIDTH                80
// Progress arc (AUTO extraction): a ring along the edge of the round screen, drawn clockwise from 12 o'clock in ARC_SEGMENTS steps (Config.h).
// The content stays 12 px inside it: its farthest point is the end of the tags FLUSH / WARM, at 100 from the middle (test_arc).
// Two exceptions, asked by the user (2026-12-23): the graph of the result (GRAPH_* below) uses the width of the screen, up to GRAPH_RADIUS;
// the corners of the name of the profile (TOP_NAME_*) and of the number of a past coffee (PAST_NUMBER_*).
#define ARC_OUTER_RADIUS              120.0f   // the screen is 240 px wide: its edge is at 120
#define ARC_WIDTH                     8.0f    // the inner edge is at 112 from the middle
#define ARC_BRIGHTNESS_PERCENT        100     // the arc has the color of the icons (below 100 = darker)
#define ARC_TRACK_PERCENT             14      // the full circle shown faint under the arc while it grows (of the color of the icons; 0 = none)
#define ICON_CLOCK_X                  63   // between the axis of the thermometer and the one of the number
#define ICON_CLOCK_Y                  161
// The welcome picture of the start-up: in the middle of the screen
#define WELCOME_X                     ((240 - ICON_WELCOME_WIDTH) / 2)
#define WELCOME_Y                     ((240 - ICON_WELCOME_HEIGHT) / 2)

// For texts, Y is the baseline of the GFX font (_BASELINE).
// Zones (_ZONE_) are erased with COLOR_BG before each value update.

// ---------- Digits: width of the cell of a digit (small and large digits) ----------
// All the digits of a font have the cell of the widest one ("4"), so that a number and the unit after it only move
// when it gets one digit longer or shorter. The decimal point keeps its own width. No glyph goes beyond its cell.
#define DIGIT_CELL_SMALL              23
#define DIGIT_CELL_LARGE              34

// ---------- Temperature: "92 °C" (left-aligned, up to 3 digits) ----------
// The row is shifted to the left so that 199 stays inside the round screen.
#define TEMPERATURE_X                 90    // left edge of the number
#define TEMPERATURE_BASELINE          77    // baseline of the number: ink y 51 -> 77
// The number being set, in large digits, grows around the same middle (y 64, asked by the user 2026-12-23): ink y 43 -> 85. The degree
// sign and the "C" are centered on the thermometer: the same place for both.
#define TEMPERATURE_LARGE_BASELINE    85
#define TEMPERATURE_UNIT_BASELINE     74    // baseline of the "C"
#define TEMPERATURE_ERROR_BASELINE    71    // baseline of "ERR" (sensor fault): 26 px capitals, centered on the thermometer
#define TEMPERATURE_DEGREE_Y          61    // center of the degree sign
#define TEMPERATURE_ZONE_X            89    // zone erased before each update: x 89 -> 207
#define TEMPERATURE_ZONE_Y            43    // y 43 -> 85
#define TEMPERATURE_ZONE_WIDTH        118
#define TEMPERATURE_ZONE_HEIGHT       43
#define TEMPERATURE_DEGREE_DX         5     // offset of the degree center from the end of the number
#define TEMPERATURE_UNIT_DX           10    // offset of the "C" from the end of the number

// ---------- Steaming mode: the temperature alone, large digits, in the middle of the screen ----------
// The thermometer icon on the left, then "135 °C": 3 large digits (102 px) and the unit, centered with the icon.
#define STEAM_X                       70    // left edge of the number (left-aligned)
#define STEAM_BASELINE                140    // baseline of the number (41 px high: centered on the screen)
#define STEAM_UNIT_BASELINE           138    // baseline of the "C"
#define STEAM_DEGREE_Y                124    // center of the degree sign
#define STEAM_ZONE_X                  65    // zone erased before each update: x 65 -> 215 (the icon is not touched)
#define STEAM_ZONE_Y                  97    // y 97 -> 143
#define STEAM_ZONE_WIDTH              150
#define STEAM_ZONE_HEIGHT             46
#define STEAM_ICON_X                  39    // the thermometer icon, left of the number, centered on the screen
#define STEAM_ICON_Y                  102
#define STEAM_WISPS_X                 104   // the steam icon (volutes, 32 px wide), centered on the screen
#define STEAM_WISPS_Y                 58
#define STEAM_TAG_X                   90    // the text "STEAM" (59 px wide), centered on the screen
#define STEAM_TAG_BASELINE            175
#define COOLDOWN_TAG_X                65    // the text "COOLDOWN" in place of "STEAM", centered on the screen
#define STEAM_TAG_ZONE_X              32    // zone of the text, erased when STEAM becomes COOLDOWN: x 32 -> 208, y 160 -> 179
#define STEAM_TAG_ZONE_Y              160
#define STEAM_TAG_ZONE_WIDTH          176
#define STEAM_TAG_ZONE_HEIGHT         19
#define STEAM_ERROR_X                 67    // "ERR" (sensor fault), 40 px capitals, centered
#define STEAM_ERROR_BASELINE          139

// ---------- The pressure transducer: the top of the screen during an extraction, and a row of the steaming screen ----------
// During an extraction (the mockup validated by the user): two small rows in the font FontMini, "9.2 bar" with a gauge, then "92.4 C"
// with a small thermometer and its heater dot, in place of the thermometer and the temperature. The icons are on the vertical axis of
// the clock, the values start at the x of the duration. 8 empty rows under the name of
// the profile (asked by the user 2026-12-23). At rest the usual temperature row comes back.
#define COMPACT_ICON_AXIS             80    // the middle of the icons
#define COMPACT_VALUE_X               DURATION_X   // left edge of both values (the x of the duration)
#define COMPACT_GAUGE_Y               36    // top of the gauge (24 x 24)
#define COMPACT_PRESSURE_BASELINE     56
#define COMPACT_THERMOMETER_Y         67    // top of the small thermometer (15 x 25)
#define COMPACT_TEMPERATURE_BASELINE  87
#define COMPACT_DOT_X                 90    // the heater dot, right of the top of the small thermometer
#define COMPACT_DOT_Y                 70
#define COMPACT_UNIT_GAP              4     // between a number and its unit
#define COMPACT_DEGREE_DX             5     // the degree sign (centered on the cursor) after the number
#define COMPACT_CELSIUS_DX            10    // the C after the number
// The zone of both rows and their icons, erased when the layout changes (the big thermometer and the temperature zone are in it too).
// It starts under the name of the profile, which is never erased.
#define COMPACT_ZONE_X                55
#define COMPACT_ZONE_Y                35
#define COMPACT_ZONE_WIDTH            155
#define COMPACT_ZONE_HEIGHT           57
// The zone of each row (from the value to the right end): the left part of what changed is drawn over, the rest erased
#define COMPACT_ROW_TOP               17    // from the baseline to the top of the row (the strut glyph of FontMini)
#define COMPACT_ROW_HEIGHT            19
#define COMPACT_ROW_RIGHT             205

// ---------- The graph of the pressure, on the result screen, in place of the temperature row (asked by the user 2026-12-23) ----------
// As wide as the round screen allows (asked by the user 2026-12-23): x 18 -> 221, y 50 -> 85, cut by the circle of GRAPH_RADIUS around the
// middle of the screen: whole at the bottom, where the curve starts and ends near 0 bar; at the top row x 35 -> 204 is left of it. It is
// at the same place for a result and for a past coffee, whose two lines of text need the room above it. The bottom is 0 bar; the width is the whole extraction with its tail.
#define GRAPH_X                       18    // (240 - GRAPH_WIDTH) / 2
#define GRAPH_Y                       50
#define GRAPH_WIDTH                   204
#define GRAPH_RADIUS                  110   // the ring starts at 112: it is never touched
#define GRAPH_HEIGHT                  (GRAPH_MAX_BAR * GRAPH_PIXELS_PER_BAR)
#define GRAPH_MAX_BAR                 12    // a higher pressure is drawn at the top
#define GRAPH_PIXELS_PER_BAR          3
#define GRAPH_DOTTED_BAR              9     // the dotted line across the graph
#define GRAPH_DOTS_LEVEL              5     // its color: 5/16 of the way from the background to the text (30 % once in RGB565)
#define GRAPH_AREA_LEVEL              2     // the area under the setpoint: 2/16, the 13 % validated on the screen by the user 2026-12-22

// ---------- A past coffee: its number in the journal, then the profile it ran, over the graph (asked by the user 2026-12-23) ----------
// FontTopName, 12 px, centred, on two lines: the ink is on the rows 16 to 25, then 30 to 42. The number is so high that its corners are at
// 104 px from the middle: beyond the 100 px of the content, 8 px inside the ring.
#define PAST_NUMBER_BASELINE          26
#define PAST_PROFILE_BASELINE         40
// They replace the name of the profile in use: the number erases TOP_ZONE down to the line of the profile, which erases its own zone. Under
// COMPACT_ZONE_Y that line is erased with the rows of the top of the screen.
#define PAST_PROFILE_ZONE_X           70
#define PAST_PROFILE_ZONE_Y           28
#define PAST_PROFILE_ZONE_WIDTH       100
#define PAST_PROFILE_ZONE_HEIGHT      16

// The steaming screen: the pressure under STEAM, centered
#define STEAM_PRESSURE_BASELINE       198
#define STEAM_PRESSURE_ZONE_X         60
#define STEAM_PRESSURE_ZONE_WIDTH     120

// --------------------- Blinking dot for PID output ---------------------
#define TEMPERATURE_DOT_X       84
#define TEMPERATURE_DOT_Y       49
// The same dot in the steaming mode: at the same place relative to the thermometer icon. Its right edge may enter the zone of the
// steaming temperature by a column or two: it is drawn again after each drawing of that temperature.
#define STEAM_DOT_X             (STEAM_ICON_X + TEMPERATURE_DOT_X - ICON_THERMOMETER_X)
#define STEAM_DOT_Y             (STEAM_ICON_Y + TEMPERATURE_DOT_Y - ICON_THERMOMETER_Y)

// ---------- Volume: "38 ml" (left-aligned, up to 3 digits) ----------
#define VOLUME_X                      84    // left edge of the number
#define VOLUME_BASELINE               142   // baseline of the number
#define VOLUME_UNIT_BASELINE          141   // baseline of "ml"
// While another row is being set the volume is in small digits, around the middle of the large ones (y 121, the middle of the drop; asked by the
// user 2026-12-23): the number and its unit are higher by this much, ink y 108 -> 134
#define VOLUME_SMALL_LIFT             8
// baseline of "g" (the volume weighed by the scale): its tail goes 8 px under it, so it is 2 px higher than "ml" to stay in the zone
#define VOLUME_GRAM_BASELINE          139
#define VOLUME_ZONE_X                 81    // zone erased before each update: x 81 -> 240 (3 digits max, the drop is not touched)
#define VOLUME_ZONE_Y                 99    // y 99 -> 147 (the tail of the "g"; the duration zone starts at 149)
#define VOLUME_ZONE_WIDTH             159
#define VOLUME_ZONE_HEIGHT            49
#define VOLUME_UNIT_DX                4     // offset of "ml" from the end of the number
// "36.5 ml" (an extraction, its result) is the widest value: 2 px further left and its unit closer, so that "99.9 ml" ends within the 100 px of the content
#define VOLUME_TENTHS_X               82
#define VOLUME_TENTHS_UNIT_DX         1
// The profile screen (asked by the user 2026-12-06, variant B of the previews): a turn of the encoder to the right at rest replaces the whole screen
// (backlight fade) by "PROFILE" in orange, the short name of the profile in the middle and one dot per profile under it (the chosen one
// orange and larger). Everything centred on x = 120 and inside the radius 100 of the content.
#define PROFILE_TITLE_BASELINE        96
#define PROFILE_NAME_BASELINE         136
#define PROFILE_NAME_MAX_WIDTH        176   // a longer name is not drawn (test_text checks the names of the profiles)
#define PROFILE_NAME_ZONE_X           30    // erased when the name changes: the top of the slash (28 px) to its foot and the tails of g, p, y (10 px)
#define PROFILE_NAME_ZONE_Y           106
#define PROFILE_NAME_ZONE_WIDTH       180
#define PROFILE_NAME_ZONE_HEIGHT      42
#define PROFILE_DOTS_Y                160   // the centres of the dots
#define PROFILE_DOT_SPACING           16
#define PROFILE_DOT_RADIUS            4     // the chosen profile; the others PROFILE_DOT_RADIUS - 1, the text color at 25 %
// The number of the profile under the chosen dot, rolled sideways from the previous one when the profile changes
#define PROFILE_NUMBER_BASELINE       185
#define PROFILE_NUMBER_WINDOW         24    // the window of the roll (at most DIGIT_CELL_LARGE)
#define PROFILE_NUMBER_TRAVEL         16    // how far a digit goes before it is gone
#define PROFILE_NUMBER_ROW_HALF       68    // the row it moves along (8 profiles), each side of the middle
// The x of the dot of a profile
inline int16_t profileDotX(uint8_t index, uint8_t count) { return 120 + (int16_t)(2 * index - (count - 1)) * PROFILE_DOT_SPACING / 2; }
#define PROFILE_NUMBER_ZONE_Y         168
#define PROFILE_NUMBER_ZONE_HEIGHT    19
// "PRE" tag (pre-infusion volume): top right of the volume field, above the "ml". Fixed position,
// small or large digits (up to "50", pre-infusion maximum).
#define VOLUME_TAG_X                  158   // left edge of the tag
#define VOLUME_TAG_BASELINE           114   // baseline of the tag

// ---------- Duration: "48 s" (left-aligned, up to 3 digits) ----------
#define DURATION_X                    (ICON_CLOCK_X + 38)   // left edge of the number
#define DURATION_BASELINE             191   // baseline of the number
#define DURATION_UNIT_BASELINE        191   // baseline of the "s"
// Being set, in large digits, it grows around the same middle (y 178, asked by the user 2026-12-23): the number and its unit are lower by
// this much, ink y 157 -> 199. The "s" after two digits ("Time") ends at 101 px from the middle, 11 px inside the ring.
#define DURATION_LARGE_DROP           8
#define DURATION_ZONE_X               (DURATION_X - 1)   // zone erased before each update: from there to 240 (the clock is not touched)
#define DURATION_ZONE_Y               149   // y 149 -> 199 (from the top of the tag)
#define DURATION_ZONE_WIDTH           (240 - DURATION_ZONE_X)
#define DURATION_ZONE_HEIGHT          51
#define DURATION_UNIT_DX              1     // offset of the "s" from the end of the number
// Phase tag ("PRE", "WAIT", "FLUSH"): top right of the field, above the "s". Its position is fixed,
// small or large digits (countdown, or setting being edited): it does not move when the number
// changes width, and it clears "10s" in both sizes (a tag next to the small "10s" would overlap it,
// and "FLUSH" would not fit on the round screen there).
#define DURATION_TAG_X                (DURATION_X + 55)   // left edge of the tag
#define DURATION_TAG_BASELINE         163                 // baseline of the tag
#define DURATION_WARM_TAG_X           (DURATION_TAG_X - 6)  // "WARM" is wider than "FLUSH": it starts further left, to end at the same place
#define DURATION_TAG_HEIGHT           13                  // height of the letters of the tag (erased when the tag blinks)

// ============================ 3. Icons (compressed 4-bit opacity) ============================
// 0 = background, 1 = 1/3 of the icon color, 2 = 2/3, 3 = full color. The data (size of each icon, then a bit
// stream of runs, read by drawIcon() in Display.cpp) is generated from tools/display/icons_raw.h by
// ./tools/display/compress_icons.sh: edit the icons there, not here.
#include "IconsData.h"
