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
#define COLOR_ICON                    0xFD68 // icon orange (255,175,66: hue 35, saturation 75 %, chosen by the user on the screen with tools/display/color_picker 2026-12-24; was 0xFDAA (255,182,82), 0xFD07 (255,160,60), 0xFDCD pale (255,186,107)); edges are blended with COLOR_BG
#define COLOR_TAG                     COLOR_ICON // phase tag (PRE, WAIT): same orange as the icons

// ========================== 2. Positions ============================
// On the main screen the rows of values (icon, number, unit, tag, heater dot) are 5 px left of the mockup and 5 px lower, the name of the
// profile, the lines of a past coffee and the graph 5 px lower (validated by the user 2026-12-23). The other screens and the ring are not.
//
// Icons: X, Y = top-left corner
#define ICON_THERMOMETER_X            55
#define ICON_THERMOMETER_Y            50
#define ICON_DROP_X                   42
#define ICON_DROP_Y                   107
// Inside the drop, the level of the tank (asked by the user 2026-12-23, look validated on a picture): the percentage (FontDrop, 13 px,
// 10 px for 100), or ICON_WATER, the inside of the drop less a gap of 2.7 px, the one inside the thermometer.
// The number is an opaque block: on the rows 20 to 29 of the icon, where the inside is 19 px wide or more, it never cuts the outline.
#define DROP_NUMBER_X                 (ICON_DROP_X + 15)
#define DROP_NUMBER_BASELINE          (ICON_DROP_Y + 30)
#define DROP_100_BASELINE             (ICON_DROP_Y + 29)
#define DROP_WATER_X                  (ICON_DROP_X + 7)
#define DROP_WATER_Y                  (ICON_DROP_Y + 10)
// The name of the profile in use, at the top of the main screen (asked by the user 2026-12-23): FontTopName, 12 px, centred. Its ink is on
// the rows 27 to 39 (36 without a tail), over everything that the temperature row or the graph draw or erase: it is drawn
// once with the screen, and again only after what takes its place: the lines of a past coffee, or the row over the graph in live.
// What is under it is erased from the next row on (UNDER_NAME_Y): it cannot go lower.
#define TOP_NAME_BASELINE             37
#define TOP_NAME_LEVEL                9     // its color: 9/16 of the way from the background to the text (7/16 was a little too dark for the user)
// The place of the name and of the number of a past coffee (PAST_* below), erased around the one that comes. Down to UNDER_NAME_Y.
// Its upper corners are at 107 px from the middle, inside the ring.
#define TOP_ZONE_X                    80
#define TOP_ZONE_Y                    21
#define TOP_ZONE_WIDTH                80
// Progress arc (AUTO extraction): a ring along the edge of the round screen, drawn clockwise from 12 o'clock in ARC_SEGMENTS steps (Config.h).
#define ARC_OUTER_RADIUS              120.0f   // the screen is 240 px wide: its edge is at 120
#define ARC_WIDTH                     8.0f    // the inner edge is at 112 from the middle
// Everything else stays 8 px from it, without exception (decided by the user 2026-12-23): within this distance of the middle (test_text).
#define CONTENT_RADIUS                (ARC_OUTER_RADIUS - ARC_WIDTH - 8.0f)   // 104
#define ARC_BRIGHTNESS_PERCENT        100     // the arc has the color of the icons (below 100 = darker)
#define ARC_TRACK_PERCENT             14      // the full circle shown faint under the arc while it grows (of the color of the icons; 0 = none)
#define ICON_CLOCK_X                  58   // between the axis of the thermometer and the one of the number
#define ICON_CLOCK_Y                  166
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
#define TEMPERATURE_X                 85    // left edge of the number
#define TEMPERATURE_BASELINE          82    // baseline of the number: ink y 56 -> 82
// The number being set, in large digits, grows around the same middle (y 69, asked by the user 2026-12-23): ink y 48 -> 90. The degree
// sign and the "C" are centered on the thermometer: the same place for both.
#define TEMPERATURE_LARGE_BASELINE    90
#define TEMPERATURE_UNIT_BASELINE     79    // baseline of the "C"
#define TEMPERATURE_ERROR_BASELINE    76    // baseline of "ERR" (sensor fault): 26 px capitals, centered on the thermometer
#define TEMPERATURE_DEGREE_Y          66    // center of the degree sign
#define TEMPERATURE_ZONE_X            84    // zone erased before each update: x 84 -> 202
#define TEMPERATURE_ZONE_Y            48    // y 48 -> 90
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
#define STEAM_ERROR_X                 67    // "ERR" (sensor fault), 40 px capitals, centered
#define STEAM_ERROR_BASELINE          139

