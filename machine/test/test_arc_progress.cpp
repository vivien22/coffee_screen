// The progress arc of the screen: one circle for a coffee, filled by the water (showWaterSent(): the whole of it is the target and the loss),
// then by the weight (showCupWeight()), then by the time of the last drops (closeArc()), without going back nor jumping. The real ScreenController and Display.cpp draw into the frame buffer of the GFX stub.
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "ScreenControllerTestAccess.h"   // backlightOf(): the phase of the fade of the backlight
#include "src/user/display/Layout.h"
#include "src/user/display/DisplayText.h"
#include "src/user/display/ProgressRing.h"
#include "Adafruit_GFX.h"   // screenTraffic()
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];
static unsigned long &now_ = stubNow;

static Settings settings(uint8_t preinfusion, uint8_t wait) {
  Settings s = {}; s.profile = profileIndexOfSlot(0);
  s.temperature = 93;
  s.volume = 40;
  s.preinfusion = preinfusion;
  s.preinfusionWait = wait;
  s.flush = 5;
  s.warm = 60;
  s.flowLimit = 0;
  s.loss = 50.0f;
  return s;
}

// The pixels of the ring that are of the arc (its full color, BLEND_COLOR(12)): not the background nor the faint circle under it
static int ringPixels() {
  int n = 0;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const double r = hypot(x + 0.5 - 120.0, y + 0.5 - 120.0);
      if (r > ARC_OUTER_RADIUS - ARC_WIDTH - 0.5 && frameBuffer[y * 240 + x] == BLEND_COLOR(12)) n++;
    }
  }
  return n;
}

// Within a segment and a half: the arc is a whole number of them, rounded down
static bool near(int segments, float expected) { return fabsf(segments - expected) <= 1.5f; }

static void settle(ScreenRig &sc) {
  for (int i = 0; i < 100; i++) {   // 12 segments per update
    now_ += 40;
    sc.update(now_);
  }
}

// ---------- The dot at the tip of the arc, of the hold of the encoder and of the gauge of the settings mode (ARC_DOT_SIZE) ----------

typedef std::vector<uint16_t> Picture;
static Picture picture() { return Picture(frameBuffer, frameBuffer + 240 * 240); }

static long pixelsSent = 0;
static void countPixel(int16_t, int16_t, uint16_t) { pixelsSent++; }

// The cream pixels, but for the smooth edge: all in the disc of a dot at "tip" (0: there is no dot), and as many as it has
static bool dotOnlyAt(int tip) {
  const double angle = tip * 2 * 3.14159265358979 / ARC_SEGMENTS, middle = ARC_OUTER_RADIUS - ARC_WIDTH / 2, radius = ARC_DOT_SIZE / 2.0;
  int cream = 0, away = 0;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      if (frameBuffer[y * 240 + x] != COLOR_TEXT) continue;
      cream++;
      away += hypot(x + 0.5 - 120.0 - middle * sin(angle), y + 0.5 - 120.0 + middle * cos(angle)) > radius;
    }
  }
  return tip == 0 || ARC_DOT_SIZE == 0 ? cream == 0 : away == 0 && cream > 3.14159 * (radius - 1) * (radius - 1);
}

// The arc of what runs, or of the encoder held
static void showArc(ProgressRing &ring, int segments, bool hold) {
  const float done = (segments + 0.4f) / ARC_SEGMENTS;
  if (hold) ring.showHold(done); else ring.showProgress(done);
}

static void showGauge(ProgressRing &ring, int segments) {
  ring.showGauge((segments * SETTINGS_GAUGE_FULL + ARC_SEGMENTS / 2) / ARC_SEGMENTS);
}

// The ring as a screen that never had another one draws it, in one go
static Picture freshRing(int segments, bool hold) {
  const Picture before = picture();
  eraseArc();
  ProgressRing ring;
  showArc(ring, segments, hold);
  ring.step(ARC_SEGMENTS, false);
  const Picture fresh = picture();
  std::copy(before.begin(), before.end(), frameBuffer);
  return fresh;
}

