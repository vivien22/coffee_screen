// The change of parameter (FADE_OUT_MS, FADE_IN_MS in Config.h): the row whose look changes fades out (its text goes dark), then the new row
// fades in; the rows that do not change are not touched; the old and the new rows are never drawn together; a change during a fade shows the
// final look at once and starts the next one; a value set on a row that fades ends the fade. The real ScreenController and the real
// Display.cpp draw into the frame buffer of the GFX stub; the clock is the one of the stubs.
#include <cmath>
#include <cstdio>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "ScreenControllerTestAccess.h"   // drawNewScreen()
#include "src/user/display/Layout.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

typedef std::vector<uint16_t> Picture;

static Picture snapshot() {
  return Picture(frameBuffer, frameBuffer + 240 * 240);
}

static Settings settings() {
  Settings s = {}; s.profile = profileIndexOfSlot(0);
  s.temperature = 93;
  s.volume = 40;
  s.preinfusion = 10;
  s.preinfusionWait = 5;
  s.flush = 5;
  s.flowLimit = 0;
  s.loss = DEFAULT_LOSS_ML;
  return s;
}

static void ready(ScreenRig &sc) {
  sc.begin(settings());
  sc.finishWelcome();
  sc.showLiveTemperature(0, 92.4);
  sc.showHeaterState(true);
  t += 2000;
  sc.update(t);
}

// The three rows, as rectangles of the screen (the zones of Layout.h)
struct Zone { int x, y, w, h; };
static const Zone TEMPERATURE_ROW = {TEMPERATURE_ZONE_X, TEMPERATURE_ZONE_Y, TEMPERATURE_ZONE_WIDTH, TEMPERATURE_ZONE_HEIGHT};
static const Zone VOLUME_ROW = {VOLUME_ZONE_X, VOLUME_ZONE_Y, VOLUME_ZONE_WIDTH, VOLUME_ZONE_HEIGHT};
static const Zone DURATION_ROW = {DURATION_ZONE_X, DURATION_ZONE_Y, DURATION_ZONE_WIDTH, DURATION_ZONE_HEIGHT};

static bool sameIn(const Picture &a, const Picture &b, const Zone &z) {
  for (int y = z.y; y < z.y + z.h; y++) {
    for (int x = z.x; x < z.x + z.w; x++) {
      if (a[y * 240 + x] != b[y * 240 + x]) return false;
    }
  }
  return true;
}

// The pixels of the zone that are not the background
static int inkIn(const Picture &p, const Zone &z) {
  int n = 0;
  for (int y = z.y; y < z.y + z.h; y++) {
    for (int x = z.x; x < z.x + z.w; x++) n += p[y * 240 + x] != COLOR_BG;
  }
  return n;
}

// The sum of the 5 + 6 + 5 bits of its channels, a measure of the brightness of a pixel
static int brightnessOf(uint16_t c) {
  return ((c >> 11) & 31) * 2 + ((c >> 5) & 63) + (c & 31) * 2;
}

// The brightest pixel of the zone
static int brightestIn(const Picture &p, const Zone &z) {
  int best = 0;
  for (int y = z.y; y < z.y + z.h; y++) {
    for (int x = z.x; x < z.x + z.w; x++) {
      const int brightness = brightnessOf(p[y * 240 + x]);
      if (brightness > best) best = brightness;
    }
  }
  return best;
}

// The pixels of the volume row sent more than once since the last clear: erased, then drawn again, which the eye sees blink
static std::vector<uint8_t> timesSent;
static void countPixel(int16_t x, int16_t y, uint16_t) {
  if (y >= VOLUME_ZONE_Y && y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT) timesSent[y * 240 + x]++;
}
static int sentTwice() {
  int n = 0;
  for (uint8_t times : timesSent) n += times > 1;
  timesSent.assign(240 * 240, 0);
  return n;
}

// The brightest pixel sent to a zone, whatever was drawn over it since
static Zone watched;
static int brightestSent = 0;
static void watchPixel(int16_t x, int16_t y, uint16_t color) {
  if (x < watched.x || x >= watched.x + watched.w || y < watched.y || y >= watched.y + watched.h) return;
  if (brightnessOf(color) > brightestSent) brightestSent = brightnessOf(color);
}

// Is every pixel of the zone that is not the background also not the background in the mask picture? (the ink is inside the mask's ink)
static bool inkInside(const Picture &p, const Picture &mask, const Zone &z) {
  for (int y = z.y; y < z.y + z.h; y++) {
    for (int x = z.x; x < z.x + z.w; x++) {
      if (p[y * 240 + x] != COLOR_BG && mask[y * 240 + x] == COLOR_BG) return false;
    }
  }
  return true;
}

