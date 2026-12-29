// The scale of a coffee on the real screen (decided by the owner 2026-12-29): its word fits, whatever is around it, and each part of the ring is what
// the verdict says. That any history gives the screen of a fresh drawing: test_compact and test_screen_walk; when it is shown: test_machine_scale.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "src/user/display/Layout.h"
#include "ScreenRig.h"
#include "ScreenControllerTestAccess.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];
typedef std::vector<uint16_t> Picture;
static Picture snapshot() { return Picture(frameBuffer, frameBuffer + 240 * 240); }

static Settings settings() {
  Settings s = {};
  s.temperature = 93; s.volume = 40; s.preinfusion = 10; s.preinfusionWait = 5; s.flush = 5; s.warm = 60; s.timeSeconds = 30; s.loss = DEFAULT_LOSS_ML;
  return s;
}

static Verdict verdict(Verdict::Speed speed, uint16_t rate, bool low = false) {
  Verdict v; v.speed = speed; v.rateHundredths = rate; v.lowPressure = low; return v;
}

static void pass(ScreenRig &sc, int count = 1) { while (count-- > 0) { t += 10; sc.update(t); } }

static uint8_t bars[60];
static PressureCurve curve() {
  static const uint16_t version = newCurveVersion();
  PressureCurve c; c.tenths = bars; c.count = c.total = 60; c.version = version; return c;
}

// A past coffee, its graph and its verdict, once nothing moves
static void show(ScreenRig &sc, uint16_t seconds, bool grams, const Verdict &v) {
  sc.begin(settings()); sc.finishWelcome(); sc.showLiveTemperature(t, 92.4); sc.showHeaterState(true); sc.showWaterLevel(60); pass(sc, 5);
  sc.showPastCoffee(999, seconds, grams, 255, "Adaptive", v); sc.showPressureGraph(curve()); pass(sc, 150);
}

// ----- The word: inside CONTENT_RADIUS and 2 px at least from everything else, the widest numbers included; erased without a trace

static void words() {
  const Verdict all[] = {verdict(Verdict::SLOW, 60), verdict(Verdict::NORMAL, 130), verdict(Verdict::FAST, 220), verdict(Verdict::SLOW, 60, true), verdict(Verdict::NORMAL, 130, true)};
  const ScaleWord word[] = {WORD_SLOW, WORD_NORMAL, WORD_FAST, WORD_SLOW_LOW_PRESSURE, WORD_LOW_PRESSURE};
  for (int i = 0; i < 5; i++) {
    for (uint16_t seconds : {0, 27, 88, 100, 188}) for (bool grams : {false, true}) {
      ScreenRig sc; show(sc, seconds, grams, all[i]);
      const Picture with = snapshot();
      drawScaleWord(word[i], false);
      const Picture without = snapshot();
      int ink = 0, beyond = 0, close = 0;
      for (int y = 0; y < 240; y++) for (int x = 0; x < 240; x++) {
        if (with[y * 240 + x] == without[y * 240 + x]) continue;
        ink++;
        beyond += hypot(x - 119.5, y - 119.5) > CONTENT_RADIUS;
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) close += without[(y + dy) * 240 + x + dx] != COLOR_BG;
      }
      if (beyond || close) printf("word %d, %d s, grams %d: %d px beyond the circle, %d too close\n", i, seconds, grams, beyond, close);
      CHECK(ink > 60 && beyond == 0 && close == 0);
      drawScaleWord(word[i], true); CHECK(snapshot() == with);
    }
  }
}

// ----- The ring, read from the pixel in the middle of each slice: '#' lit, '-' not lit, ' ' nothing, 'o' the dot

static std::string ring() {
  std::string slices;
  for (int k = 0; k < ARC_SEGMENTS; k++) {
    const double angle = (k + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
    const uint16_t pixel = frameBuffer[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))];
    slices += pixel == COLOR_BG ? ' ' : pixel == COLOR_ICON ? '#' : pixel == COLOR_TEXT ? 'o' : '-';
  }
  return slices;
}