static Picture freshGauge(int segments) {
  const Picture before = picture();
  eraseArc();
  ProgressRing ring;
  showGauge(ring, segments);
  ring.step(ARC_SEGMENTS, true);
  const Picture fresh = picture();
  std::copy(before.begin(), before.end(), frameBuffer);
  return fresh;
}

static bool onlyRingChanged(const Picture &clear) {
  for (int i = 0; i < 240 * 240; i++) {
    const double r = hypot(i % 240 + 0.5 - 120.0, i / 240 + 0.5 - 120.0);
    if (frameBuffer[i] != clear[i] && r <= ARC_OUTER_RADIUS - ARC_WIDTH - 0.6) return false;
  }
  return true;
}

// The arc grows by "jump" segments at a time: at each step the dot is at the tip and the screen is the one of a fresh drawing, so nothing
// is left of the dot of before; at the end the ring goes with it
static void growWithDot(int jump, bool hold) {
  eraseArc();
  const Picture clear = picture();
  ProgressRing ring;
  bool atTip = true, asFresh = true, short_ = true, still = true;
  showArc(ring, 0, hold);   // empty: nothing yet, no dot alone at 12 o'clock
  ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(picture() == clear);
  for (int n = jump; n <= ARC_SEGMENTS; n += jump) {
    pixelsSent = 0;
    screenTraffic() = ScreenTraffic();
    showArc(ring, n, hold);
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    short_ = short_ && (jump > 1 || n == 1 || (pixelsSent <= 160 && screenTraffic().windows <= 20));   // what a step costs
    atTip = atTip && dotOnlyAt(n);
    asFresh = asFresh && picture() == freshRing(n, hold);

    pixelsSent = 0;
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);   // the arc does not move: nothing is drawn
    still = still && pixelsSent == 0;
  }
  CHECK(atTip);
  CHECK(asFresh);
  CHECK(onlyRingChanged(clear));
  CHECK(short_);
  CHECK(still);

  if (hold) ring.clearHold(); else ring.clear();
  ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(picture() == clear);
}

// The gauge of an edit glides to each value, up and down: at every pass the dot is at its tip and the screen is the one of a fresh drawing.
// Down is the hard way: the old dot reached over segments that were faint and stay faint, only the dot has them drawn again.
static void glideWithDot() {
  eraseArc();
  const Picture clear = picture();
  ProgressRing ring;
  bool atTip = true, asFresh = true, short_ = true, still = true;
  int down = 0;
  for (int target : {0, 120, 240, 90, 91, 90, 3, 1, 0, 2, 240, 0, 60}) {
    showGauge(ring, target);
    int tip = ProgressRingTestAccess::gaugeSlices(ring);
    for (unsigned long end = now_ + SETTINGS_RING_GLIDE_MS + 5; now_ < end; now_ += 5) {
      const bool starts = ring.changesAtOnce(true);   // the faint circle, all of it
      screenTraffic() = ScreenTraffic();
      ring.step(ARC_SEGMENTS_PER_UPDATE, true);
      short_ = short_ && (starts || (screenTraffic().pixels <= 600 && screenTraffic().windows <= 60 && screenTraffic().bursts <= 1));
      const int before = tip;
      tip = ProgressRingTestAccess::gaugeSlices(ring);
      down += tip < before;
      atTip = atTip && dotOnlyAt(tip);
      asFresh = asFresh && picture() == freshGauge(tip);
    }
    CHECK(tip == target);

    pixelsSent = 0;
    ring.step(ARC_SEGMENTS_PER_UPDATE, true);   // the value does not move: nothing is drawn
    still = still && pixelsSent == 0;
  }
  CHECK(down > 50);
  CHECK(atTip);
  CHECK(asFresh);
  CHECK(onlyRingChanged(clear));
  CHECK(short_);
  CHECK(still);

  ring.step(ARC_SEGMENTS_PER_UPDATE, false);   // out of the settings mode in the middle of the edit
  CHECK(picture() == clear);
}