static void run(ScreenRig &sc, uint32_t ms) {
  for (uint32_t i = 0; i < ms; i++) {
    t++;
    sc.update(t);
  }
}

// The end of a result whose unit is not the one of the rest screen: the result fades out with its own, the target fades in with the other one
static void unitChangesWithTheNumber(bool weighed) {
  Picture result, rest;
  {
    ScreenRig sc;
    ready(sc);
    sc.showVolumeInGrams(!weighed);
    run(sc, 1000);
    rest = snapshot();
  }
  ScreenRig sc;
  ready(sc);
  sc.showVolumeInGrams(weighed);
  sc.showExtractionStarted();
  sc.showExtractionProgress(364, 31);
  run(sc, 1000);
  result = snapshot();

  sc.showReady(!weighed, ScreenController::NO_WEIGHT, ScreenController::NO_BATTERY);
  bool resultSeen = false, restSeen = false;
  for (uint32_t ms = 1; ms <= FADE_OUT_MS + FADE_IN_MS + 100; ms++) {
    run(sc, 1);
    const Picture frame = snapshot();
    CHECK(inkInside(frame, ms <= FADE_OUT_MS ? result : rest, VOLUME_ROW));
    if (inkIn(frame, VOLUME_ROW) > 0) (ms <= FADE_OUT_MS ? resultSeen : restSeen) = true;
  }
  CHECK(resultSeen && restSeen && sameIn(snapshot(), rest, VOLUME_ROW));
}

// Two turns that settle one right after the other (the push that starts an edit draws the second at once), before the row that the first
// one left was drawn: the end is the screen drawn afresh, whatever the parameters and the passes between the two
static void settlesInARow() {
  ScreenRig sc;
  ready(sc);
  sc.setSettingsMode(true);
  const auto pass = [&](uint32_t ms, bool editing) {   // the ring is told in every pass, as on the machine: its changes make the rows wait
    for (uint32_t i = 0; i < ms; i++) {
      sc.showSettingsRing(editing);
      run(sc, 1);
    }
  };
  const uint32_t SETTLED = FADE_OUT_MS + FADE_IN_MS + SETTINGS_RING_FADE_MS + 100;
  pass(SETTLED, false);

  const int count = sc.editor.cycleCount();
  for (int from = 0; from < count; from++) {
    for (int first = 1; first < count; first++) {
      for (int second = 1; second < count; second++) {
        for (uint32_t between = 0; between < 3; between++) {
          sc.moveSelection(first);
          pass(NAVIGATION_SETTLE_MS + between, false);
          sc.moveSelection(second);
          sc.settleNavigation();   // the push of the select button
          pass(SETTLED, true);
          const Picture settled = snapshot();
          clearScreen();
          drawNewScreen(sc);
          CHECK(sameIn(snapshot(), settled, TEMPERATURE_ROW) && sameIn(snapshot(), settled, VOLUME_ROW) && sameIn(snapshot(), settled, DURATION_ROW));
          sc.moveSelection(-first - second);
          pass(SETTLED, false);
        }
      }
    }
    sc.moveSelection(1);
    pass(SETTLED, false);
  }
}

static const Zone &rowOf(ActiveParameter parameter) {
  return parameter == PARAMETER_TEMPERATURE ? TEMPERATURE_ROW
         : parameter == PARAMETER_PREINFUSION_WAIT || parameter == PARAMETER_FLUSH ? DURATION_ROW : VOLUME_ROW;
}

// The ring around the rows has its own fade when the mode is left: the corners of the zones of the rows reach it
static Picture insideRing(Picture p) {
  for (int i = 0; i < 240 * 240; i++) {
    if (hypot(i % 240 - 119.5, i / 240 - 119.5) > CONTENT_RADIUS) p[i] = COLOR_BG;
  }
  return p;
}