// ---------- Under the name of the profile: the temperature row or a graph (the pressure transducer) ----------
// The place erased when one replaces the other: the thermometer and the zone of the temperature are in it. A graph is wider
// (GRAPH_*). It starts under the name of the profile, which is never erased with it.
#define UNDER_NAME_X                  50
#define UNDER_NAME_Y                  40
#define UNDER_NAME_WIDTH              155
#define UNDER_NAME_HEIGHT             57

// ---------- A pressure in the font FontMini, "9.2 bar": over the graph in live, and on the steaming screen ----------
#define MINI_UNIT_GAP                 4     // between the number and its unit
#define MINI_ROW_TOP                  17    // from the baseline to the top of the row (the strut glyph of FontMini)
#define MINI_ROW_HEIGHT               19

// ---------- The graph of the pressure, of an extraction that runs or of a result, in place of the temperature row ----------
// (asked by the user 2026-12-23)
// As wide as the round screen allows (asked by the user 2026-12-23): x 28 -> 211, y 55 -> 90, cut by the circle of CONTENT_RADIUS around the
// middle of the screen: whole at the bottom, where the curve starts and ends near 0 bar; at the top row x 38 -> 201 is left of it. It is
// at the same place for a result and for a past coffee, whose two lines of text need the room above it. The bottom is 0 bar; the width is the whole extraction with its tail.
#define GRAPH_X                       28    // (240 - GRAPH_WIDTH) / 2
#define GRAPH_Y                       55
#define GRAPH_WIDTH                   184
#define GRAPH_HEIGHT                  (GRAPH_MAX_BAR * GRAPH_PIXELS_PER_BAR)
#define GRAPH_MAX_BAR                 12    // a higher pressure is drawn at the top
#define GRAPH_PIXELS_PER_BAR          3
#define GRAPH_DOTTED_BAR              9     // the dotted line across the graph
#define GRAPH_DOTS_LEVEL              5     // its color: 5/16 of the way from the background to the text (30 % once in RGB565)
#define GRAPH_AREA_LEVEL              2     // the area under the setpoint: 2/16, the 13 % validated on the screen by the user 2026-12-22
// How far the dot at the tip (GRAPH_DOT_SIZE) reaches from the pixel that holds its middle, its smooth edge included. Near 0 bar it goes as
// many rows under the graph, which nothing else uses: whoever erases the graph erases them too.
#define GRAPH_DOT_REACH               (GRAPH_DOT_SIZE > 0 ? GRAPH_DOT_SIZE / 2 + 1 : 0)

// ---------- The same graph while the extraction runs, in live, with one row of values over it (asked by the user 2026-12-26, variant C of the
// animations) ----------
// "9.2 bar" in FontMini, then "92 C" smaller and dim (the font and the colour of the name of the profile), in place of
// that name. Fixed left edges: a number that changes width moves its unit alone. The upper corners of the zone are cut by the circle of
// CONTENT_RADIUS, no ink goes there (test_compact).
#define LIVE_BASELINE                 47
#define LIVE_PRESSURE_X               67
#define LIVE_TEMPERATURE_X            144   // the widest pressure, "12.8 bar", ends at 139
#define LIVE_DEGREE_DX                4     // the degree sign (centered on the cursor) after the number
#define LIVE_DEGREE_LIFT              8     // its height over the baseline
#define LIVE_CELSIUS_DX               8     // the C after the number
#define LIVE_ZONE_X                   64    // erased when the row comes or goes: y 30 -> 49, x 64 -> 181 ("100 C")
#define LIVE_ZONE_Y                   30
#define LIVE_ZONE_WIDTH               118
#define LIVE_ZONE_HEIGHT              20

// ---------- A past coffee: its number in the journal, then the profile it ran, over the graph (asked by the user 2026-12-23) ----------
// FontTopName, 12 px, centred, on two lines: the ink is on the rows 21 to 30, then 35 to 47.
#define PAST_NUMBER_BASELINE          31
#define PAST_PROFILE_BASELINE         45
// They replace the name of the profile in use: the number erases TOP_ZONE down to the line of the profile, which erases its own zone. Under
// UNDER_NAME_Y that line is erased with what is under the name (eraseTop(), or the graph drawn over it).
#define PAST_PROFILE_ZONE_X           70
#define PAST_PROFILE_ZONE_Y           33
#define PAST_PROFILE_ZONE_WIDTH       100
#define PAST_PROFILE_ZONE_HEIGHT      16

