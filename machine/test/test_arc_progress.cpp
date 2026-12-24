// The progress arc of the screen (ScreenController::showWaterSent): it follows the water that went through the machine, and it does not stop
// during the wait of the pre-infusion, when no water flows: the seconds of the wait count as water at ARC_WAIT_ML_PER_S. The whole circle is
// the target, the loss and the wait. The real ScreenController and Display.cpp draw into the frame buffer of the GFX stub.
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
  pixelSent() = before;
}

int main() {
  // a pre-infusion of 40 ml and a wait of 5 s: the circle is 40 + 50 + 5 x ARC_WAIT_ML_PER_S ml
  ScreenRig sc;
  sc.begin(settings(40, 5));
  sc.finishWelcome();
  now_ += 2000;
  settle(sc);
  CHECK(ringPixels() == 0);                          // nothing in the ready state
  sc.showExtractionStarted();
  sc.showWaterSent(40.0f, 0.0f);                     // the end of the pre-infusion: the pump stops, the wait begins
  settle(sc);
  const int atWaitStart = ringPixels();
  CHECK(atWaitStart > 0);
  sc.showWaterSent(40.0f, 2.5f);                     // the same water, 2.5 s of wait later: the arc has moved
  settle(sc);
  const int atWaitMiddle = ringPixels();
  CHECK(atWaitMiddle > atWaitStart);
  sc.showWaterSent(40.0f, 5.0f);                     // the end of the wait
  settle(sc);
  const int atWaitEnd = ringPixels();
  CHECK(atWaitEnd > atWaitMiddle);
  // the extraction goes on from there: no jump back, and the water brings the arc to the full circle at the target (net = target + loss)
  sc.showWaterSent(60.0f, 5.0f);
  settle(sc);
  const int atMiddle = ringPixels();
  CHECK(atMiddle > atWaitEnd);
  sc.showWaterSent(90.0f, 5.0f);
  settle(sc);
  const int full = ringPixels();
  CHECK(full > atMiddle);
  sc.showWaterSent(200.0f, 5.0f);                    // more water than needed: the circle stays full
  settle(sc);
  CHECK(ringPixels() == full);
  // the circle is full only when the wait and the water are all there: without the wait it is not
  sc.showReady();
  settle(sc);
  CHECK(ringPixels() == 0);
  sc.showExtractionStarted();
  sc.showWaterSent(90.0f, 0.0f);
  settle(sc);
  CHECK(ringPixels() < full);
  sc.showWaterSent(90.0f, 5.0f);
  settle(sc);
  CHECK(ringPixels() == full);

  // no pre-infusion: no wait, the wait seconds count for nothing and the circle is the target and the loss
  ScreenRig plain;
  plain.begin(settings(0, 5));
  plain.finishWelcome();
  now_ += 2000;
  settle(plain);
  plain.showExtractionStarted();
  plain.showWaterSent(45.0f, 5.0f);                  // half the water: not full (the wait seconds are not added)
  settle(plain);
  const int half = ringPixels();
  CHECK(half < full && half > 0);
  // the arc never goes back within an extraction: not when the loss is found larger, nor smaller, nor when the water goes back
  plain.showWaterSent(45.0f, 5.0f, 0.0f, 110.0f);
  settle(plain);
  CHECK(ringPixels() == half);
  plain.showWaterSent(80.0f, 5.0f, 0.0f, 110.0f);    // 35 of the 105 ml left: a third of what was left of the circle
  settle(plain);
  CHECK(fabs(ringPixels() - full * 2.0 / 3.0) < full * 0.02);
  plain.showWaterSent(90.0f, 5.0f);                  // and full when the water is there
  settle(plain);
  CHECK(ringPixels() == full);
  plain.showWaterSent(45.0f, 5.0f);
  settle(plain);
  CHECK(ringPixels() == full);

  // a change of the screen (standby): the ring is not drawn on the old screen while it fades out, and it is drawn again, in full, with the
  // new screen in the dark
  ScreenRig change;
  change.begin(settings(0, 5));
  change.finishWelcome();
  now_ += 2000;
  settle(change);
  change.showExtractionStarted();
  change.showWaterSent(45.0f, 0.0f);
  settle(change);
  const int before = ringPixels();
  CHECK(before > 0 && before < full);
  change.enterStandby();
  change.showWaterSent(90.0f, 0.0f);                 // more water while the old screen fades out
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
  CHECK(unfinishedWindows() == 0);

  if (fails == 0) printf("test_arc_progress: ALL OK\n");
  return fails ? 1 : 0;
}