// The fade in of the parameter reached is interrupted, by a turn to another parameter or by the end of the mode: the row left stays as dim
// as it is until its new look comes, it never shows the old one at full brightness (seen as a flash), not even within a pass
enum Interruption { BY_A_TURN, BY_THE_ENCODER, BY_THE_START_BUTTON };
static void fadeInInterrupted(Interruption by) {
  const uint32_t SETTLED = FADE_OUT_MS + FADE_IN_MS + SETTINGS_RING_FADE_MS + 200;
  int interrupted = 0;
  for (const uint32_t after : {10u, 60u, 150u, 300u, 450u}) {   // ms since the first frame of the fade in
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    const auto pass = [&] {   // the ring is told in every pass, as on the machine: its changes make the rows wait
      if (by == BY_A_TURN) sc.showSettingsRing(false);
      run(sc, 1);
    };
    for (uint32_t i = 0; i < SETTLED; i++) { sc.showSettingsRing(false); run(sc, 1); }

    const int count = sc.editor.cycleCount();
    for (int place = 1; place <= count; place++) {
      if (by != BY_A_TURN) {   // each time from the volume
        sc.setSettingsMode(true);
        for (uint32_t i = 0; i < SETTLED; i++) { sc.showSettingsRing(false); run(sc, 1); }
      }
      sc.moveSelection(by == BY_A_TURN ? 1 : place);
      for (uint32_t i = 0; i < NAVIGATION_SETTLE_MS + after; i++) { sc.showSettingsRing(false); run(sc, 1); }
      const ActiveParameter leftParameter = sc.activeParameter();
      const Zone &left = rowOf(leftParameter);

      std::vector<Picture> frames;
      if (by == BY_A_TURN) {
        sc.moveSelection(1);
        for (uint32_t i = 1; i < NAVIGATION_SETTLE_MS; i++) pass();   // (the fade goes on until the turning has settled)
      } else if (leftParameter == PARAMETER_VOLUME) {
        continue;   // the volume stays selected: its fade in goes on
      }
      const int level = brightestIn(snapshot(), left);
      if (by != BY_A_TURN) {   // the gesture may draw at once: seen too
        sc.setSettingsMode(false);
        sc.selectVolume();
        if (by == BY_THE_START_BUTTON) sc.showExtractionStarted();
        frames.push_back(snapshot());
      }
      watched = left;
      pixelSent() = watchPixel;
      int bright = brightestIn(snapshot(), left);
      for (int i = 0; i < 20; i++) {
        brightestSent = 0;
        pass();
        frames.push_back(snapshot());
        const int brightAfter = brightestIn(snapshot(), left);
        CHECK(brightestSent <= max(bright, brightAfter));   // what was there, or what comes
        bright = brightAfter;
      }
      pixelSent() = nullptr;
      for (uint32_t i = 0; i < SETTLED; i++) pass();
      const Picture last = insideRing(snapshot());
      for (Picture &frame : frames) frame = insideRing(frame);

      if (by != BY_A_TURN || rowOf(sc.activeParameter()).y != left.y) {
        interrupted++;
        for (const Picture &frame : frames) CHECK(sameIn(frame, last, left) || brightestIn(frame, left) <= level);
        CHECK(sameIn(frames[4], last, left));   // and it does not wait
      }
      clearScreen();
      drawNewScreen(sc);
      for (const Zone &row : {TEMPERATURE_ROW, VOLUME_ROW, DURATION_ROW}) CHECK(sameIn(insideRing(snapshot()), last, row));
      if (by == BY_THE_START_BUTTON) { sc.showReady(); run(sc, SETTLED); }
    }
  }
  CHECK(interrupted >= 15);
}