// The pressure of the steaming screen and of its cooldown, under the temperature where the owner placed it: the ink is centered on x 120,
// y 168 (rows 160 to 176). The place stays empty without a transducer: that screen has no label.
#define STEAM_PRESSURE_BASELINE       176

// --------------------- Blinking dot for PID output ---------------------
#define TEMPERATURE_DOT_X       79
#define TEMPERATURE_DOT_Y       54
// The same dot in the steaming mode: at the same place relative to the thermometer icon. Its right edge may enter the zone of the
// steaming temperature by a column or two: it is drawn again after each drawing of that temperature.
#define STEAM_DOT_X             (STEAM_ICON_X + TEMPERATURE_DOT_X - ICON_THERMOMETER_X)
#define STEAM_DOT_Y             (STEAM_ICON_Y + TEMPERATURE_DOT_Y - ICON_THERMOMETER_Y)

// ---------- Volume: "38 ml" (left-aligned, up to 3 digits) ----------
#define VOLUME_X                      79    // left edge of the number
#define VOLUME_BASELINE               147   // baseline of the number
#define VOLUME_UNIT_BASELINE          146   // baseline of "ml"
// While another row is being set the volume is in small digits, around the middle of the large ones (y 126, the middle of the drop; asked by the
// user 2026-12-23): the number and its unit are higher by this much, ink y 113 -> 139
#define VOLUME_SMALL_LIFT             8
// baseline of "g" (the volume weighed by the scale): its tail goes 8 px under it, so it is 2 px higher than "ml" to stay in the zone
#define VOLUME_GRAM_BASELINE          144
#define VOLUME_ZONE_X                 76    // zone erased before each update: x 76 -> 235 (3 digits max, the drop is not touched)
#define VOLUME_ZONE_Y                 104    // y 104 -> 152 (the tail of the "g"; the duration zone starts at 154)
#define VOLUME_ZONE_WIDTH             159
#define VOLUME_ZONE_HEIGHT            49
#define VOLUME_UNIT_DX                4     // offset of "ml" from the end of the number
// "36.5 ml" (an extraction, its result) is the widest value: 2 px further left and its unit closer, so that "99.9 ml" stays at 96 px from the middle
#define VOLUME_TENTHS_X               77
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
// small or large digits (up to "50", pre-infusion maximum). So are the other tags of the field (CAL, LIMIT, WARM), all of the settings mode.
#define VOLUME_TAG_X                  153   // left edge of the tag
#define VOLUME_TAG_BASELINE           119   // baseline of the tag
// While the water of the pre-infusion runs ("12.3 ml"), PRE is not at VOLUME_TAG_X: its right edge is the one of the "l" of "ml", which it
// follows (asked by the user 2026-12-24). From the x of the "ml" to the x of the tag: 38 - 30, the last columns of the "l" and of the "E"
// counted from the x of their texts. The edge of a letter is its last column at half opacity or more: the "E" has one more column at 1/15,
// which the eye does not see. test_text measures both on the picture: a new font that moves one of them fails there.
#define VOLUME_TAG_UNIT_DX            8

// ---------- Duration: "48 s" (left-aligned, up to 3 digits) ----------
#define DURATION_X                    (ICON_CLOCK_X + 38)   // left edge of the number
#define DURATION_BASELINE             196   // baseline of the number
#define DURATION_UNIT_BASELINE        196   // baseline of the "s"
// Being set, in large digits, it grows around the same middle (y 183, asked by the user 2026-12-23): the number and its unit are lower by
// this much, ink y 162 -> 204. The "s" after two digits ("Time") ends at 102 px from the middle.
#define DURATION_LARGE_DROP           8
#define DURATION_ZONE_X               (DURATION_X - 1)   // zone erased before each update: from there to 240 (the clock is not touched)
#define DURATION_ZONE_Y               154   // y 154 -> 204 (from the top of the tag)
#define DURATION_ZONE_WIDTH           (240 - DURATION_ZONE_X)
#define DURATION_ZONE_HEIGHT          51
#define DURATION_UNIT_DX              1     // offset of the "s" from the end of the number
// Phase tag ("PRE", "WAIT", "FLUSH"): top right of the field, above the "s". Its position is fixed,
// small or large digits (countdown, or setting being edited): it does not move when the number
// changes width, and it clears "10s" in both sizes (a tag next to the small "10s" would overlap it,
// and "FLUSH" would not fit on the round screen there).
#define DURATION_TAG_X                (DURATION_X + 55)   // left edge of the tag
#define DURATION_TAG_BASELINE         168                 // baseline of the tag
#define DURATION_WARM_TAG_X           (DURATION_TAG_X - 6)  // "WARM" is wider than "FLUSH": it starts further left, to end at the same place
#define DURATION_TAG_HEIGHT           13                  // height of the letters of the tag (erased when the tag blinks)

