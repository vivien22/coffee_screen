// The texts of the screen (units, phase tags, "ERR", the mode letter, the heater dot) drawn by putText() of Display.cpp, in the
// anti-aliased fonts of Fonts.h (16 levels of opacity): where the ink is, in which colors, that nothing goes out of the round screen,
// that the heater dot is erased completely. The strings of F() are in the "flash" of the stub (scrambled, only pgm_read_byte() reads
// them back, as on the board): a code that reads such a string with *p draws garbage and fails too (that was the white artifacts on
// the units and on the dot of the heater).
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/Display.h"
#include "src/user/display/DisplayText.h"   // mixColors()
#include "src/user/display/Layout.h"
#include "src/common/model/Profiles.h"   // the short names of the profiles (PROFILE_LIST)
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

// The rectangle of the pixels that are not the background, in a part of the screen (valid = false: there are none)
struct Ink {
  bool valid;
  int x0, y0, x1, y1;   // x1, y1: first column / row after the ink
  int count;
};

static Ink inkIn(int x0 = 0, int y0 = 0, int x1 = 240, int y1 = 240) {
  Ink ink = {false, 240, 240, 0, 0, 0};
  for (int y = y0; y < y1; y++) {
    for (int x = x0; x < x1; x++) {
      if (frameBuffer[y * 240 + x] == COLOR_BG) continue;
      ink.valid = true;
      ink.count++;
      if (x < ink.x0) ink.x0 = x;
      if (y < ink.y0) ink.y0 = y;
      if (x + 1 > ink.x1) ink.x1 = x + 1;
      if (y + 1 > ink.y1) ink.y1 = y + 1;
    }
  }
  return ink;
}

// Pixels of one color in the whole screen
static int count(uint16_t color) {
  int n = 0;
  for (int i = 0; i < 240 * 240; i++) n += frameBuffer[i] == color;
  return n;
}

// The 16 colors of a text of color fg, from the background (0) to the color (15): the formula of makePalette() in DisplayText.cpp
static uint16_t level(uint16_t fg, int level) {
  uint16_t color = 0;
  const int shifts[3] = {11, 5, 0}, masks[3] = {0x1F, 0x3F, 0x1F};
  for (int c = 0; c < 3; c++) {
    const int bg = (COLOR_BG >> shifts[c]) & masks[c], text = (fg >> shifts[c]) & masks[c];
    color |= (uint16_t)((bg + (text - bg) * level / 15) << shifts[c]);
  }
  return color;
}

// The first and the last column of the ink of a text in the row of the volume, among its pixels of 'opacity' / 15 or more of its color. The
// edge the eye sees is at half opacity: some letters have a last column at 1 / 15 (the "E" of PRE), which nobody sees.
struct Columns { int first, last; };
static Columns columnsOf(uint16_t color, int opacity) {
  // It is called tens of thousands of times: the colors are computed once per call, a pixel like the one before it has the same answer, and
  // a row is read only outside the columns already found
  uint16_t levels[16];
  for (int l = opacity; l < 16; l++) levels[l] = level(color, l);
  const auto isLevel = [&](uint16_t pixel) { return std::find(levels + opacity, levels + 16, pixel) != levels + 16; };
  uint16_t before = COLOR_BG;
  bool answer = isLevel(before);
  const auto isInk = [&](int x, int y) {
    const uint16_t pixel = frameBuffer[y * 240 + x];
    if (pixel != before) { before = pixel; answer = isLevel(pixel); }
    return answer;
  };
  Columns columns = {240, -1};
  for (int y = VOLUME_ZONE_Y; y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT; y++) {
    for (int x = VOLUME_ZONE_X; x < columns.first; x++) if (isInk(x, y)) columns.first = x;
    for (int x = 239; x >= VOLUME_ZONE_X && x > columns.last; x--) if (isInk(x, y)) columns.last = x;
  }
  return columns;
}

// Every pixel of the screen is the background or one of the 15 other colors of the text (an anti-aliased glyph has nothing else)
static bool onlyColorsOf(uint16_t fg) {
  for (int i = 0; i < 240 * 240; i++) {
    bool found = false;
    for (int l = 0; l < 16 && !found; l++) found = frameBuffer[i] == level(fg, l);
    if (!found) return false;
  }
  return true;
}

// Nothing is drawn less than 8 px from the ring (the one rule of the content, without exception)
static bool farFromTheRing() {
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const int dx = 2 * x + 1 - 240, dy = 2 * y + 1 - 240;   // twice the distance to the center, from the middle of the pixel
      if (frameBuffer[y * 240 + x] != COLOR_BG && dx * dx + dy * dy > 4 * CONTENT_RADIUS * CONTENT_RADIUS) return false;
    }
  }
  return true;
}