int main() {
  settlesInARow();
  fadeInInterrupted(BY_A_TURN);
  fadeInInterrupted(BY_THE_ENCODER);
  fadeInInterrupted(BY_THE_START_BUTTON);
  unitChangesWithTheNumber(true);
  unitChangesWithTheNumber(false);
  const uint32_t TOTAL = FADE_OUT_MS + FADE_IN_MS;

  // The pictures of the volume row before and after the change volume -> pre-infusion. Each one is made by its own screen, and the one
  // that is checked is made again afterwards (every screen draws into the same frame buffer).
  Picture oldPicture, newPicture;
  {
    ScreenRig sc;
    ready(sc);
    oldPicture = snapshot();
  }
  {
    ScreenRig sc;
    ready(sc);
    sc.selectNextParameter();
    run(sc, TOTAL + 200);
    newPicture = snapshot();
  }

  // 1. volume -> pre-infusion: the volume row fades out then in, the other rows are not touched, the end is the row as it is
  {
    ScreenRig sc;
    ready(sc);
    const Picture start = snapshot();
    sc.selectNextParameter();
    t++;
    sc.update(t);   // the clock of the fade starts here
    const uint32_t begin = t;

    bool othersStill = true, inkInOld = true, inkInNew = true, dark = false, sawNew = false;
    int lastBrightness = 1000, firstChange = -1, outFrames = 0, inFrames = 0, lastIn = 0, previousIn = 0;
    bool darkSeen = false, monotoneOut = true, monotoneIn = true;
    uint32_t darkAt = 0;
    Picture previous = start;
    for (uint32_t i = 0; i < TOTAL + 100; i++) {
      t++;
      sc.update(t);
      const Picture now = snapshot();
      othersStill = othersStill && sameIn(now, start, TEMPERATURE_ROW) && sameIn(now, start, DURATION_ROW);
      if (!sameIn(now, previous, VOLUME_ROW)) {
        if (firstChange < 0) firstChange = t - begin;
        const int ink = inkIn(now, VOLUME_ROW);
        const int bright = brightestIn(now, VOLUME_ROW);
        if (ink == 0) {
          darkSeen = true;
          darkAt = t - begin;
        } else if (!darkSeen) {
          outFrames++;
          inkInOld = inkInOld && inkInside(now, oldPicture, VOLUME_ROW);   // the old look: the digits "40" and "ml"
          monotoneOut = monotoneOut && bright <= lastBrightness;
          lastBrightness = bright;
        } else {
          inFrames++;
          inkInNew = inkInNew && inkInside(now, newPicture, VOLUME_ROW);   // the new look: "10", "ml" and the tag PRE
          monotoneIn = monotoneIn && bright >= previousIn;
          previousIn = bright;
          lastIn = bright;
        }
      }
      previous = now;
    }
    (void)dark; (void)sawNew;
    printf("fade of the volume row: first picture at %d ms, %d frames out, dark at %lu ms, %d frames in\n", firstChange, outFrames,
           (unsigned long)darkAt, inFrames);
    CHECK(othersStill);
    CHECK(firstChange >= (int)FADE_FRAME_MS - 2 && firstChange <= (int)FADE_FRAME_MS + 2);
    CHECK(outFrames >= (int)(FADE_OUT_MS / FADE_FRAME_MS) - 1);   // the frames of the fade out before the dark one
    CHECK(darkSeen);
    CHECK(darkAt + 5 >= FADE_OUT_MS - 2 * FADE_FRAME_MS && darkAt <= FADE_OUT_MS + 2 * FADE_FRAME_MS);   // about at the end of the fade out
    CHECK(inFrames >= 8);
    CHECK(inkInOld);    // the old row is never mixed with the new one
    CHECK(inkInNew);
    CHECK(monotoneOut);
    CHECK(monotoneIn);
    CHECK(lastIn > 0);
    const Picture finished = snapshot();
    CHECK(sameIn(finished, newPicture, VOLUME_ROW) && sameIn(finished, newPicture, TEMPERATURE_ROW) && sameIn(finished, newPicture, DURATION_ROW));
  }

  // 2. A new change during a fade: the final look of the first one is on the screen at once, then the next fade starts from it
  {
    ScreenRig sc;
    ready(sc);
    sc.selectNextParameter();       // volume -> pre-infusion
    run(sc, 120);
    sc.selectNextParameter();       // pre-infusion -> flow limit, called by the machine: nothing is drawn by update() yet
    const Picture shown = snapshot();
    CHECK(sameIn(shown, newPicture, VOLUME_ROW));    // the pre-infusion as it is, at full brightness
    run(sc, TOTAL + 200);
    // the flow limit as it is (the volume row of the third parameter), made after: it uses the same frame buffer
    const Picture got = snapshot();
    ScreenRig other;
    ready(other);
    other.selectNextParameter();
    run(other, TOTAL + 100);
    other.selectNextParameter();
    run(other, TOTAL + 200);
    const Picture expected = snapshot();
    CHECK(sameIn(got, expected, VOLUME_ROW) && sameIn(got, expected, TEMPERATURE_ROW) && sameIn(got, expected, DURATION_ROW));
  }

  // 3. A value set on a row that fades ends the fade at once and is drawn as it is
  {
    ScreenRig sc;
    ready(sc);
    sc.selectNextParameter();
    run(sc, 100);
    sc.adjustActiveParameter(1);    // pre-infusion 10 -> 11
    t++;
    sc.update(t);
    const Picture got = snapshot();
    ScreenRig other;
    ready(other);
    other.selectNextParameter();
    run(other, TOTAL + 100);
    other.adjustActiveParameter(1);
    t++;
    other.update(t);
    const Picture expected = snapshot();
    CHECK(sameIn(got, expected, VOLUME_ROW));
  }

  // 4. Up to the temperature (6 pushes): the temperature row and the duration row change their look, the picture ends as it is
  {
    ScreenRig sc;
    ready(sc);
    for (int i = 0; i < 6; i++) {
      sc.selectNextParameter();
      run(sc, TOTAL + 100);
    }
    const Picture got = snapshot();
    // the same fields drawn again as they are (the whole rows): nothing changes on the screen
    drawTemperature(93.0, TEXT_SIZE_LARGE);
    drawVolume(40, TEXT_SIZE_SMALL, PHASE_TAG_NONE, true);
    drawDuration(0, TEXT_SIZE_SMALL, PHASE_TAG_NONE, true);
    const Picture asItIs = snapshot();
    CHECK(sameIn(got, asItIs, TEMPERATURE_ROW) && sameIn(got, asItIs, VOLUME_ROW) && sameIn(got, asItIs, DURATION_ROW));
    CHECK(inkIn(got, TEMPERATURE_ROW) > 0);
  }

  // 6. The row of the parameter that was selected (here the volume row, LIMIT -> WAIT) changes at once, without a fade, while the row of the new
  // parameter (the duration row) fades out in FADE_OUT_MS and in in FADE_IN_MS
  {
    Picture finalPicture;
    {
      ScreenRig sc;
      ready(sc);
      for (int i = 0; i < 4; i++) {
        sc.selectNextParameter();
        run(sc, TOTAL + 100);
      }
      finalPicture = snapshot();
    }
    ScreenRig sc;
    ready(sc);
    for (int i = 0; i < 3; i++) {
      sc.selectNextParameter();
      run(sc, TOTAL + 100);
    }
    sc.selectNextParameter();   // LIMIT -> WAIT
    t++;
    sc.update(t);               // the clock of the fade starts here
    run(sc, 60);
    const Picture early = snapshot();
    CHECK(sameIn(early, finalPicture, VOLUME_ROW));      // the old parameter is back at once
    CHECK(!sameIn(early, finalPicture, DURATION_ROW));   // the new one is still coming up
    // 330 ms after the start the new row is already well lit
    run(sc, 330 - 60);
    CHECK(brightestIn(snapshot(), DURATION_ROW) * 10 >= brightestIn(finalPicture, DURATION_ROW) * 6);
    run(sc, TOTAL + 100);
    const Picture late = snapshot();
    CHECK(sameIn(late, finalPicture, VOLUME_ROW) && sameIn(late, finalPicture, DURATION_ROW));
  }

  // 7. A phase tag that appears (PRE at the start of the pre-infusion): the volume row fades out and in like a change of parameter, the others are
  // not touched, and the end is the row as it is. animating() is true meanwhile.
  {
    Picture preScreen;
    {
      ScreenRig sc;
      ready(sc);
      sc.showPreinfusion(100, 0);
      run(sc, TOTAL + 200);
      preScreen = snapshot();
    }
    ScreenRig sc;
    ready(sc);
    const Picture start = snapshot();
    sc.showPreinfusion(100, 0);
    CHECK(sc.animating());
    t++;
    sc.update(t);   // the clock of the fade starts here
    bool darkSeen = false, otherStill = true, monotoneIn = true;
    int bright = 0;
    for (uint32_t i = 0; i < TOTAL + 100; i++) {
      t++;
      sc.update(t);
      const Picture now = snapshot();
      otherStill = otherStill && sameIn(now, start, TEMPERATURE_ROW) && sameIn(now, start, DURATION_ROW);
      const int ink = inkIn(now, VOLUME_ROW);
      if (ink == 0) {
        darkSeen = true;
      } else if (darkSeen) {
        const int b = brightestIn(now, VOLUME_ROW);
        monotoneIn = monotoneIn && b >= bright;
        bright = b;
      }
    }
    CHECK(darkSeen && monotoneIn && otherStill);
    CHECK(!sc.animating());
    CHECK(sameIn(snapshot(), preScreen, VOLUME_ROW));
  }

  // 8. The return to ready after a result ("27 s" -> "0 s", the volume of the extraction -> the target): both rows fade, the temperature does not
  {
    Picture readyScreen;
    {
      ScreenRig sc;
      ready(sc);
      readyScreen = snapshot();
    }
    ScreenRig sc;
    ready(sc);
    sc.showExtractionStarted();
    sc.showExtractionProgress(352, 27);
    run(sc, ROLL_DURATION_MS + 200);
    const Picture result = snapshot();
    CHECK(!sameIn(result, readyScreen, DURATION_ROW));
    sc.showReady();
    CHECK(sc.animating());
    t++;
    sc.update(t);
    bool durationDark = false, volumeDark = false, temperatureStill = true;
    for (uint32_t i = 0; i < TOTAL + 100; i++) {
      t++;
      sc.update(t);
      const Picture now = snapshot();
      temperatureStill = temperatureStill && sameIn(now, result, TEMPERATURE_ROW);
      durationDark = durationDark || inkIn(now, DURATION_ROW) == 0;
      volumeDark = volumeDark || inkIn(now, VOLUME_ROW) == 0;
    }
    CHECK(durationDark && volumeDark && temperatureStill);
    CHECK(!sc.animating());
    CHECK(sameIn(snapshot(), readyScreen, VOLUME_ROW) && sameIn(snapshot(), readyScreen, DURATION_ROW));
    // already ready: nothing changes, nothing fades
    sc.showReady();
    CHECK(!sc.animating());
  }

  // 9. The tag FLUSH that appears fades in; its blinking waits for the end of the fade (the tag is not hidden or shown in the middle of it)
  // and then goes on
  {
    ScreenRig sc;
    ready(sc);
    sc.showExtractionStarted();
    sc.showExtractionProgress(401, 27);
    run(sc, 400);
    sc.showFlush(401, 5, true, true);
    CHECK(sc.animating());
    bool visibleThroughout = true;
    t++;
    sc.update(t);
    for (uint32_t i = 0; i < TOTAL; i++) {
      t++;
      sc.update(t);
      if (i > FADE_OUT_MS + 2 * FADE_FRAME_MS) visibleThroughout = visibleThroughout && inkIn(snapshot(), DURATION_ROW) > 0;
    }
    CHECK(visibleThroughout);
    const Zone TAG = {DURATION_TAG_X, DURATION_TAG_BASELINE - DURATION_TAG_HEIGHT, 70, DURATION_TAG_HEIGHT};
    int shown = 0, hidden = 0;
    for (int i = 0; i < 40; i++) {
      run(sc, FLUSH_BLINK_MS / 4);
      if (inkIn(snapshot(), TAG) > 0) shown++; else hidden++;
    }
    CHECK(shown > 5 && hidden > 5);   // it blinks
  }

  // Navigation of the settings mode: quick turns select at once (activeParameter()) but draw ONLY the parameter finally reached,
  // NAVIGATION_SETTLE_MS after the last turn: nothing of the parameters passed on the way is drawn, and the end is the same as three
  // plain changes of parameter
  {
    Picture reference;
    {
      ScreenRig sc;
      ready(sc);
      sc.selectNextParameter(); sc.selectNextParameter(); sc.selectNextParameter();   // volume -> pre-infusion -> warm -> limit
      run(sc, TOTAL + 200);
      reference = snapshot();
    }
    ScreenRig sc;
    ready(sc);
    const Picture start = snapshot();
    sc.moveSelection(1); CHECK(sc.activeParameter() == PARAMETER_PREINFUSION);
    run(sc, 20);
    sc.moveSelection(1); CHECK(sc.activeParameter() == PARAMETER_WARM);
    run(sc, 20);
    sc.moveSelection(1); CHECK(sc.activeParameter() == PARAMETER_FLOW_LIMIT);
    bool drawn = false;
    for (uint32_t i = 0; i < NAVIGATION_SETTLE_MS - 5; i++) { run(sc, 1); if (snapshot() != start) drawn = true; }
    CHECK(!drawn);   // nothing yet: the parameters on the way are not shown
    run(sc, TOTAL + 200);
    CHECK(sc.activeParameter() == PARAMETER_FLOW_LIMIT && snapshot() == reference);
    // one notch, from every parameter: the row that is left goes back to its look at once, no fade out nor dark frame (decided by the user
    // 2026-12-23), and only then the row reached fades in (asked by the user 2026-12-24): its first frame has a later pass
    {
      ScreenRig one;
      ready(one);
      const int notches = one.editor.cycleCount();
      for (int notch = 0; notch < notches; notch++) {
        const Picture from = snapshot();
        one.moveSelection(1);
        const ActiveParameter reached = one.activeParameter();
        struct Frame { uint32_t at; Picture picture; };   // each picture that differs from the one before, and when it came (ms)
        std::vector<Frame> seen;
        for (uint32_t i = 1; i <= TOTAL + 200; i++) {
          run(one, 1);
          const Picture now = snapshot();
          if (now != (seen.empty() ? from : seen.back().picture)) seen.push_back({i, now});
        }
        CHECK(!seen.empty());
        if (seen.empty()) continue;
        const Picture last = seen.back().picture;
        clearScreen();
        drawNewScreen(one);
        CHECK(snapshot() == last);
        CHECK(seen.front().at >= NAVIGATION_SETTLE_MS && seen.front().at <= NAVIGATION_SETTLE_MS + 5);

        const Zone reachedRow = rowOf(reached);
        for (const auto &row : {TEMPERATURE_ROW, VOLUME_ROW, DURATION_ROW}) {
          if (row.y == reachedRow.y) continue;
          for (const Frame &frame : seen) {   // the other rows: what they were, then what they stay, never dimmed
            const bool settled = sameIn(frame.picture, last, row);
            CHECK(settled || (sameIn(frame.picture, from, row) && frame.at <= NAVIGATION_SETTLE_MS + 5));
          }
        }

        // the row reached: from its first frame on, the new look alone, dimmed, then brighter and brighter up to its full look
        const int full = brightestIn(last, reachedRow);
        int bright = 0, dimmedFrames = 0;
        uint32_t fullAt = 0;
        size_t first = 0;
        while (first < seen.size() && sameIn(seen[first].picture, from, reachedRow)) first++;
        CHECK(first < seen.size() && seen[first].at <= NAVIGATION_SETTLE_MS + 5);
        if (first == seen.size()) continue;
        const Picture &before = first ? seen[first - 1].picture : from;   // the pass before its first frame: the other rows are final
        for (const auto &row : {TEMPERATURE_ROW, VOLUME_ROW, DURATION_ROW}) CHECK(row.y == reachedRow.y || sameIn(before, last, row));
        for (size_t i = first; i < seen.size(); i++) {
          const Frame &frame = seen[i];
          CHECK(inkIn(frame.picture, reachedRow) > 0 && inkInside(frame.picture, last, reachedRow));
          const int b = brightestIn(frame.picture, reachedRow);
          CHECK(b >= bright);
          bright = b;
          if (b < full) dimmedFrames++;
          if (fullAt == 0 && sameIn(frame.picture, last, reachedRow)) fullAt = frame.at;
        }
        CHECK(brightestIn(seen[first].picture, reachedRow) < full / 2);
        CHECK(dimmedFrames > 5);
        CHECK(fullAt > NAVIGATION_SETTLE_MS + FADE_IN_MS / 2 && fullAt <= NAVIGATION_SETTLE_MS + FADE_IN_MS + 5);
      }
      CHECK(one.activeParameter() == PARAMETER_VOLUME);
      run(sc, 1);
    }
    clearScreen();
    drawNewScreen(sc);   // (the two others drew over it)
    CHECK(snapshot() == reference);
    // all the way round: nothing changes on the screen
    sc.moveSelection(-3); sc.moveSelection(3);
    run(sc, TOTAL + 200);
    CHECK(sc.activeParameter() == PARAMETER_FLOW_LIMIT && snapshot() == reference);
    // wrapping: one notch back from the volume is the temperature
    sc.moveSelection(-3); run(sc, TOTAL + 200); CHECK(sc.activeParameter() == PARAMETER_VOLUME);
    sc.moveSelection(-1); CHECK(sc.activeParameter() == PARAMETER_TEMPERATURE); run(sc, TOTAL + 200);
  }

  // The profile screen: while the profiles scroll the name stays, it gives way to the new one once the encoder rests
  {
    ScreenRig sc;
    ready(sc);
    const Zone name = {PROFILE_NAME_ZONE_X, PROFILE_NAME_ZONE_Y, PROFILE_NAME_ZONE_WIDTH, PROFILE_NAME_ZONE_HEIGHT};
    sc.selectProfile(1); run(sc, 1000);                    // opens
    const Picture first = snapshot();
    for (int i = 0; i < 3; i++) {                          // notches that follow each other: the name does not move
      sc.selectProfile(1); run(sc, PROFILE_NAME_DELAY_MS / 2);
      CHECK(sameIn(snapshot(), first, name) && sc.animating());
    }
    run(sc, 150);
    const Picture fading = snapshot();
    run(sc, TOTAL + 100);
    const Picture settled = snapshot();
    CHECK(!sameIn(fading, first, name) && !sameIn(fading, settled, name) && !sameIn(settled, first, name));
    CHECK(!sc.animating());
    // a turn during the fade: the name on the screen is back at full brightness
    sc.selectProfile(1); run(sc, PROFILE_NAME_DELAY_MS + 45);   // in the fade out
    CHECK(!sameIn(snapshot(), settled, name));
    sc.selectProfile(-1); run(sc, 20);
    CHECK(sameIn(snapshot(), settled, name));
    run(sc, TOTAL + 600);
    CHECK(sameIn(snapshot(), settled, name) && !sc.animating());
    // the steam switch in the middle of the fade of the name: the steaming screen replaces it, and nothing of it keeps animating()
    // true (the data flash would never be written)
    sc.selectProfile(1); run(sc, PROFILE_NAME_DELAY_MS + 45);   // in the fade out
    CHECK(sc.animating());
    sc.enterSteaming();
    run(sc, 3000);
    CHECK(!sc.animating());
    sc.leaveSteaming(false); run(sc, 3000);
  }

  // The number under the dot rolls sideways: frames between the old place and the new one, then the picture of a settled screen
  {
    ScreenRig sc;
    ready(sc);
    sc.selectProfile(1); run(sc, 1000);
    const Picture first = snapshot();
    const Zone number = {0, PROFILE_NUMBER_ZONE_Y, 240, PROFILE_NUMBER_ZONE_HEIGHT};
    sc.selectProfile(1); run(sc, 130);
    const Picture rolling = snapshot();
    run(sc, 800);
    const Picture settled = snapshot();
    CHECK(!sameIn(first, rolling, number) && !sameIn(rolling, settled, number) && !sameIn(first, settled, number));
    clearScreen();
    drawProfileNumber(profileDotX(2, (uint8_t)profileCount()), 3, 3, 1, 255);
    CHECK(sameIn(snapshot(), settled, number));
  }

  // Nothing blinks in the settings mode, in the navigation nor in the edit (decided by the user 2026-12-23): of every parameter the edit has
  // the very rows of the navigation, only the ring is another; a turn shows the new value at once, and the mode leaves nothing
  {
    ScreenRig sc;
    ready(sc);
    const Picture rest = snapshot();
    const auto sameContent = [](const Picture &a, const Picture &b) {   // all but the ring
      for (int i = 0; i < 240 * 240; i++) {
        if (a[i] != b[i] && hypot(i % 240 - 119.5, i / 240 - 119.5) <= CONTENT_RADIUS) return false;
      }
      return true;
    };
    const auto steady = [&] {   // what the screen shows once the ring is still, and for 5 s
      run(sc, NAVIGATION_SETTLE_MS + FADE_OUT_MS + FADE_IN_MS + 100);
      const Picture settled = snapshot();
      for (int i = 0; i < 500; i++) {
        run(sc, 10);
        CHECK(snapshot() == settled && !sc.animating());
      }
      return settled;
    };
    sc.setSettingsMode(true);
    for (int parameter = 0; parameter < sc.editor.cycleCount(); parameter++) {
      sc.showSettingsRing(false);
      const Picture navigation = steady();
      sc.showSettingsRing(true);
      const Picture edit = steady();
      CHECK(edit != navigation && sameContent(edit, navigation));
      sc.adjustActiveParameter(1);
      run(sc, 1);
      CHECK(!sameContent(snapshot(), edit));
      sc.adjustActiveParameter(-1);
      sc.moveSelection(1);
    }
    CHECK(sc.activeParameter() == PARAMETER_VOLUME);
    run(sc, TOTAL + 200);
    sc.setSettingsMode(false); run(sc, TOTAL + 200);
    CHECK(snapshot() == rest);
  }

  // The standby: a value that changes behind the picture (the last drops) animates nothing, or the data flash would wait for the wake-up
  {
    ScreenRig sc; ready(sc);
    sc.showExtractionStarted();
    sc.showExtractionProgress(300, 27);
    run(sc, TOTAL + 400);
    sc.enterStandby();
    run(sc, 1000);
    sc.showExtractionProgress(312, 28);
    run(sc, 1000);
    CHECK(!sc.animating());
    sc.leaveStandby();
    run(sc, 1000);
    CHECK(!sc.animating());
  }

  // The volume changes while its row fades (PRE has just gone), then a push finishes the fade at once (stopped at the start of the wait): the
  // new number is drawn with it, no roll of it stays awaited, or the data flash would wait for the end of the result
  {
    ScreenRig sc; ready(sc);
    sc.showExtractionStarted();
    sc.showPreinfusion(20, 3); run(sc, TOTAL + 400);
    sc.showPreinfusionWait(10, 5); run(sc, 100);
    sc.showPreinfusionWait(12, 5); run(sc, 50);
    CHECK(sc.animating());
    sc.showExtractionProgress(12, 4); run(sc, TOTAL + 400);
    CHECK(!sc.animating());
  }

  // The pre-infusion counts down in tenths while its row fades in: a new number in every frame. "PRE" and "ml" do not blink: nothing is erased
  // before it is drawn, but in the frame where the number gets shorter (10.0 -> 9.9) and both move. The row ends as a fresh drawing of it.
  for (int from : {80, 105}) {
    ScreenRig sc; ready(sc);
    timesSent.assign(240 * 240, 0);
    pixelSent() = countPixel;
    int tenths = from, frames = 0, erased = 0;
    sc.showPreinfusion(tenths, 0);
    for (unsigned long elapsed = 0; elapsed < TOTAL + 100; elapsed += 10) {
      if (elapsed % 30 == 0) tenths--;
      sc.showPreinfusion(tenths, 0);
      sentTwice();
      const long before = screenTraffic().pixels;
      run(sc, 10);
      if (screenTraffic().pixels > before && elapsed > FADE_OUT_MS + 2 * FADE_FRAME_MS) {   // (the first frame is drawn whole)
        frames++;
        erased += sentTwice() > 0;
      }
    }
    pixelSent() = nullptr;
    CHECK(frames > 10);
    CHECK(erased == (from < 100 ? 0 : 1));
    const Picture drawn = snapshot();
    drawNewScreen(sc);
    CHECK(snapshot() == drawn);
  }

  CHECK(unfinishedWindows() == 0);
  if (fails == 0) printf("test_fade: ALL OK\n");
  return fails ? 1 : 0;
}
