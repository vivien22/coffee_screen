// The ring of the settings mode (decided by the user 2026-12-23): one part per parameter in the navigation, the one of the parameter reached
// lit, at once, and in the edit a gauge of the value that grows from 0 and glides to each change. Read from the pixels: the real ScreenController and
// the real display draw into the frame buffer of the GFX stub. Checked too: the counts and the parts the editor gives (its cycle, its
// limits), and that the ring drawn step by step is the one a fresh screen draws.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "ScreenControllerTestAccess.h"   // drawNewScreen()
#include "src/user/display/Layout.h"
#include "src/user/display/DisplayText.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

static Settings settings(uint8_t slot = 0) {
  Settings s = {}; s.profile = profileIndexOfSlot(slot);
  s.temperature = 93;
  s.volume = 40;
  s.preinfusion = 10;
  s.preinfusionWait = 5;
  s.flush = 5;
  s.warm = 60;
  s.timeSeconds = 30;
  s.loss = DEFAULT_LOSS_ML;
  return s;
}

static void ready(ScreenRig &sc) {
  sc.begin(settings());
  sc.finishWelcome();
  sc.showLiveTemperature(0, 92.4);
  t += 2000;
  sc.update(t);
}

static void pass(ScreenRig &sc, int count = 1) {
  for (int i = 0; i < count; i++) {
    t += 5;
    sc.update(t);
  }
}

// The most one pass may draw in the settings mode, its entry and its exits (a pass of 62 ms was measured on the board on 2026-12-23: the
// exit erased the whole ring in the pass that draws the three rows again). On the board a window costs about as much as 50 pixels. The ring
// that changes as a whole is alone in its pass, and in one drawing: each goes through all the pixels of the ring (13 of them, one per part, made
// a pass of 86.6 ms on the board); the rows are drawn in the others, with the few slices of the gauge.
static const long RING_PIXELS_MAX = 8000, RING_WINDOWS_MAX = 620;
static const long ROWS_PIXELS_MAX = 18000, ROWS_WINDOWS_MAX = 260;

// The slices of the ring as the eye sees them, from the pixel in the middle of each: '#' lit, '-' faint, ' ' the background, 'o' the cream of
// the dot, '?' anything else
static std::string ring() {
  static uint16_t faint = 0;
  if (faint == 0) {   // the look of the faint circle, taken from the circle itself
    const std::vector<uint16_t> screen(frameBuffer, frameBuffer + 240 * 240);
    ArcLook looks[ARC_SEGMENTS];
    std::fill(looks, looks + ARC_SEGMENTS, ARC_FAINT);
    drawArc(looks);
    faint = frameBuffer[(int)(120 - (ARC_OUTER_RADIUS - ARC_WIDTH / 2)) * 240 + 120];
    std::copy(screen.begin(), screen.end(), frameBuffer);
  }
  // where to look does not change: computed once (the sine and the cosine at each call made the test slow)
  static int middles[ARC_SEGMENTS];
  static bool placed = false;
  if (!placed) {
    for (int k = 0; k < ARC_SEGMENTS; k++) {
      const double angle = (k + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
      middles[k] = (int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle));
    }
    placed = true;
  }
  std::string slices;
  for (int k = 0; k < ARC_SEGMENTS; k++) {
    const uint16_t pixel = frameBuffer[middles[k]];
    slices += pixel == COLOR_ICON ? '#' : pixel == faint ? '-' : pixel == COLOR_BG ? ' ' : pixel == COLOR_TEXT ? 'o' : '?';
  }
  return slices;
}

// Every pixel of the ring, edges included
static std::vector<uint16_t> ringPixels() {
  // the places are found once: a distance for each of the 57600 pixels at each call made the test slow
  static std::vector<int> places;
  if (places.empty()) {
    for (int y = 0; y < 240; y++) {
      for (int x = 0; x < 240; x++) {
        if (hypot(x + 0.5 - 120.0, y + 0.5 - 120.0) > ARC_OUTER_RADIUS - ARC_WIDTH - 0.5) places.push_back(y * 240 + x);
      }
    }
  }
  std::vector<uint16_t> pixels(places.size());
  for (size_t i = 0; i < places.size(); i++) pixels[i] = frameBuffer[places[i]];
  return pixels;
}