// The dot goes with what it was the tip of: the hold released early or taken over by what runs, the edit left for the navigation, the
// navigation over the ring of the hold
static void dotGoesWithItsArc() {
  eraseArc();
  const Picture clear = picture();
  const int third = ARC_SEGMENTS / 3;
  ProgressRing ring;
  showArc(ring, third, true);
  for (int i = 0; i < 10; i++) ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(dotOnlyAt(third));
  CHECK(picture() == freshRing(third, false));   // one look for all

  ring.dropHold();                               // something else has taken the ring, and its arc is at the same place
  pixelsSent = 0;
  ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(pixelsSent == 0 && dotOnlyAt(third));

  showArc(ring, third, true);
  ring.clearHold();                              // released early
  ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(picture() == clear);

  ProgressRing fresh;
  fresh.showParts(7, 1);
  fresh.step(ARC_SEGMENTS, true);
  const Picture parts = picture();
  CHECK(dotOnlyAt(0));                           // the navigation has no dot

  eraseArc();
  ProgressRing held;
  showArc(held, ARC_SEGMENTS - 1, true);
  held.step(ARC_SEGMENTS, false);
  held.clearHold();
  held.showParts(7, 1);                          // the long push: the parts over the ring that has the dot
  held.step(ARC_SEGMENTS_PER_UPDATE, true);
  CHECK(picture() == parts);
  for (int tip : {1, 34, 60, 205, ARC_SEGMENTS}) {   // in the lit part, in a faint one, on a gap, at the ends
    showGauge(held, tip);
    held.step(ARC_SEGMENTS, true);
    CHECK(dotOnlyAt(tip));
    held.showParts(7, 1);                        // the edit is over
    held.step(ARC_SEGMENTS_PER_UPDATE, true);
    CHECK(picture() == parts);
  }
  held.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(picture() == clear);
}

// One circle after another ("Clean"): from any place the arc goes back to the new one by "most" segments a pass, never erased. At every pass the dot is at
// the tip and the ring is the one of a fresh drawing (the faint circle alone at 0), then it grows again; the end erases it all at once
static void circleAfterCircle() {
  const Picture clear = picture();
  for (int from : {ARC_SEGMENTS, 100, 7}) for (int to : {0, 1, 5}) {
    ProgressRing ring;
    const auto show = [&](int segments) { ring.showStep((segments + 0.4f) / ARC_SEGMENTS); };
    show(1);
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    show(0);
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    const Picture empty = picture();   // the faint circle alone
    CHECK(empty != clear && dotOnlyAt(0));
    show(from);
    ring.step(ARC_SEGMENTS, false);
    CHECK(picture() == freshRing(from, false));

    show(to);
    CHECK(!ring.changesAtOnce(false));
    int shown = from, passes = 0;
    long most = 0;
    while (shown != to && passes < 100) {
      pixelsSent = 0;
      ring.step(ARC_SEGMENTS_PER_UPDATE, false);
      passes++;
      most = max(most, pixelsSent);
      shown = max(shown - ARC_SEGMENTS_PER_UPDATE, to);
      CHECK(dotOnlyAt(shown) && picture() == (shown > 0 ? freshRing(shown, false) : empty));
    }
    CHECK(shown == to && most < 1000);   // (a whole ring: some 5700 pixels)
    pixelsSent = 0;
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    CHECK(pixelsSent == 0);
    show(to + 9);
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    CHECK(picture() == freshRing(to + 9, false));

    ring.clear();
    CHECK(ring.changesAtOnce(false));
    ring.step(ARC_SEGMENTS_PER_UPDATE, false);
    CHECK(picture() == clear);
  }

  // Ended with the arc back at 0 (paused just after the change of phase, then given up): the faint circle goes too
  ProgressRing ring;
  ring.showStep(0.5f);
  ring.step(ARC_SEGMENTS, false);
  ring.showStep(0.0f);
  ring.step(ARC_SEGMENTS, false);
  CHECK(picture() != clear);
  ring.clear();
  CHECK(ring.changesAtOnce(false));
  ring.step(ARC_SEGMENTS_PER_UPDATE, false);
  CHECK(picture() == clear && !ring.changesAtOnce(false));
}