// ---------- The main screen with a utility ("Clean") chosen: no temperature, two rows of large digits (the drawing chosen by the user
// 2026-12-28) ----------
// The counter of the steps, "3/5", over the time left, "46 s": the icons on the left, both numbers from UTILITY_NUMBER_X, the tag between the
// rows. The name of the profile keeps its place.
#define UTILITY_DROP_X                60
#define UTILITY_DROP_Y                60
#define UTILITY_CLOCK_X               58
#define UTILITY_CLOCK_Y               150
#define UTILITY_NUMBER_X              97
#define UTILITY_COUNTER_BASELINE      100   // ink y 59 -> 100
#define UTILITY_SLASH_BASELINE        90    // the slash of FontLarge, 33 px high, around the middle of the digits
#define UTILITY_SLASH_DX              3     // on each side of the slash
#define UTILITY_COUNTER_END           184   // the end of the counter, a digit on each side of the slash
#define UTILITY_ML_BASELINE           99    // the water of a flush, "38 ml", in place of the counter (none starts: a backstop)
#define UTILITY_TAG_BASELINE          130   // PUMP, WAIT, FLUSH: under the middle of the counter, whatever is over it
#define UTILITY_TIME_BASELINE         188   // the number and its "s": ink y 147 -> 188
#define UTILITY_ZONE_X                96    // zones erased before a row: from there to the ring (the icons are not touched)
#define UTILITY_ZONE_WIDTH            (240 - UTILITY_ZONE_X)
#define UTILITY_COUNTER_ZONE_Y        57    // y 57 -> 102
#define UTILITY_TIME_ZONE_Y           145   // y 145 -> 190
#define UTILITY_ZONE_HEIGHT           46
#define UTILITY_TAG_ZONE_Y            116   // y 116 -> 131: the foot of the "U" and of the "S" is a row under the baseline
#define UTILITY_TAG_ZONE_HEIGHT       16

// ---------- The scale of a coffee on the ring, with its result and in the recall: slow, normal, fast (proposal 5, chosen by the owner 2026-12-29) ----------
// The lower half of the ring in three equal parts, the slow one on the left, the part of this coffee lit, a dot at its flow (ProgressRing).
#define SCALE_DIM_PERCENT             28    // the two other parts, of the color of the icons: more than the faint circle, which has a lit arc over it
#define SCALE_RATE_MIN                10    // hundredths of g/s: the flows of its two ends. The limits of the rule, 1.0 and 1.9 (control/VerdictRule.h),
#define SCALE_RATE_MAX                280   // are then at the thirds: other limits need other ends
// Its word, FontTopName, 12 px, in the orange of the icons, beside the lit part. The one of the slow part is between the drop and the clock, long enough for
// "Low pressure"; the one of the fast part ends the row of the duration, where the tags are while something runs.
#define SCALE_SLOW_X                  28
#define SCALE_SLOW_BASELINE           162
#define SCALE_FAST_X                  183
#define SCALE_FAST_BASELINE           168
#define SCALE_NORMAL_BASELINE         213   // centred; lower, the ends of "Low pressure" would leave CONTENT_RADIUS

// ============================ 3. Icons (compressed 4-bit opacity) ============================
// 0 = background, 1 = 1/3 of the icon color, 2 = 2/3, 3 = full color. The data (size of each icon, then a bit
// stream of runs, read by drawIcon() in Display.cpp) is generated from tools/display/icons_raw.h by
// ./tools/display/compress_icons.sh: edit the icons there, not here.
#include "IconsData.h"