// The rows, inside the ring
static std::vector<uint16_t> rowsPixels() {
  std::vector<uint16_t> pixels;
  for (int y = 40; y < 200; y++) pixels.insert(pixels.end(), frameBuffer + y * 240 + 50, frameBuffer + y * 240 + 190);
  return pixels;
}

// Watches every pixel on its way to the screen: how many times one lit a part of the ring while another part still had a slice at full brightness.
// The slices are seen by the pixel in the middle of each.
static int sliceAt[240 * 240];   // the slice whose middle is that pixel, from 1
static bool sliceLit[ARC_SEGMENTS];
static int partCount = 0, partsLitTogether = 0, partsWatched = 0;
static int partOf(int slice) { return ((slice + 1) * partCount - 1) / ARC_SEGMENTS; }
static void watchLitPart(int16_t x, int16_t y, uint16_t color) {
  const int slice = sliceAt[y * 240 + x] - 1;
  if (slice < 0) return;
  const bool comes = color == COLOR_ICON && !sliceLit[slice];
  sliceLit[slice] = color == COLOR_ICON;
  if (!comes) return;
  partsWatched++;
  for (int other = 0; other < ARC_SEGMENTS; other++) {
    if (sliceLit[other] && partOf(other) != partOf(slice)) { partsLitTogether++; return; }
  }
}
static void watchParts(int count) {
  partCount = count;
  const std::string now = ring();
  for (int k = 0; k < ARC_SEGMENTS; k++) {
    const double angle = (k + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
    sliceAt[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))] = k + 1;
    sliceLit[k] = now[k] == '#';
  }
  pixelSent() = watchLitPart;
}

static int changed(const std::string &a, const std::string &b) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i++) n += a[i] != b[i];
  return n;
}

static std::string repeated(char c, int n) { return std::string(n, c); }

// One arc from 12 o'clock over the faint circle, a progress arc or a gauge, with its dot at the tip (none on an empty ring). What the slices under
// the edge of the dot look like: test_arc_progress
static bool isArc(std::string shown, int lit) {
  std::string wanted = repeated('#', lit) + repeated('-', ARC_SEGMENTS - lit);
  if (ARC_DOT_SIZE > 0 && lit > 0) {
    if (shown[lit - 1] != 'o' || shown[lit % ARC_SEGMENTS] != 'o') return false;
    for (int k = 0; k < ARC_SEGMENTS; k++) {
      if (arcDotCovers(lit, k)) shown[k] = wanted[k] = 'o';
    }
  }
  return shown == wanted;
}

// Its slices, -1 if the ring is not such an arc
static int arcLength() {
  const std::string shown = ring();
  for (int lit = 0; lit <= ARC_SEGMENTS; lit++) {
    if (isArc(shown, lit)) return lit;
  }
  return -1;
}

// The first step of the fade of the exit: the faint circle and the dot are gone, nothing is at full brightness, what was lit is dimmed
static bool onlyLitFades() {
  const std::string slices = ring();
  return slices.find_first_of("#-o") == std::string::npos && slices.find('?') != std::string::npos;
}

// Long enough for the longest glide and for the fade of a part and of a row
static void settle(ScreenRig &sc) { pass(sc, (NAVIGATION_SETTLE_MS + FADE_OUT_MS + FADE_IN_MS) / 5 + 5); }