static void testDot() {
  void (*const before)(int16_t, int16_t, uint16_t) = pixelSent();
  pixelSent() = countPixel;
  std::fill(frameBuffer, frameBuffer + 240 * 240, COLOR_BG);
  for (bool hold : {false, true}) {
    growWithDot(1, hold);
    growWithDot(5, hold);    // the old dot and the new one touch
    growWithDot(12, hold);   // they do not
  }
  glideWithDot();
  dotGoesWithItsArc();
  circleAfterCircle();
  pixelSent() = before;
}

// The pixels of the ring that are not the background: the faint circle too
static int circlePixels() {
  int n = 0;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const double r = hypot(x + 0.5 - 120.0, y + 0.5 - 120.0);
      if (r > ARC_OUTER_RADIUS - ARC_WIDTH + 0.5 && r < ARC_OUTER_RADIUS - 0.5 && frameBuffer[y * 240 + x] != COLOR_BG) n++;
    }
  }
  return n;
}

static int iconPixels = 0;   // those of the icons of the screen, the same all along

// The pixels in the full color of the arc: none on a faint circle
static int litPixels() { return (int)std::count(frameBuffer, frameBuffer + 240 * 240, (uint16_t)COLOR_ICON) - iconPixels; }

// A coffee that starts has its circle at once, empty, with the dot at 12 o'clock
static void testEmptyArc() {
  std::fill(frameBuffer, frameBuffer + 240 * 240, COLOR_BG);
  ScreenRig sc;
  sc.begin(settings(40, 5));
  sc.finishWelcome();
  now_ += 2000;
  settle(sc);
  sc.showExtractionStarted();
  settle(sc);
  iconPixels = 0;
  iconPixels = litPixels();
  sc.showEmptyArc();
  settle(sc);
  CHECK(circlePixels() > 2000 && litPixels() < 60);   // the faint circle, nothing lit but the contour of the dot at most
  const int dotRow = (int)(120.0f - ARC_OUTER_RADIUS + ARC_WIDTH / 2);
  CHECK(frameBuffer[dotRow * 240 + 120] == COLOR_TEXT);
  pixelSent() = countPixel;
  pixelsSent = 0;
  sc.showWaterSent(0.0f);                              // no water: nothing is drawn again
  settle(sc);
  CHECK(pixelsSent == 0);
  pixelSent() = nullptr;
  sc.showWaterSent(45.0f);                             // the water fills it, the dot leaves 12 o'clock
  settle(sc);
  CHECK(litPixels() > 100 && frameBuffer[dotRow * 240 + 120] != COLOR_TEXT);
  sc.dropEmptyArc();                                   // (filled: it stays)
  settle(sc);
  CHECK(litPixels() > 100);
  sc.showExtractionStarted();                          // a start over it: the old arc goes, an empty one comes
  sc.showEmptyArc();
  settle(sc);
  CHECK(circlePixels() > 2000 && litPixels() < 60 && frameBuffer[dotRow * 240 + 120] == COLOR_TEXT);
  sc.dropEmptyArc();                                   // stopped before any water
  settle(sc);
  CHECK(circlePixels() == 0);
}