int main() {
  // the units, to the right of the number (the digits are in the cells before it)
  beginDisplay(); drawVolume(40, TEXT_SIZE_SMALL, PHASE_TAG_NONE, true);
  const int afterVolume = VOLUME_X + 2 * DIGIT_CELL_SMALL;
  Ink ml = inkIn(afterVolume, VOLUME_ZONE_Y, 240, VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT);
  CHECK(ml.valid && ml.x0 >= afterVolume + VOLUME_UNIT_DX && ml.x1 - ml.x0 > 36 && ml.x1 - ml.x0 < 52);   // "ml"
  CHECK(ml.y1 == VOLUME_UNIT_BASELINE - VOLUME_SMALL_LIFT + 1 || ml.y1 == VOLUME_UNIT_BASELINE - VOLUME_SMALL_LIFT);                              // on its baseline
  CHECK(onlyColorsOf(COLOR_TEXT));

  // the volume of a result, to the tenth: "36.5 ml" as "36.4 g", whatever the digits it stays far from the ring
  for (const PhaseTag tag : {PHASE_TAG_TENTHS, PHASE_TAG_WEIGHT}) {
    for (int tenths = tag == PHASE_TAG_WEIGHT ? -9999 : 0;   // (only a weight can be negative)
         tenths < 10000; tenths += tenths >= -1000 && tenths < 1000 ? 1 : 37) {
      beginDisplay(); drawVolume((uint16_t)tenths, TEXT_SIZE_LARGE, tag, true);
      CHECK(farFromTheRing());
    }
  }

  beginDisplay(); drawDuration(5, TEXT_SIZE_SMALL, PHASE_TAG_NONE, true);
  Ink s = inkIn(DURATION_X + DIGIT_CELL_SMALL, DURATION_ZONE_Y, 240, DURATION_ZONE_Y + DURATION_ZONE_HEIGHT);
  CHECK(s.valid && s.x0 >= DURATION_X + DIGIT_CELL_SMALL + DURATION_UNIT_DX && s.x1 - s.x0 > 10 && s.x1 - s.x0 < 24);   // "s"

  beginDisplay(); drawTemperature(92.4, TEXT_SIZE_SMALL);
  // "92.4": three digits and the decimal point; then the degree sign and the "C"
  const int afterTemperature = TEMPERATURE_X + 3 * DIGIT_CELL_SMALL + 6;
  Ink degreeAndC = inkIn(afterTemperature, TEMPERATURE_ZONE_Y, 240, TEMPERATURE_ZONE_Y + TEMPERATURE_ZONE_HEIGHT);
  CHECK(degreeAndC.valid && degreeAndC.x1 - degreeAndC.x0 > 18 && degreeAndC.x1 - degreeAndC.x0 < 40);

  // The temperature being set grows around the middle it has in small digits, inside its zone (which erases it), and its unit does not move
  // up or down; 100 stays in small digits, where it is at rest
  for (int celsius = BREWING_TEMPERATURE_MIN; celsius <= BREWING_TEMPERATURE_MAX; celsius++) {
    const int digits = celsius < 100 ? 2 : 3;
    beginDisplay(); drawTemperature(celsius, TEXT_SIZE_SMALL);
    const Ink small = inkIn(0, 0, TEMPERATURE_X + digits * DIGIT_CELL_SMALL, 240);
    const Ink unitSmall = inkIn(TEMPERATURE_X + digits * DIGIT_CELL_SMALL + (celsius < 100 ? DIGIT_CELL_SMALL + 6 : 0), 0, 240, 240);
    beginDisplay(); drawTemperature(celsius, TEXT_SIZE_LARGE);
    const int numberEnd = TEMPERATURE_X + digits * (celsius < 100 ? DIGIT_CELL_LARGE : DIGIT_CELL_SMALL);
    const Ink large = inkIn(0, 0, numberEnd, 240), unit = inkIn(numberEnd, 0, 240, 240), all = inkIn();
    CHECK(std::abs((small.y0 + small.y1) - (large.y0 + large.y1)) <= 1);   // (half a pixel)
    CHECK((large.y1 - large.y0 > small.y1 - small.y0) == (celsius < 100));
    CHECK(all.y0 >= TEMPERATURE_ZONE_Y && all.y1 <= TEMPERATURE_ZONE_Y + TEMPERATURE_ZONE_HEIGHT);
    CHECK(unit.y0 == unitSmall.y0 && unit.y1 == unitSmall.y1);
    CHECK(farFromTheRing());
  }

  // The same for the volume, whose reference is its large digits (the rest), and for the duration, whose reference is the small ones: the
  // number keeps its middle, that of its icon, and its unit follows it. Nothing out of the zones, so the rows never touch.
  {
    const auto middle = [](const Ink &ink) { return ink.y0 + ink.y1; };   // (twice the middle)
    const auto numberIs = [&](int x, int cells, TextSize size) { return inkIn(0, 0, x + cells * (size == TEXT_SIZE_LARGE ? DIGIT_CELL_LARGE : DIGIT_CELL_SMALL), 240); };
    beginDisplay(); drawIcons(); drawDrop(true, DROP_EMPTY, 0);
    const int drop = middle(inkIn(ICON_DROP_X, ICON_DROP_Y, ICON_DROP_X + ICON_DROP_WIDTH, ICON_DROP_Y + ICON_DROP_HEIGHT));
    const int clock = middle(inkIn(ICON_CLOCK_X, ICON_CLOCK_Y, ICON_CLOCK_X + ICON_CLOCK_WIDTH, ICON_CLOCK_Y + ICON_CLOCK_HEIGHT));
    for (const TextSize size : {TEXT_SIZE_SMALL, TEXT_SIZE_LARGE}) {
      for (int value = 1; value < 100; value++) {
        const int cells = value > 9 ? 2 : 1;
        for (const PhaseTag tag : {PHASE_TAG_NONE, PHASE_TAG_GRAMS}) {
          beginDisplay(); drawVolume(value, size, tag, true);
          CHECK(std::abs(middle(numberIs(VOLUME_X, cells, size)) - drop) <= 4);   // (a "7" or a "4" has its own middle, 1 px off)
          CHECK(inkIn().y0 >= VOLUME_ZONE_Y && inkIn().y1 <= VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT && inkIn().y1 <= DURATION_ZONE_Y);
        }
        beginDisplay(); drawDuration(value, size, PHASE_TAG_NONE, true);
        CHECK(std::abs(middle(numberIs(DURATION_X, cells, size)) - clock) <= 4);
        CHECK(inkIn().y0 >= DURATION_ZONE_Y && inkIn().y1 <= DURATION_ZONE_Y + DURATION_ZONE_HEIGHT);
        CHECK(farFromTheRing());
      }
    }
    // A weight too long for large digits, and a volume with the tag of its phase, stay where they were: the screens of an extraction
    beginDisplay(); drawVolume(1523, TEXT_SIZE_LARGE, PHASE_TAG_WEIGHT, true);
    CHECK(std::abs(numberIs(VOLUME_X, 3, TEXT_SIZE_SMALL).y1 - (VOLUME_BASELINE + 1)) <= 1);
    beginDisplay(); drawVolume(7, TEXT_SIZE_SMALL, PHASE_TAG_PREINFUSION, true);
    CHECK(std::abs(numberIs(VOLUME_X, 1, TEXT_SIZE_SMALL).y1 - (VOLUME_BASELINE + 1)) <= 1);
    // Drawn small after such a weight, the same digits move: nothing is left of the lower ones nor of their unit
    beginDisplay(); drawVolume(1523, TEXT_SIZE_SMALL, PHASE_TAG_WEIGHT, true);
    const std::vector<uint16_t> alone(frameBuffer, frameBuffer + 240 * 240);
    beginDisplay(); drawVolume(1523, TEXT_SIZE_LARGE, PHASE_TAG_WEIGHT, true); drawVolume(1523, TEXT_SIZE_SMALL, PHASE_TAG_WEIGHT, true);
    CHECK(std::equal(alone.begin(), alone.end(), frameBuffer));
  }

  // The water left of the pre-infusion, "12.3 ml" with PRE over its "ml", their right edges on the same column: a countdown from 120.0 ml,
  // then the water sent by an "Auto" one, up to 200 ml. The tag moves with the "ml" (one digit more or less) and only then: when the digits
  // alone change, none of its pixels is sent again, not even for a moment. Each number is the picture a fresh drawing gives, the digits, the
  // point and the "ml" are where PHASE_TAG_TENTHS has them, the tag is clear of the digits, and everything stays far from the ring.
  for (const TextSize size : {TEXT_SIZE_LARGE, TEXT_SIZE_SMALL}) {
    static long inTag;
    static int tagLeft;
    int moves = 0;
    std::vector<uint16_t> counted(240 * 240);
    beginDisplay(); drawVolume(1200, size, PHASE_TAG_PREINFUSION_TENTHS, true);
    for (int step = 1; step <= 3200; step++) {
      const uint16_t tenths = (uint16_t)(step <= 1200 ? 1200 - step : step - 1200);
      const int unitBefore = columnsOf(COLOR_TEXT, 8).last;
      tagLeft = columnsOf(COLOR_TAG, 1).first;
      inTag = 0;
      pixelSent() = [](int16_t x, int16_t y, uint16_t) {
        inTag += x >= tagLeft && x < VOLUME_ZONE_X + VOLUME_ZONE_WIDTH && y >= VOLUME_ZONE_Y && y <= VOLUME_TAG_BASELINE;
      };
      drawVolume(tenths, size, PHASE_TAG_PREINFUSION_TENTHS, false);
      pixelSent() = nullptr;
      const int unitEdge = columnsOf(COLOR_TEXT, 8).last;
      const Columns tag = columnsOf(COLOR_TAG, 1);
      CHECK(columnsOf(COLOR_TAG, 8).last == unitEdge);   // the rule: the right edge of PRE is the one of the "l"
      CHECK((inTag == 0) == (unitEdge == unitBefore));
      moves += unitEdge != unitBefore;
      CHECK(!inkIn(tag.first - 8, VOLUME_ZONE_Y, tag.first, VOLUME_TAG_BASELINE + 3).valid);          // 8 px free on its left: no digit near it
      CHECK(!inkIn(tag.first, VOLUME_TAG_BASELINE + 1, tag.last + 1, VOLUME_TAG_BASELINE + 4).valid);   // 3 free rows over the "ml"
      CHECK(farFromTheRing());
      if (step % 7 == 0 || tenths < 120 || (tenths > 990 && tenths < 1010)) {
        std::copy(frameBuffer, frameBuffer + 240 * 240, counted.begin());
        beginDisplay(); drawVolume(tenths, size, PHASE_TAG_PREINFUSION_TENTHS, true);
        CHECK(std::equal(counted.begin(), counted.end(), frameBuffer));
        if (size == TEXT_SIZE_LARGE && tenths < 1000) {   // (small digits are higher without a tag: VOLUME_SMALL_LIFT)
          beginDisplay(); drawVolume(tenths, size, PHASE_TAG_TENTHS, true);
          bool same = true;
          for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
            const bool inTheTag = x >= tag.first && y <= VOLUME_TAG_BASELINE;
            same = same && (inTheTag || frameBuffer[y * 240 + x] == counted[y * 240 + x]);
          }
          CHECK(same);
        }
        std::copy(counted.begin(), counted.end(), frameBuffer);   // (the field remembers the same number: the count goes on)
        drawVolume(tenths, size, PHASE_TAG_PREINFUSION_TENTHS, true);
      }
    }
    CHECK(moves == 4);   // 100.0 -> 99.9, 10.0 -> 9.9, 9.9 -> 10.0, 99.9 -> 100.0
  }

  // the phase tags: orange, nothing else on a screen without icons; each one fits in the round screen, with some margin, and is not
  // wider than 88 % of what it was before the reduction of 2026-12-05
  struct { PhaseTag tag; bool inVolume; int maxWidth; } tags[4] = {
    {PHASE_TAG_PREINFUSION, true, 34}, {PHASE_TAG_CALIBRATION, true, 38}, {PHASE_TAG_PREINFUSION_WAIT, false, 50},
    {PHASE_TAG_FLUSH, false, 57}};
  for (int i = 0; i < 4; i++) {
    beginDisplay();
    if (tags[i].inVolume) drawVolume(7, TEXT_SIZE_SMALL, tags[i].tag, true); else drawDuration(4, TEXT_SIZE_SMALL, tags[i].tag, true);
    const int baseline = tags[i].inVolume ? VOLUME_TAG_BASELINE : DURATION_TAG_BASELINE;
    const int tagX = tags[i].inVolume ? VOLUME_TAG_X : DURATION_TAG_X;
    Ink tag = inkIn(tagX - 2, baseline - 16, 240, baseline + 1);
    CHECK(tag.valid && tag.x0 >= tagX && tag.x1 - tag.x0 <= tags[i].maxWidth && tag.y1 - tag.y0 >= 12);
    CHECK(count(COLOR_TAG) > 100);                        // the full color is there (the heart of the strokes)
    CHECK(farFromTheRing());
  }
  // The layout of a utility. The steps, "3/5" in large digits: digits and slash clear of one another, in their zone; the tag between the two
  // rows, under the middle of the counter, touching neither zone
  for (const PhaseTag tag : {PHASE_TAG_STEPS, PHASE_TAG_STEPS_PUMP, PHASE_TAG_STEPS_WAIT, PHASE_TAG_STEPS_PAUSE}) {
    for (int step = 0; step <= 9; step++) {
      beginDisplay(); drawSteps((uint8_t)step, 9, tag, true);
      const int slash = UTILITY_NUMBER_X + DIGIT_CELL_LARGE + UTILITY_SLASH_DX, total = slash + 13 + UTILITY_SLASH_DX;
      const int zoneEnd = UTILITY_COUNTER_ZONE_Y + UTILITY_ZONE_HEIGHT, tagEnd = UTILITY_TAG_ZONE_Y + UTILITY_TAG_ZONE_HEIGHT;
      CHECK(total + DIGIT_CELL_LARGE == UTILITY_COUNTER_END);
      const Ink numbers = inkIn(0, 0, 240, zoneEnd);
      CHECK(numbers.x0 >= UTILITY_NUMBER_X && numbers.x1 <= UTILITY_COUNTER_END);
      CHECK(numbers.y0 > UTILITY_COUNTER_ZONE_Y && numbers.y1 < zoneEnd && numbers.y1 - numbers.y0 >= 41);
      CHECK(!inkIn(UTILITY_NUMBER_X + DIGIT_CELL_LARGE, 0, slash, zoneEnd).valid && !inkIn(slash + 13, 0, total, zoneEnd).valid);
      CHECK(inkIn(slash, 0, slash + 13, zoneEnd).valid && inkIn(total, 0, UTILITY_COUNTER_END, zoneEnd).valid);
      const Ink label = inkIn(0, zoneEnd, 240, 240);
      CHECK(label.valid == (tag != PHASE_TAG_STEPS));
      if (label.valid) {
        const int top = UTILITY_TAG_ZONE_Y + (tag == PHASE_TAG_STEPS_PAUSE ? 0 : 1);   // (the round "S" is one row taller, as in "FLUSH")
        CHECK(label.y0 >= top && label.y1 < tagEnd && tagEnd < UTILITY_TIME_ZONE_Y && zoneEnd < UTILITY_TAG_ZONE_Y);
        CHECK(std::abs(label.x0 + label.x1 - UTILITY_NUMBER_X - UTILITY_COUNTER_END) <= 3);
      }
      CHECK(farFromTheRing());
    }
  }
  // The water left of a phase ("Descale"), up to four digits, over the seconds up to three, with the tag of the steps
  for (int value : {1, 88, 300, 888, 1000}) {
    for (const PhaseTag tag : {PHASE_TAG_WATER_PUMP, PHASE_TAG_WATER_PAUSE}) {
      beginDisplay(); drawIcons(true); drawDrop(true, DROP_NUMBER, 100, true);
      drawUtilityWater((uint16_t)value, tag, true); drawUtilityTime((uint16_t)min(value, 600));
      CHECK(farFromTheRing());
      CHECK(inkIn(0, UTILITY_TAG_ZONE_Y, 240, UTILITY_TAG_ZONE_Y + UTILITY_TAG_ZONE_HEIGHT).valid);
    }
  }
  // The water of a flush, "38 ml", over the time, up to three digits (small ones then), with the icons: each in its zone, nothing touches
  for (int value : {0, 7, 44, 88, 99, 100, 188}) {
    beginDisplay(); drawIcons(true); drawDrop(true, DROP_NUMBER, 100, true);
    drawUtilityWater((uint16_t)value, PHASE_TAG_FLUSH, true); drawUtilityTime((uint16_t)value);
    CHECK(farFromTheRing());
    const int waterEnd = UTILITY_COUNTER_ZONE_Y + UTILITY_ZONE_HEIGHT, timeEnd = UTILITY_TIME_ZONE_Y + UTILITY_ZONE_HEIGHT;
    CHECK(!inkIn(0, 0, 240, UTILITY_COUNTER_ZONE_Y).valid && !inkIn(0, timeEnd, 240, 240).valid);
    CHECK(!inkIn(0, waterEnd, 240, UTILITY_TAG_ZONE_Y).valid && !inkIn(0, UTILITY_TAG_ZONE_Y + UTILITY_TAG_ZONE_HEIGHT, 240, UTILITY_TIME_ZONE_Y).valid);
    CHECK(!inkIn(UTILITY_DROP_X + ICON_DROP_WIDTH, 0, UTILITY_NUMBER_X, UTILITY_TIME_ZONE_Y).valid);
    CHECK(!inkIn(UTILITY_CLOCK_X + ICON_CLOCK_WIDTH, UTILITY_TIME_ZONE_Y, UTILITY_NUMBER_X, 240).valid);
    CHECK(inkIn(0, 0, UTILITY_ZONE_X, 240).x0 >= UTILITY_CLOCK_X);
  }

  beginDisplay(); drawFlowLimit(25, true);                // "LIMIT"
  Ink limit = inkIn(VOLUME_TAG_X - 2, VOLUME_TAG_BASELINE - 16, 240, VOLUME_TAG_BASELINE + 1);
  CHECK(limit.valid && limit.x1 - limit.x0 <= 48 && farFromTheRing());
  beginDisplay(); drawPressureLimit(9, true);             // "LIMIT" too, over "9 bar"
  limit = inkIn(VOLUME_TAG_X - 2, VOLUME_TAG_BASELINE - 16, 240, VOLUME_TAG_BASELINE + 1);
  CHECK(limit.valid && limit.x1 - limit.x0 <= 48 && farFromTheRing());

  // the profile screen: every short name is drawn (not too wide), centred, inside its zone (which a new name erases) and inside the round
  // screen; it replaces an older, longer one completely; "PROFILE" above it, the dots under it
  for (unsigned i = 0; i < sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0]); i++) {
    beginDisplay(); drawProfileName("Wwwwwwwww", false); drawProfileName(PROFILE_LIST[i]->shortName, true);
    const Ink name = inkIn();
    printf("name %s: x %d..%d, y %d..%d (%d px wide)\n", PROFILE_LIST[i]->shortName, name.x0, name.x1, name.y0, name.y1,
           profileNameWidth(PROFILE_LIST[i]->shortName));
    CHECK(profileNameWidth(PROFILE_LIST[i]->shortName) <= PROFILE_NAME_MAX_WIDTH);
    CHECK(name.valid && name.x0 >= PROFILE_NAME_ZONE_X && name.x1 < PROFILE_NAME_ZONE_X + PROFILE_NAME_ZONE_WIDTH);
    CHECK(name.y0 >= PROFILE_NAME_ZONE_Y && name.y1 < PROFILE_NAME_ZONE_Y + PROFILE_NAME_ZONE_HEIGHT);
    CHECK(std::abs((name.x0 + name.x1) / 2 - 120) <= 3);
    CHECK(farFromTheRing() && onlyColorsOf(COLOR_TEXT));   // (nothing of the longer name is left)
    {
      // The same name at the top of the main screen: centred, one colour, far from the ring, and clear of what the rows under it
      // draw and erase (UNDER_NAME_Y, TEMPERATURE_ZONE_Y)
      beginDisplay(); drawTopName(PROFILE_LIST[i]->shortName);
      const Ink top = inkIn();
      CHECK(top.valid && top.y0 >= 20 && top.y1 <= UNDER_NAME_Y && top.y1 <= TEMPERATURE_ZONE_Y && abs(top.x0 + top.x1 - 240) <= 3);
      CHECK(top.x0 >= TOP_ZONE_X && top.x1 <= TOP_ZONE_X + TOP_ZONE_WIDTH);   // (a past coffee takes its place: nothing is left of it)
      CHECK(onlyColorsOf(mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL)));
      CHECK(farFromTheRing());
    }
  }
  // The longest of what a utility says in place of its name
  { beginDisplay(); drawTopName("Close wand", false, true);
    const Ink top = inkIn();
    CHECK(top.valid && top.x0 >= TOP_ZONE_X && top.x1 <= TOP_ZONE_X + TOP_ZONE_WIDTH && farFromTheRing() && onlyColorsOf(COLOR_TAG)); }
  // The two lines over a past coffee: centred, one colour, inside their zones (so another text leaves nothing of them), over the graph and
  // clear of the ring; the longest name is replaced by a short one, then by none
  {
    const auto linesOf = [&](uint8_t number, const char *profile) {
      drawPastCoffeeLines(number, profile);
      const Ink top = inkIn(0, 0, 240, PAST_PROFILE_ZONE_Y), under = inkIn(0, PAST_PROFILE_ZONE_Y);
      CHECK(top.valid && std::abs(top.x0 + top.x1 - 240) <= 3 && top.y0 >= TOP_ZONE_Y && top.y1 <= PAST_PROFILE_ZONE_Y);
      CHECK(top.x0 >= TOP_ZONE_X && top.x1 <= TOP_ZONE_X + TOP_ZONE_WIDTH);
      CHECK(under.valid == (profile != nullptr));
      if (under.valid) {
        CHECK(std::abs(under.x0 + under.x1 - 240) <= 3 && under.y1 <= PAST_PROFILE_ZONE_Y + PAST_PROFILE_ZONE_HEIGHT && under.y1 < GRAPH_Y);
        CHECK(under.x0 >= PAST_PROFILE_ZONE_X && under.x1 <= PAST_PROFILE_ZONE_X + PAST_PROFILE_ZONE_WIDTH);
      }
      CHECK(onlyColorsOf(mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL)));
      CHECK(farFromTheRing());
    };
    beginDisplay();
    for (int number = 0; number < 256; number++) linesOf((uint8_t)number, "Ascaso 1/3");
    for (int i = 0; i < (int)(sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0])); i++) linesOf(245, PROFILE_LIST[i]->shortName);
    linesOf(7, nullptr);
  }

  CHECK(profileNameWidth("Ascaso 1/3") > profileNameWidth("Ascaso 13"));   // the slash has a glyph
  beginDisplay(); drawProfileName("WWWWWWWWWWW", false); CHECK(count(COLOR_BG) == 240 * 240);   // too wide: not drawn
  beginDisplay(); drawProfileTitle();
  { const Ink title = inkIn(); CHECK(title.valid && title.y1 <= PROFILE_TITLE_BASELINE + 1 && std::abs((title.x0 + title.x1) / 2 - 120) <= 3);
    CHECK(onlyColorsOf(COLOR_TAG)); }
  beginDisplay(); drawProfileDots(1, 2); drawProfileNumber(profileDotX(1, 2), 2, 2, 1, 255);
  { const Ink dots = inkIn(0, 0, 240, PROFILE_NUMBER_ZONE_Y);
    CHECK(dots.valid && dots.y0 >= PROFILE_DOTS_Y - PROFILE_DOT_RADIUS - 1 && dots.y1 <= PROFILE_DOTS_Y + PROFILE_DOT_RADIUS + 1);
    CHECK(frameBuffer[PROFILE_DOTS_Y * 240 + 120 + PROFILE_DOT_SPACING / 2] == COLOR_TAG); }   // the centre of the chosen one (the second)
  // the number of the profile, under the chosen dot, in its color
  { const Ink number = inkIn(0, PROFILE_NUMBER_ZONE_Y, 240, 240);
    CHECK(number.valid && number.y1 <= PROFILE_NUMBER_BASELINE && std::abs((number.x0 + number.x1) / 2 - (120 + PROFILE_DOT_SPACING / 2)) <= 1);
    CHECK(farFromTheRing()); }

  // "ERR" of a probe fault: 26 px capitals, in the text color
  beginDisplay(); drawTemperatureError();
  Ink err = inkIn(TEMPERATURE_ZONE_X, 0, 240, TEMPERATURE_ZONE_Y + TEMPERATURE_ZONE_HEIGHT);
  CHECK(err.valid && err.x0 >= TEMPERATURE_X && err.x1 - err.x0 > 60 && err.x1 - err.x0 < 74 && err.y1 - err.y0 >= 25 && err.y1 - err.y0 <= 28);
  CHECK(err.y1 == TEMPERATURE_ERROR_BASELINE + 1 || err.y1 == TEMPERATURE_ERROR_BASELINE);
  CHECK(onlyColorsOf(COLOR_TEXT) && farFromTheRing());
  // Asked again while it is there, it sends nothing: erased and drawn again in every dirty pass, it would blink on the board (the final
  // picture is the same, only what is sent tells)
  screenTraffic() = ScreenTraffic{0, 0, 0};
  drawTemperatureError();
  CHECK(screenTraffic().pixels == 0 && screenTraffic().windows == 0);
  // a number over it leaves nothing of it, and "ERR" after a number is drawn again
  drawTemperature(92.4, TEXT_SIZE_SMALL);
  {
    const std::vector<uint16_t> over(frameBuffer, frameBuffer + 240 * 240);
    beginDisplay(); drawTemperature(92.4, TEXT_SIZE_SMALL);
    CHECK(std::equal(over.begin(), over.end(), frameBuffer));
  }
  screenTraffic() = ScreenTraffic{0, 0, 0};
  drawTemperatureError();
  CHECK(screenTraffic().pixels > 0);

  // the heater dot: drawn, then erased completely
  beginDisplay(); drawHeaterIndicator(true);
  Ink dot = inkIn();
  CHECK(dot.valid && dot.x0 >= TEMPERATURE_DOT_X - 4 && dot.x1 <= TEMPERATURE_DOT_X + 5 && dot.y0 >= TEMPERATURE_DOT_Y - 4 && dot.y1 <= TEMPERATURE_DOT_Y + 5);
  CHECK(dot.x1 - dot.x0 >= 7 && dot.x1 - dot.x0 <= 8);                                  // a disc of 7 px
  CHECK(count(COLOR_TEXT) >= 15);                                                       // its heart has the full color
  const int dotInk = dot.count;
  drawHeaterIndicator(false);
  CHECK(count(COLOR_BG) == 240 * 240);
  drawHeaterIndicator(true); drawHeaterIndicator(true); CHECK(inkIn().count == dotInk);   // drawn twice: the same
  drawHeaterIndicator(false); drawHeaterIndicator(false); CHECK(count(COLOR_BG) == 240 * 240);

  // Steaming mode: the temperature alone, large digits, in the zone in the middle of the screen
  clearScreen(); drawSteamTemperature(135.0, false);
  const Ink steam135 = inkIn();
  CHECK(steam135.count > 1500 && inkIn(STEAM_ZONE_X, STEAM_ZONE_Y, STEAM_ZONE_X + STEAM_ZONE_WIDTH, STEAM_ZONE_Y + STEAM_ZONE_HEIGHT).count == steam135.count);
  drawSteamTemperature(135.4, false); CHECK(inkIn().count == steam135.count);           // the same number again: the same picture
  drawSteamTemperature(96.0, false);                                                    // fewer digits: nothing is left of the old ones
  const int steam96 = inkIn().count;
  clearScreen(); drawSteamTemperature(96.0, false); CHECK(inkIn().count == steam96 && steam96 < steam135.count);
  drawSteamTemperature(135.0, false); CHECK(inkIn().count == steam135.count);
  drawSteamTemperature(0.0, true);                                                      // ERR alone, centered
  const Ink steamErr = inkIn();
  CHECK(steamErr.count > 1000 && inkIn(0, 0, 240, STEAM_ZONE_Y).count == 0);
  CHECK(steamErr.x0 >= STEAM_ERROR_X && steamErr.x1 <= 240 - STEAM_ERROR_X + 1 && steamErr.y1 - steamErr.y0 >= 39 && steamErr.y1 - steamErr.y0 <= 42);
  drawSteamTemperature(135.0, false); CHECK(inkIn().count == steam135.count);           // and the number again, ERR is gone
  clearScreen(); CHECK(count(COLOR_BG) == 240 * 240);
  // the clear skips the corners of the round screen, but no pixel of which a part is within 120 px of the middle
  for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = COLOR_TEXT;
  screenTraffic() = {0, 0, 0};
  clearScreen();
  int left = 0;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const int dx = x < 120 ? 119 - x : x - 120, dy = y < 120 ? 119 - y : y - 120;   // to the nearest corner of the pixel
      left += dx * dx + dy * dy < 120 * 120 && frameBuffer[y * 240 + x] != COLOR_BG;
    }
  }
  CHECK(left == 0 && screenTraffic().pixels < 48000);
  for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = COLOR_BG;   // the corners painted above are the test's, not the firmware's
  // the pressure of that screen: its ink is centered on x 120 for every number, on y 168, under the temperature; far
  // from the ring; a narrower number leaves nothing of the one before
  {
    const float bars[] = {12.0f, 1.9f, 10.2f, 0.0f, 9.8f, 1.1f, 0.0f};
    for (int i = 0; i < 7; i++) {
      const bool valid = i < 6;   // the last number: "--"
      clearScreen(); drawSteamPressure(bars[i], valid);
      const Ink alone = inkIn();
      CHECK(alone.valid && abs(alone.x0 + alone.x1 - 240) <= 2 && farFromTheRing());
      if (valid) CHECK(abs(alone.y0 + alone.y1 - 2 * 168) <= 1);
      CHECK(alone.y0 > STEAM_ZONE_Y + STEAM_ZONE_HEIGHT);
      clearScreen(); drawSteamPressure(12.0f, true); drawSteamPressure(bars[i], valid);
      CHECK(inkIn().count == alone.count);
    }
  }

  CHECK(unfinishedWindows() == 0);
  if (fails == 0) printf("test_text: ALL OK\n");
  return fails ? 1 : 0;
}