static void parts() {
  ScreenRig sc; show(sc, 27, true, verdict(Verdict::NONE, 0)); CHECK(ring() == std::string(ARC_SEGMENTS, ' '));
  // clockwise from 3 o'clock: fast, normal, slow; a slice of background between two
  const std::string none(ARC_SEGMENTS / 4, ' ');
  const int from[] = {0, 141, 100, 60}, end[] = {0, 180, 140, 99};   // of each part (Verdict::Speed)
  size_t dotBefore = ARC_SEGMENTS;
  for (uint16_t rate = 0; rate <= 400; rate++) {
    const Verdict::Speed speed = rate < 100 ? Verdict::SLOW : rate <= 190 ? Verdict::NORMAL : Verdict::FAST;
    sc.showPastCoffee(400, 27, true, 7, "Flat", verdict(speed, rate)); sc.showPressureGraph(curve()); pass(sc, 8);
    const std::string shown = ring();
    CHECK(shown.compare(0, 60, none) == 0 && shown.compare(180, 60, none) == 0 && shown[99] == ' ' && shown[140] == ' ');
    for (int other = Verdict::SLOW; other <= Verdict::FAST; other++) {
      if (other != speed) CHECK(shown.substr(from[other], end[other] - from[other]) == std::string(end[other] - from[other], '-'));
    }
    // the dot is whole inside the lit part, and goes from the left to the right with the flow
    const size_t dot = shown.find('o'), last = shown.rfind('o');
    CHECK(dot != std::string::npos && last - dot < 6 && (int)dot >= from[speed] && (int)last < end[speed]);
    CHECK(ringLook(sc, (uint8_t)dot) == ARC_LIT && ringLook(sc, (uint8_t)last) == ARC_LIT && dot <= dotBefore);
    dotBefore = dot;
  }
}

// ----- One pass draws one part of the ring at most, whatever it comes from

static int looksChanged(ScreenRig &sc, std::vector<int> &before) {
  int changed = 0;
  for (int k = 0; k < ARC_SEGMENTS; k++) { const int look = ringLook(sc, (uint8_t)k); changed += before[k] != look; before[k] = look; }
  return changed;
}

static void onePartAPass() {
  ScreenRig sc; show(sc, 27, true, Verdict());
  std::vector<int> looks(ARC_SEGMENTS, ARC_OFF);
  for (int round = 0; round < 200; round++) {
    const Verdict v = verdict((Verdict::Speed)(round * 7 % 4), round * 37 % 400);
    if (round % 5 == 4) { sc.showExtractionStarted(); sc.showVerdict(Verdict(), false); }
    else sc.showPastCoffee(400, 27, true, (uint8_t)round, "Flat", v);
    for (int i = 0; i < 1 + round % 6; i++) { pass(sc); CHECK(looksChanged(sc, looks) <= ARC_SEGMENTS / 6); }
    if (round % 5 == 4) sc.showReady();
  }
}

// In and out of the settings mode before anything of its ring was drawn: the scale stays as it is
static void settingsModeNotDrawn() {
  ScreenRig sc; show(sc, 27, true, verdict(Verdict::SLOW, 60));
  const Picture before = snapshot();
  sc.setSettingsMode(true); sc.setSettingsMode(false);
  bool still = true; for (int i = 0; i < 40; i++) { pass(sc); still = still && snapshot() == before; }
  CHECK(still);
}

// The steaming mode ends the result, as its graph: nothing of the scale after it
static void steaming() {
  ScreenRig sc; show(sc, 27, true, verdict(Verdict::SLOW, 60));
  sc.enterSteaming(); pass(sc, 5); sc.leaveSteaming(); pass(sc, 5);
  CHECK(ring() == std::string(ARC_SEGMENTS, ' '));
}

int main() {
  for (int i = 0; i < 60; i++) bars[i] = (uint8_t)min(i * 5, 90);
  words();
  parts();
  onePartAPass();
  settingsModeNotDrawn();
  steaming();
  if (fails == 0) printf("ALL OK\n");
  return fails != 0;
}