int main() {
  // the water alone, target 40 and loss 50: the circle is 90 ml
  ScreenRig sc;
  sc.begin(settings(40, 5));
  sc.finishWelcome();
  now_ += 2000;
  settle(sc);
  CHECK(ringPixels() == 0);                          // nothing in the ready state
  sc.showExtractionStarted();
  sc.showWaterSent(30.0f);
  settle(sc);
  const int third = ringPixels();
  CHECK(arcWanted(sc) == ARC_SEGMENTS / 3 && third > 0);
  pixelSent() = countPixel;
  pixelsSent = 0;
  sc.showWaterSent(30.0f);                           // the wait of the pre-infusion: no water, nothing moves
  settle(sc);
  CHECK(ringPixels() == third && pixelsSent == 0);
  pixelSent() = nullptr;
  sc.showWaterSent(60.0f);
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 2 / 3));
  sc.showWaterSent(90.0f);
  settle(sc);
  const int full = ringPixels();
  CHECK(arcWanted(sc) == ARC_SEGMENTS && full > 2 * third);
  sc.showWaterSent(200.0f);                          // more water than needed: the circle stays full
  settle(sc);
  CHECK(ringPixels() == full);
  sc.showReady();
  settle(sc);
  CHECK(ringPixels() == 0);

  // it never goes back within an extraction: not when the loss is found larger, nor smaller, nor when the water goes back
  sc.showExtractionStarted();
  sc.showWaterSent(45.0f);
  CHECK(arcWanted(sc) == ARC_SEGMENTS / 2);
  sc.showWaterSent(45.0f, 110.0f);
  sc.showWaterSent(40.0f, 20.0f);
  CHECK(arcWanted(sc) == ARC_SEGMENTS / 2);
  sc.showWaterSent(80.0f, 110.0f);                   // 35 of the 105 ml left: a third of what was left of the circle
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 2 / 3));
  sc.showWaterSent(90.0f);                           // and full when the water is there
  CHECK(arcWanted(sc) == ARC_SEGMENTS);

  // the weight takes over at the first drops: no jump, then it fills the half that is left, whatever the water
  sc.showExtractionStarted();
  sc.showWaterSent(45.0f);
  sc.showCupWeight(ARC_FIRST_DROPS_TENTHS);
  CHECK(arcWanted(sc) == ARC_SEGMENTS / 2);
  sc.showCupWeight((400 + ARC_FIRST_DROPS_TENTHS) / 2);
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 3 / 4));
  sc.showCupWeight(0);                               // (the noise of the scale)
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 3 / 4));
  // the scale is lost: the water goes on from there, and still ends the circle with what the target needs
  sc.showWaterSent(70.0f);
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 3 / 4));
  sc.showWaterSent(80.0f);
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 7 / 8));
  // the stop: the time closes what is left, steadily, a part of a second or many
  sc.closeArc(0, 2000);
  CHECK(near(arcWanted(sc), ARC_SEGMENTS * 7 / 8));
  for (uint32_t at = 7; at <= 2000; at += 7) {
    sc.closeArc(at, 2000);
    CHECK(near(arcWanted(sc), ARC_SEGMENTS * (7.0f + at / 2000.0f) / 8));
  }
  CHECK(arcWanted(sc) < ARC_SEGMENTS);               // the dot is at the top at the end, not before
  sc.closeArc(2000, 2000);
  CHECK(arcWanted(sc) == ARC_SEGMENTS);
  sc.clearArc();
  settle(sc);
  CHECK(ringPixels() == 0);

  // a change of the screen (standby): the ring is not drawn on the old screen while it fades out, and it is drawn again, in full, with the
  // new screen in the dark
  ScreenRig change;
  change.begin(settings(0, 5));
  change.finishWelcome();
  now_ += 2000;
  settle(change);
  change.showExtractionStarted();
  change.showWaterSent(45.0f);
  settle(change);
  const int before = ringPixels();
  CHECK(before > 0 && before < full);
  change.enterStandby();
  change.showWaterSent(90.0f);                 // more water while the old screen fades out
  int outFrames = 0;
  while (backlightOf(change).phase() == BacklightFade::OUT) {
    now_ += 10;
    change.update(now_);
    outFrames++;
    CHECK(outFrames < 1000);
    if (backlightOf(change).phase() == BacklightFade::OUT) CHECK(ringPixels() == before);   // untouched until it is dark
  }
  change.leaveStandby();
  for (int i = 0; i < 400; i++) {
    now_ += 10;
    change.update(now_);
  }
  CHECK(backlightOf(change).phase() == BacklightFade::STEADY);
  CHECK(ringPixels() == full);                       // the ring was redrawn with the screen, at the water of that moment

  testDot();
  testEmptyArc();
  CHECK(unfinishedWindows() == 0);

  if (fails == 0) printf("test_arc_progress: ALL OK\n");
  return fails ? 1 : 0;
}