int main() {
  // ---- the parts, for every count: they follow each other from 12 o'clock, one slice of background after each, equal to a slice
  for (int count = 1; count <= PARAMETER_COUNT; count++) {
    for (int place = 0; place < count; place++) {
      ScreenRig sc;
      ready(sc);
      sc.setSettingsMode(true);
      sc.showSettingsParts(count, place);
      settle(sc);

      const std::string slices = ring();
      int at = 0, shortest = ARC_SEGMENTS, longest = 0;
      for (int part = 0; part < count; part++) {
        const char look = part == place ? '#' : '-';
        int length = 0;
        while (at < ARC_SEGMENTS && slices[at] == look) { at++; length++; }
        CHECK(at < ARC_SEGMENTS && slices[at] == ' ');   // the gap
        at++;
        shortest = length < shortest ? length : shortest;
        longest = length > longest ? length : longest;
      }
      CHECK(at == ARC_SEGMENTS && longest - shortest <= 1);
    }
  }

  // ---- the gauge: the whole circle, without a gap
  for (int part : {0, 1, 250, 500, 533, 999, SETTINGS_GAUGE_FULL}) {
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    sc.showSettingsGauge(part);
    settle(sc);
    const int lit = (int)floor((double)part * ARC_SEGMENTS / SETTINGS_GAUGE_FULL + 0.5);
    CHECK(isArc(ring(), lit));
  }

  // ---- the editor: how many parameters, the place of the selected one, by profile; CAL is one more, right after the volume
  {
    struct { uint8_t slot; int count; } cases[] = {{0, 7}, {2, 3}, {3, 4}};   // "Ascaso", "Manual" (warm, flush, temperature), "Time"
    for (auto &c : cases) {
      ParameterEditor editor;
      editor.begin(settings(c.slot));
      CHECK(editor.cycleCount() == c.count);
      if (!editor.volumeAvailable()) editor.select(editor.next());
      for (int place = 0; place < 2 * c.count; place++) {   // twice round
        CHECK(editor.cyclePlace() == place % c.count);
        editor.select(editor.next());
      }
      editor.offerCalibration(38);
      CHECK(editor.cycleCount() == c.count + 1);
    }
    ParameterEditor editor;
    editor.begin(settings());
    editor.offerCalibration(38);
    editor.select(editor.next());
    CHECK(editor.active() == PARAMETER_CALIBRATION && editor.cyclePlace() == 1);
    editor.withdrawCalibration();
    editor.select(PARAMETER_PREINFUSION);
    CHECK(editor.cycleCount() == 7 && editor.cyclePlace() == 1);
    while (editor.adjust(-1, false)) {}   // the pre-infusion off: no wait
    CHECK(editor.cycleCount() == 6);
  }

  // ---- the gauge of each parameter: empty at the lowest value adjust() gives, full at the highest, and never back on the way up
  for (uint8_t slot : {0, 3}) {
    for (int p = 0; p < PARAMETER_COUNT; p++) {
      ParameterEditor editor;
      editor.begin(settings(slot));
      editor.offerCalibration(38);
      editor.select((ActiveParameter)p);
      while (editor.adjust(-1, false)) {}
      CHECK(editor.gaugePart() == 0);
      int last = 0, clicks = 0;
      while (editor.adjust(1, false)) {
        CHECK(editor.gaugePart() > last);   // each click is seen
        last = editor.gaugePart();
        clicks++;
      }
      CHECK(clicks > 0 && last == SETTINGS_GAUGE_FULL);
    }
  }
  {
    ParameterEditor editor;
    editor.begin(settings());
    const auto partAt = [&](ActiveParameter parameter, int16_t Settings::*field, int16_t value) {
      Settings s = settings();
      s.*field = value;
      editor.replace(s);
      editor.select(parameter);
      return editor.gaugePart();
    };
    CHECK(partAt(PARAMETER_VOLUME, &Settings::volume, 33) == 333);
    CHECK(partAt(PARAMETER_WARM, &Settings::warm, 65) == 500);                                    // 30 to 100 ml
    CHECK(partAt(PARAMETER_FLOW_LIMIT, &Settings::flowLimit, 20) == 250);                         // 2.0 of 8.0 ml/s
    CHECK(partAt(PARAMETER_PRESSURE, &Settings::pressureBar, 6) == 500);                          // 3 to 9 bar
    CHECK(editor.adjust(20, false) && editor.settings().pressureBar == PRESSURE_TARGET_MAX_BAR && !editor.adjust(1, false));
    CHECK(editor.adjust(-20, false) && editor.settings().pressureBar == PRESSURE_TARGET_MIN_BAR && !editor.adjust(-1, false));
    CHECK(partAt(PARAMETER_PREINFUSION, &Settings::preinfusion, PREINFUSION_AUTO) == 1000 / 51);  // the first notch after Off
    // the temperature of the coffee stays between its limits, however fast the turn; the steaming one does not have them
    CHECK(partAt(PARAMETER_TEMPERATURE, &Settings::temperature, 93) == 533);
    CHECK(editor.adjust(20, false) && editor.settings().temperature == BREWING_TEMPERATURE_MAX && !editor.adjust(1, false));
    CHECK(editor.adjust(-40, false) && editor.settings().temperature == BREWING_TEMPERATURE_MIN && !editor.adjust(-1, false));
    CHECK(partAt(PARAMETER_TEMPERATURE, &Settings::steamingTemperature, 135) == 533);
    CHECK(editor.adjust(50, true) && editor.settings().steamingTemperature == TEMPERATURE_MAX && editor.settings().temperature == 93);
    CHECK(editor.adjust(-90, true) && editor.settings().steamingTemperature == 60 && editor.settings().temperature == 93);
  }

  // ---- a click of the navigation: in two passes, the two parts concerned only
  {
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 2);
    settle(sc);
    const std::string before = ring();
    sc.showSettingsParts(7, 3);
    pass(sc);
    CHECK(ring().substr(3 * ARC_SEGMENTS / 7, 33) == repeated('-', 33) && ring().substr(2 * ARC_SEGMENTS / 7, 33) == repeated('?', 33));   // the old one is dimmed...
    pass(sc);
    CHECK(ring().substr(3 * ARC_SEGMENTS / 7, 33) == repeated('#', 33));   // ...then the new one is lit, in the very next pass
    settle(sc);
    const std::string after = ring();
    const int first = 2 * ARC_SEGMENTS / 7, last = 4 * ARC_SEGMENTS / 7;
    CHECK(after.substr(0, first) == before.substr(0, first) && after.substr(last) == before.substr(last));
    CHECK(abs(std::count(after.begin(), after.end(), '#') - std::count(before.begin(), before.end(), '#')) <= 1 && after != before);
    sc.showSettingsParts(7, 2);
    settle(sc);
    CHECK(ring() == before);
  }

  // ---- the entry: the ring filled by the hold becomes the parts in one pass; the exit lets what is lit fade out (below);
  // an extraction started from the mode has its arc right after
  {
    ScreenRig sc;
    ready(sc);
    const std::vector<uint16_t> none = ringPixels();
    sc.showHoldArc(0.95f);
    pass(sc, 40);
    CHECK(isArc(ring(), 228));
    sc.clearHoldArc();
    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 0);
    pass(sc);
    const std::string parts = ring();
    CHECK(std::count(parts.begin(), parts.end(), ' ') == 7 && std::count(parts.begin(), parts.end(), '#') == 33);
    sc.setSettingsMode(false);
    pass(sc);
    CHECK(onlyLitFades());
    settle(sc);
    CHECK(ringPixels() == none);

    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 0);
    settle(sc);
    CHECK(ring() == parts);
    sc.showSettingsGauge(700);
    pass(sc, 20);   // in the middle of a glide
    sc.setSettingsMode(false);
    sc.showArcProgress(0.04f);
    pass(sc);
    CHECK(ringPixels() == none);
    pass(sc);
    CHECK(isArc(ring(), 9));
  }

  // ---- a click: the new part is lit at once, the one that was left fades out, alone, its first step drawn before the new one is lit, and never in the pass of a frame of a row
  {
    const auto brightness = [](int slice) {   // the green of the pixel in the middle of a slice, in the 64 levels of the screen
      const double angle = (slice + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
      return (frameBuffer[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))] >> 5) & 0x3F;
    };
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    sc.showSettingsRing(false);
    settle(sc);
    const int lit = brightness(10), faint = brightness(50);

    for (int click = 0; click < 7; click++) {
      const int old = (2 * sc.editor.cyclePlace() + 1) * ARC_SEGMENTS / sc.editor.cycleCount() / 2;   // the middle of the part that is left
      sc.moveSelection(1);
      sc.showSettingsRing(false);
      const int count = sc.editor.cycleCount(), place = sc.editor.cyclePlace();
      const int first = place * ARC_SEGMENTS / count, last = (place + 1) * ARC_SEGMENTS / count, middle = (first + last) / 2;
      pass(sc);
      const unsigned long start = t;
      int oldBefore = brightness(old), frames = 0;
      CHECK(brightness(middle) == faint && oldBefore < lit && oldBefore > (lit + faint) / 2);
      pass(sc);
      CHECK(brightness(middle) == lit && brightness(old) == oldBefore);
      unsigned long partOver = 0, lastFrame = start;
      int lastStep = lit;
      while (t - start < SETTINGS_RING_FADE_MS + 200) {
        const std::vector<uint16_t> text = rowsPixels(), circle = ringPixels();
        screenTraffic() = ScreenTraffic();
        pass(sc);
        CHECK(brightness(middle) == lit && !(ringPixels() != circle && rowsPixels() != text));
        for (int part = 0; part < count; part++) {
          if (part != place && part != (place + count - 1) % count) CHECK(ring()[part * ARC_SEGMENTS / count + 5] == '-');
        }
        const int oldNow = brightness(old);
        CHECK(oldNow <= oldBefore);
        CHECK(screenTraffic().bursts <= 1 || ringPixels() == circle);
        if (oldNow != oldBefore) {   // no pause and no jump, up to the end: a step every frame, none larger than the one before
          CHECK(t - lastFrame <= FADE_FRAME_MS + 10 && oldBefore - oldNow <= lastStep + 1);
          lastStep = oldBefore - oldNow;
          lastFrame = t;
        }
        oldBefore = oldNow;
        frames += ringPixels() != circle;
        if (oldNow == faint && partOver == 0) partOver = t - start;
        if (oldNow != faint) CHECK(sc.animating());   // (no writing of the data flash meanwhile)
      }
      CHECK(ring().substr(first, last - 1 - first) == repeated('#', last - 1 - first));
      CHECK(frames >= 5 && frames <= 20 && oldBefore == faint && partOver >= SETTINGS_RING_FADE_MS / 2);
      CHECK(partOver <= SETTINGS_RING_FADE_MS);
    }

    // a fast turn: the part reached is lit, the one just left is in its fade, all the others are faint
    for (int click = 0; click < 20; click++) {
      sc.moveSelection(1);
      sc.showSettingsRing(false);
      pass(sc, 8);
      const std::string slices = ring();
      const int count = sc.editor.cycleCount(), place = sc.editor.cyclePlace();
      for (int part = 0; part < count; part++) {
        const bool left = part == (place + count - 1) % count;
        CHECK(slices[part * ARC_SEGMENTS / count + 5] == (part == place ? '#' : left ? '?' : '-'));
      }
    }
    settle(sc);
    CHECK(ring().find_first_of("?o") == std::string::npos);

    // back in the middle of a fade: that part is lit at once, and the other one is in its fade already
    const auto middleOf = [&](int part) { const int count = sc.editor.cycleCount(); return (2 * (part % count) + 1) * ARC_SEGMENTS / count / 2; };
    const int from = sc.editor.cyclePlace();
    sc.moveSelection(1);
    sc.showSettingsRing(false);
    pass(sc, 30);
    CHECK(brightness(middleOf(from)) > faint && brightness(middleOf(from)) < lit);
    sc.moveSelection(-1);
    sc.showSettingsRing(false);
    pass(sc, 2);
    CHECK(brightness(middleOf(from)) == lit && brightness(middleOf(from + 1)) < lit && brightness(middleOf(from + 1)) > faint);
    settle(sc);
    CHECK(brightness(middleOf(from)) == lit && brightness(middleOf(from + 1)) == faint);
  }

  // ---- the exit (asked and validated by the user 2026-12-24). What is lit fades out alone, step by step, a drawing of the ring never in the
  // pass of a row; the ring is empty within SETTINGS_RING_FADE_MS. What starts, or the mode entered again, ends the fade at once
  for (bool editing : {false, true}) {
    enum After { NOTHING, START, START_LATER, AGAIN };
    for (After after : {NOTHING, START, START_LATER, AGAIN}) {
      ScreenRig sc;
      ready(sc);
      const std::vector<uint16_t> none = ringPixels();
      sc.setSettingsMode(true);
      sc.moveSelection(-1);   // the temperature: the rows change at the exit
      const auto stay = [&] { for (int i = 0; i < 400; i++) { sc.showSettingsRing(editing); pass(sc); } };
      stay();
      const std::vector<uint16_t> inMode = ringPixels();
      const std::string lit = ring();
      const size_t middle = editing ? 40 : lit.find('#') + 10;
      CHECK(lit[middle] == '#');

      const auto level = [&] {
        const double angle = (middle + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
        return (frameBuffer[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))] >> 5) & 0x3F;
      };
      int before = level(), frames = 0;
      sc.setSettingsMode(false);
      sc.selectVolume();
      if (after == START) {
        sc.showExtractionStarted();
        pass(sc);
        CHECK(ringPixels() == none);
        continue;
      }

      const unsigned long start = t;
      while (ringPixels() != none && t - start < 1000) {
        const std::vector<uint16_t> text = rowsPixels(), circle = ringPixels();
        sc.showHeaterState((t / 5) % 4 < 2);   // something of the rows is drawn in every other pass, also when a frame of the ring is due
        pass(sc);
        CHECK(level() <= before && !(ringPixels() != circle && rowsPixels() != text));
        CHECK(ring().find_first_of("#-o") == std::string::npos && (sc.animating() || ringPixels() == none));
        frames += ringPixels() != circle;
        before = level();
        if (after != NOTHING && t - start >= 60) break;
      }
      if (after == NOTHING) {
        CHECK(frames >= 5 && frames <= 11 && t - start >= SETTINGS_RING_FADE_MS / 2 && t - start <= SETTINGS_RING_FADE_MS);
      } else if (after == START_LATER) {
        sc.showExtractionStarted();
        pass(sc);
        CHECK(ringPixels() == none);
      } else {
        sc.setSettingsMode(true);
        sc.moveSelection(-1);
        stay();
        CHECK(ringPixels() == inMode);
      }
    }
  }

  // ---- two parts are never at full brightness, at any pixel sent to the screen (asked by the user 2026-12-24), whatever the time between two
  // clicks and their way, also when a click comes between the two passes of the one before
  {
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    sc.showSettingsRing(false);
    settle(sc);
    watchParts(sc.editor.cycleCount());
    for (int gap = 1; gap <= 60; gap++) {
      for (int steps : {1, 1, -1, 2, -1, -1, 3}) {
        sc.moveSelection(steps);
        for (int i = 0; i < gap; i++) {
          sc.showSettingsRing(false);
          t++;
          sc.update(t);
        }
      }
      sc.showSettingsRing(false);
      settle(sc);
      const std::string slices = ring();
      CHECK(std::count(slices.begin(), slices.end(), '#') >= 32 && slices.find_first_of("?o") == std::string::npos);
    }
    pixelSent() = nullptr;
    CHECK(partsLitTogether == 0 && partsWatched > 400);
  }

  // ---- the gauge: the faint circle at once and nothing lit when an edit starts, then up to the value in SETTINGS_RING_GLIDE_MS; the same time
  // for each change, from where it is, both ways, whatever the length of a pass
  {
    for (int passMs : {1, 5, 10}) {
      ScreenRig sc;
      ready(sc);
      sc.setSettingsMode(true);
      const auto go = [&](int target, unsigned long ms) {   // towards "target" slices, for that time at most; returns the time it took
        sc.showSettingsGauge(target * SETTINGS_GAUGE_FULL / ARC_SEGMENTS);
        const unsigned long start = t;
        for (int now = arcLength(); now != target && t - start < ms;) {
          const int before = now;
          t += passMs;
          sc.update(t);
          now = arcLength();
          CHECK(now >= 0);   // one arc from 12 o'clock at any moment, its dot at the tip
          CHECK(abs(now - before) <= ARC_SEGMENTS_PER_UPDATE && (now - before) * (target - before) >= 0);
        }
        return (int)(t - start);
      };
      const auto onTime = [&](int took) { return took <= (int)SETTINGS_RING_GLIDE_MS + passMs && took >= (int)SETTINGS_RING_GLIDE_MS - passMs; };

      for (int target : {120, 216}) {   // each edit starts from 0
        sc.showSettingsParts(7, 2);
        pass(sc);
        sc.showSettingsGauge(target * SETTINGS_GAUGE_FULL / ARC_SEGMENTS);
        sc.update(t);
        CHECK(arcLength() == 0);
        CHECK(onTime(go(target, 2000)));
      }
      CHECK(onTime(go(24, 2000)));
      CHECK(onTime(go(30, 2000)));
      CHECK(onTime(go(29, 2000)));
      go(210, 100);
      const int middle = arcLength();
      CHECK(abs(middle - 29 - 181 * 100 / (int)SETTINGS_RING_GLIDE_MS) <= 10);
      CHECK(onTime(go(24, 2000)));                    // turned back in the middle: from there
      t += 60000;
      sc.update(t);
      CHECK(onTime(go(120, 2000)));                   // after a rest of any length, no jump
      sc.showSettingsGauge(SETTINGS_GAUGE_FULL);
      t += 400;                                       // a very long pass in a glide: its share only
      sc.update(t);
      CHECK(arcLength() == 120 + ARC_SEGMENTS_PER_UPDATE);
    }
  }

  // ---- over a result with its graph: the mode is entered, the temperature reached (its row takes the place of the graph), the mode left. The
  // ring fades out first, a graph that comes back never meets it, and the screen ends as it was
  for (int steps : {0, -1, 2}) {
    ScreenRig sc;
    ready(sc);
    static uint8_t tenths[60];
    PressureCurve curve;
    curve.tenths = tenths;
    for (curve.count = 0; curve.count < 60; curve.count++) tenths[curve.count] = curve.count < 50 ? curve.count * 2 : 20;
    curve.total = curve.count;
    sc.showPressureGraph(curve);
    pass(sc, 400);
    const std::vector<uint16_t> rest(frameBuffer, frameBuffer + 240 * 240);
    CHECK(ring() == repeated(' ', ARC_SEGMENTS));
    sc.setSettingsMode(true);
    if (steps != 0) sc.moveSelection(steps);
    for (int i = 0; i < 400; i++) {
      sc.showSettingsRing(false);
      pass(sc);
    }
    CHECK(rest != std::vector<uint16_t>(frameBuffer, frameBuffer + 240 * 240));
    sc.setSettingsMode(false);
    sc.selectVolume();
    pass(sc);
    CHECK(onlyLitFades());
    const auto dottedLine = [] { return frameBuffer[(GRAPH_Y + GRAPH_HEIGHT - 27) * 240 + GRAPH_X + 8] != COLOR_BG; };   // left of the thermometer
    CHECK(dottedLine() == (steps != -1));   // (the temperature has taken the place of the graph)
    for (int i = 0; i < 400; i++) {
      pass(sc);
      if (steps == -1 && dottedLine()) CHECK(ring() == repeated(' ', ARC_SEGMENTS));
    }
    CHECK(dottedLine());
    CHECK(rest == std::vector<uint16_t>(frameBuffer, frameBuffer + 240 * 240));

    // an arc that ends with a new graph (a flush, an extraction): erased first, in one pass, the graph in a later one
    sc.showArcProgress(0.8f);
    pass(sc, 60);
    const auto graphPixels = [] { return std::vector<uint16_t>(frameBuffer + GRAPH_Y * 240, frameBuffer + (GRAPH_Y + GRAPH_HEIGHT) * 240); };
    sc.clearArc();
    tenths[10] = 90;
    curve.count = 59;
    curve.version = newCurveVersion();
    sc.showPressureGraph(curve);
    const std::vector<uint16_t> before = graphPixels();
    pass(sc);
    CHECK(ring() == repeated(' ', ARC_SEGMENTS));
    bool same = true;   // (the ring crosses these lines: only what is inside it counts)
    const std::vector<uint16_t> after = graphPixels();
    for (size_t i = 0; i < after.size(); i++) same = same && (after[i] == before[i] || hypot(i % 240 - 119.5, i / 240 + GRAPH_Y - 119.5) > CONTENT_RADIUS);
    CHECK(same);
    pass(sc);
    CHECK(graphPixels() != after);
  }

  // ---- no long pass: from each parameter, the entry, the navigation, an edit, and the exit from both. A pass draws the whole
  // ring, or the rows with a few slices, never both
  {
    long ringPixelsMost = 0, ringWindowsMost = 0, rowsPixelsMost = 0, rowsWindowsMost = 0;
    const auto passes = [&](ScreenRig &sc, int count, bool mode, bool editing) {
      for (int i = 0; i < count; i++) {
        sc.setSettingsMode(mode);
        if (mode) sc.showSettingsRing(editing);
        const std::string before = ring();
        const std::vector<uint16_t> text = rowsPixels(), circle = ringPixels();
        screenTraffic() = ScreenTraffic();
        pass(sc);
        // (a frame of a cross-fade is of the ring too: with the 3 parts of "Manual" it is two thirds of it)
        const bool whole = changed(before, ring()) > ARC_SEGMENTS_PER_UPDATE || (!editing && ringPixels() != circle && rowsPixels() == text);
        long &pixels = whole ? ringPixelsMost : rowsPixelsMost, &windows = whole ? ringWindowsMost : rowsWindowsMost;
        pixels = max(pixels, screenTraffic().pixels);
        windows = max(windows, screenTraffic().windows);
        if (whole) CHECK(screenTraffic().bursts <= 1);
      }
    };
    for (uint8_t slot : {0, 2}) {
      for (int steps = 0; steps < 8; steps++) {
        for (bool editing : {false, true}) {
          ScreenRig sc;
          sc.begin(settings(slot));
          sc.finishWelcome();
          pass(sc, 400);
          if (slot == 0) sc.offerCalibration(38);
          sc.showHoldArc(0.95f);
          pass(sc, 40);
          sc.clearHoldArc();

          sc.selectVolume();             // the entry, as UserInterface::toggleSettingsMode()
          if (!sc.editor.volumeAvailable()) sc.selectNextParameter();
          passes(sc, 60, true, false);
          for (int i = 0; i < steps; i++) {
            sc.moveSelection(1);
            passes(sc, 150, true, false);
          }
          if (editing) {
            passes(sc, 300, true, true);
            sc.adjustActiveParameter(1);
            passes(sc, 300, true, true);
          }
          sc.setSettingsMode(false);
          sc.selectVolume();             // the exit, as UserInterface::leaveSettingsMode()
          passes(sc, 1, false, false);
          CHECK(onlyLitFades());
          passes(sc, 60, false, false);
          CHECK(ring() == repeated(' ', ARC_SEGMENTS));
        }
      }
    }
    CHECK(ringPixelsMost <= RING_PIXELS_MAX && ringWindowsMost <= RING_WINDOWS_MAX);
    CHECK(rowsPixelsMost <= ROWS_PIXELS_MAX && rowsWindowsMost <= ROWS_WINDOWS_MAX);
  }

  // ---- the property: whatever comes, at any moment of a glide or of a fade, the ring ends as a fresh screen draws it
  for (int round = 0; round < 150; round++) {
    ScreenRig sc;
    ready(sc);
    int count = 7, place = 0, part = -1;
    sc.setSettingsMode(true);
    sc.showSettingsParts(count, place);
    for (int k = rand() % 8; k >= 0; k--) {
      for (int i = rand() % 25; i > 0; i--) {
        pass(sc);
      }
      switch (rand() % 4) {
        case 0: part = rand() % (SETTINGS_GAUGE_FULL + 1); break;
        case 1: part = -1; count = 3 + rand() % 6; place = rand() % count; break;
        case 2: part = -1; place = (place + 1) % count; break;
        default:   // out of the mode and in again
          sc.setSettingsMode(false);
          pass(sc, rand() % 3);
          sc.setSettingsMode(true);
          break;
      }
      if (part >= 0) sc.showSettingsGauge(part); else sc.showSettingsParts(count, place);
    }
    settle(sc);
    const std::vector<uint16_t> incremental = ringPixels();

    ScreenRig fresh;
    ready(fresh);
    fresh.setSettingsMode(true);
    if (part >= 0) fresh.showSettingsGauge(part); else fresh.showSettingsParts(count, place);
    settle(fresh);
    CHECK(incremental == ringPixels());
    drawNewScreen(fresh);   // the whole screen drawn again in the mode: the ring comes complete with it
    CHECK(incremental == ringPixels());
  }

  CHECK(unfinishedWindows() == 0);
  if (fails == 0) printf("test_settings_ring: ALL OK\n");
  return fails ? 1 : 0;
}
