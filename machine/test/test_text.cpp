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

// Every pixel of the screen is the background or one of the 15 other colors of the text (an anti-aliased glyph has nothing else)
static bool onlyColorsOf(uint16_t fg) {
  for (int i = 0; i < 240 * 240; i++) {
    bool found = false;
    for (int l = 0; l < 16 && !found; l++) found = frameBuffer[i] == level(fg, l);
    if (!found) return false;
  }
  return true;
}

// Nothing is drawn outside the round screen (the radius of the display is 120 px; the corners are cut)
static bool insideTheRoundScreen() {
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const int dx = 2 * x + 1 - 240, dy = 2 * y + 1 - 240;   // twice the distance to the center, from the middle of the pixel
      if (frameBuffer[y * 240 + x] != COLOR_BG && dx * dx + dy * dy > 240 * 240) return false;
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

  // the volume of a result, to the tenth: "36.5 ml" as "36.4 g", whatever the digits it stays in the circle of 100 px where the content goes
  for (const PhaseTag tag : {PHASE_TAG_TENTHS, PHASE_TAG_WEIGHT}) {
    float farthest = 0; int right = 0;
    for (int tenths = 0; tenths < 10000; tenths += tenths < 1000 ? 1 : 37) {
      beginDisplay(); drawVolume((uint16_t)tenths, TEXT_SIZE_LARGE, tag, true);
      for (int y = VOLUME_ZONE_Y; y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT; y++) for (int x = 239; x > 120; x--) if (frameBuffer[y * 240 + x] != COLOR_BG) {
        const float r = sqrtf((x + 0.5f - 120) * (x + 0.5f - 120) + (y + 0.5f - 120) * (y + 0.5f - 120));
        if (tenths < 1000 && r > farthest) farthest = r;
        if (tenths < 1000 && x > right) right = x;
        CHECK(r <= 118.0f);   // (100 ml and more: small digits, on the screen)
        break;
      }
    }
    printf("%s up to 99.9: right edge x %d, %.1f px from the centre\n", tag == PHASE_TAG_TENTHS ? "ml" : "g", right, farthest);
    CHECK(farthest <= 100.0f);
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
    CHECK(insideTheRoundScreen());
  }

  // The same for the volume, whose reference is its large digits (the rest), and for the duration, whose reference is the small ones: the
  // number keeps its middle, that of its icon, and its unit follows it. Nothing out of the zones, so the rows never touch.
  {
    const auto middle = [](const Ink &ink) { return ink.y0 + ink.y1; };   // (twice the middle)
    const auto numberIs = [&](int x, int cells, TextSize size) { return inkIn(0, 0, x + cells * (size == TEXT_SIZE_LARGE ? DIGIT_CELL_LARGE : DIGIT_CELL_SMALL), 240); };
    beginDisplay(); drawIcons();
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
        CHECK(insideTheRoundScreen());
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
    CHECK(insideTheRoundScreen());
  }
  beginDisplay(); drawFlowLimit(25, true);                // "LIMIT"
  Ink limit = inkIn(VOLUME_TAG_X - 2, VOLUME_TAG_BASELINE - 16, 240, VOLUME_TAG_BASELINE + 1);
  CHECK(limit.valid && limit.x1 - limit.x0 <= 48 && insideTheRoundScreen());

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
    CHECK(insideTheRoundScreen() && onlyColorsOf(COLOR_TEXT));   // (nothing of the longer name is left)
    {
      // The same name at the top of the main screen: centred, one colour, 8 px or more from the ring, and clear of what the rows under it
      // draw and erase (COMPACT_ZONE_Y, TEMPERATURE_ZONE_Y)
      beginDisplay(); drawTopName(PROFILE_LIST[i]->shortName);
      const Ink top = inkIn();
      CHECK(top.valid && top.y0 >= 20 && top.y1 <= COMPACT_ZONE_Y && top.y1 <= TEMPERATURE_ZONE_Y && abs(top.x0 + top.x1 - 240) <= 3);
      CHECK(top.x0 >= TOP_ZONE_X && top.x1 <= TOP_ZONE_X + TOP_ZONE_WIDTH);   // (a past coffee takes its place: nothing is left of it)
      CHECK(onlyColorsOf(mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL)));
      for (int y = 0; y < 240; y++)
        for (int x = 0; x < 240; x++) {
          if (frameBuffer[y * 240 + x] == COLOR_BG) continue;
          CHECK((x - 119.5) * (x - 119.5) + (y - 119.5) * (y - 119.5) <= 104.0 * 104.0);
        }
    }
  }
  // The two lines over a past coffee: centred, one colour, inside their zones (so another text leaves nothing of them), over the graph and
  // clear of the ring; the longest name is replaced by a short one, then by none
  {
    float farthestNumber = 0, farthestProfile = 0;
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
      for (int y = 0; y < GRAPH_Y; y++) for (int x = 0; x < 240; x++) if (frameBuffer[y * 240 + x] != COLOR_BG) {
        const float r = sqrtf((x - 119.5f) * (x - 119.5f) + (y - 119.5f) * (y - 119.5f));
        float &farthest = y < PAST_PROFILE_ZONE_Y ? farthestNumber : farthestProfile;
        if (r > farthest) farthest = r;
      }
    };
    beginDisplay();
    for (int number = 0; number < 256; number++) linesOf((uint8_t)number, "Ascaso 1/3");
    for (int i = 0; i < (int)(sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0])); i++) linesOf(245, PROFILE_LIST[i]->shortName);
    linesOf(7, nullptr);
    printf("past coffee: the number up to %.1f px from the centre, the profile %.1f\n", farthestNumber, farthestProfile);
    CHECK(farthestNumber <= 107.0f && farthestProfile <= 100.0f);   // (the ring starts at 112)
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
    CHECK(insideTheRoundScreen()); }

  // "ERR" of a probe fault: 26 px capitals, in the text color
  beginDisplay(); drawTemperatureError();
  Ink err = inkIn(TEMPERATURE_ZONE_X, 0, 240, TEMPERATURE_ZONE_Y + TEMPERATURE_ZONE_HEIGHT);
  CHECK(err.valid && err.x0 >= TEMPERATURE_X && err.x1 - err.x0 > 60 && err.x1 - err.x0 < 74 && err.y1 - err.y0 >= 25 && err.y1 - err.y0 <= 28);
  CHECK(err.y1 == TEMPERATURE_ERROR_BASELINE + 1 || err.y1 == TEMPERATURE_ERROR_BASELINE);
  CHECK(onlyColorsOf(COLOR_TEXT) && insideTheRoundScreen());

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
  // the text "STEAM" of the decoration: 69 px wide at most, centered under the number
  clearScreen(); drawSteamIcon(); drawSteamTag(false);
  Ink steamText = inkIn(0, STEAM_TAG_BASELINE - 16, 240, STEAM_TAG_BASELINE + 2);
  CHECK(steamText.valid && steamText.x1 - steamText.x0 <= 69 && steamText.x0 >= 240 - steamText.x1 - 2 && steamText.x0 <= 240 - steamText.x1 + 2);
  // "COOLDOWN" in its place (STEAM erased), centered too, inside the round screen and inside the zone that is erased
  drawSteamTag(true);
  Ink coolText = inkIn(0, STEAM_TAG_BASELINE - 16, 240, STEAM_TAG_BASELINE + 2);
  printf("COOLDOWN: x %d..%d, y %d..%d\n", coolText.x0, coolText.x1, coolText.y0, coolText.y1);
  CHECK(coolText.valid && coolText.x1 - coolText.x0 > 100 && coolText.x0 >= 240 - coolText.x1 - 2 && coolText.x0 <= 240 - coolText.x1 + 2);
  CHECK(coolText.x0 >= STEAM_TAG_ZONE_X && coolText.x1 <= STEAM_TAG_ZONE_X + STEAM_TAG_ZONE_WIDTH);
  CHECK(coolText.y0 >= STEAM_TAG_ZONE_Y && coolText.y1 <= STEAM_TAG_ZONE_Y + STEAM_TAG_ZONE_HEIGHT);
  clearScreen(); drawSteamTag(true); const int coolAlone = inkIn(0, 0, 240, 240).count;
  clearScreen(); drawSteamTag(false); drawSteamTag(true); CHECK(inkIn(0, 0, 240, 240).count == coolAlone);   // nothing of STEAM is left
  drawSteamTag(false); CHECK(inkIn(0, STEAM_TAG_BASELINE - 16, 240, STEAM_TAG_BASELINE + 2).count == steamText.count);   // and back

  if (fails == 0) printf("test_text: ALL OK\n");
  return fails ? 1 : 0;
}
