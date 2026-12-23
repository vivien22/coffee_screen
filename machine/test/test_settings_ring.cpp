// The ring of the settings mode (decided by the user 2026-12-23): one part per parameter in the navigation, the one of the parameter reached
// lit, a gauge of the value in the edit, and every change swept a few slices at a time. Read from the pixels: the real ScreenController and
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
// exit erased the whole ring, 462 windows, in the pass that draws the three rows again). On the board a window costs about as much as 50
// pixels. What is left is the three rows drawn at the exit; the ring alone has its share, measured in the passes where the rows are still.
static const long PASS_PIXELS_MAX = 19500, PASS_WINDOWS_MAX = 260;
static const long RING_PIXELS_MAX = 400, RING_WINDOWS_MAX = 60;

// The slices of the ring as the eye sees them, from the pixel in the middle of each: '#' lit, '-' faint, ' ' the background, '?' anything else
static std::string ring() {
  static uint16_t faint = 0;
  if (faint == 0) {   // the look of the faint circle, taken from the circle itself
    const std::vector<uint16_t> screen(frameBuffer, frameBuffer + 240 * 240);
    drawArcTrack();
    faint = frameBuffer[(int)(120 - (ARC_OUTER_RADIUS - ARC_WIDTH / 2)) * 240 + 120];
    std::copy(screen.begin(), screen.end(), frameBuffer);
  }
  std::string slices;
  for (int k = 0; k < ARC_SEGMENTS; k++) {
    const double angle = (k + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
    const uint16_t pixel = frameBuffer[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))];
    slices += pixel == COLOR_ICON ? '#' : pixel == faint ? '-' : pixel == COLOR_BG ? ' ' : '?';
  }
  return slices;
}

// Every pixel of the ring, edges included
static std::vector<uint16_t> ringPixels() {
  std::vector<uint16_t> pixels;
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      if (hypot(x + 0.5 - 120.0, y + 0.5 - 120.0) > ARC_OUTER_RADIUS - ARC_WIDTH - 0.5) pixels.push_back(frameBuffer[y * 240 + x]);
    }
  }
  return pixels;
}

static int changed(const std::string &a, const std::string &b) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i++) n += a[i] != b[i];
  return n;
}

static std::string repeated(char c, int n) { return std::string(n, c); }

// Passes until the ring no longer changes: each draws its share at most. Returns how many it took.
static int sweepToEnd(ScreenRig &sc) {
  int passes = 0;
  for (int quiet = 0; quiet < 3 && passes < 200;) {
    const std::string before = ring();
    pass(sc);
    const int n = changed(before, ring());
    CHECK(n <= ARC_SEGMENTS_PER_UPDATE);
    quiet = n == 0 ? quiet + 1 : 0;
    passes += n > 0;
  }
  return passes;
}

int main() {
  // ---- the parts, for every count: they follow each other from 12 o'clock, one slice of background after each, equal to a slice
  for (int count = 1; count <= PARAMETER_COUNT; count++) {
    for (int place = 0; place < count; place++) {
      ScreenRig sc;
      ready(sc);
      sc.setSettingsMode(true);
      sc.showSettingsParts(count, place);
      sweepToEnd(sc);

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
    sweepToEnd(sc);
    const int lit = (int)floor((double)part * ARC_SEGMENTS / SETTINGS_GAUGE_FULL + 0.5);
    CHECK(ring() == repeated('#', lit) + repeated('-', ARC_SEGMENTS - lit));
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
    CHECK(partAt(PARAMETER_PREINFUSION, &Settings::preinfusion, PREINFUSION_AUTO) == 1000 / 51);  // the first notch after Off
    // the temperature of the coffee stays between its limits, however fast the turn; the steaming one does not have them
    CHECK(partAt(PARAMETER_TEMPERATURE, &Settings::temperature, 93) == 533);
    CHECK(editor.adjust(20, false) && editor.settings().temperature == BREWING_TEMPERATURE_MAX && !editor.adjust(1, false));
    CHECK(editor.adjust(-40, false) && editor.settings().temperature == BREWING_TEMPERATURE_MIN && !editor.adjust(-1, false));
    CHECK(partAt(PARAMETER_TEMPERATURE, &Settings::steamingTemperature, 135) == 533);
    CHECK(editor.adjust(50, true) && editor.settings().steamingTemperature == TEMPERATURE_MAX && editor.settings().temperature == 93);
    CHECK(editor.adjust(-90, true) && editor.settings().steamingTemperature == 60 && editor.settings().temperature == 93);
  }

  // ---- a click of the navigation touches the two parts concerned only, in several passes; the edit and back are swept over the whole ring
  {
    ScreenRig sc;
    ready(sc);
    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 2);
    sweepToEnd(sc);
    const std::string before = ring();
    sc.showSettingsParts(7, 3);
    const int first = 2 * ARC_SEGMENTS / 7, last = 4 * ARC_SEGMENTS / 7;
    for (int i = 0; i < 30; i++) {
      pass(sc);
      const std::string now = ring();
      CHECK(now.substr(0, first) == before.substr(0, first) && now.substr(last) == before.substr(last));
    }
    sc.showSettingsParts(7, 2);
    CHECK(sweepToEnd(sc) == 6 && ring() == before);     // 2 x 34 slices, 12 per pass: no glide

    sc.showSettingsGauge(500);
    pass(sc);
    CHECK(ring().substr(130) == before.substr(130));   // it starts from 12 o'clock
    CHECK(sweepToEnd(sc) >= 5);
    sc.showSettingsGauge(510);                          // a click of the value: only what it adds
    CHECK(sweepToEnd(sc) <= 2);
    sc.showSettingsParts(7, 2);
    sweepToEnd(sc);
    CHECK(ring() == before);
  }

  // ---- the entry: the ring filled by the hold is swept into the parts, nothing blank on the way; the exit erases the ring
  {
    ScreenRig sc;
    ready(sc);
    const std::vector<uint16_t> none = ringPixels();
    sc.showHoldArc(0.95f);
    pass(sc, 40);
    const std::string held = ring();
    CHECK(held == repeated('#', 228) + repeated('-', 12));
    sc.clearHoldArc();
    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 0);
    for (int i = 0; i < 125; i++) {
      const std::string before = ring();
      pass(sc);
      const std::string now = ring();
      int blank = 0;
      for (char c : now) blank += c == ' ';
      CHECK(changed(before, now) <= ARC_SEGMENTS_PER_UPDATE && blank <= 7);
    }
    sc.setSettingsMode(false);
    CHECK(abs(sweepToEnd(sc) * 5 - (int)SETTINGS_RING_TURN_MS) <= 15);   // (the gaps between the parts are blank already)
    CHECK(ringPixels() == none);
    // an extraction started from the mode: its arc comes once the ring of the mode is gone
    sc.setSettingsMode(true);
    sc.showSettingsParts(7, 6);
    sweepToEnd(sc);
    sc.setSettingsMode(false);
    sc.showArcProgress(0.5f);
    pass(sc, SETTINGS_RING_TURN_MS / 5 + 25);
    CHECK(ring() == repeated('#', 120) + repeated('-', 120));
  }

  // ---- the glide of the gauge: a constant speed, whatever the length of a pass; it turns back where it is; a pass has its share at most
  {
    const auto lit = [] { const std::string now = ring(); return (int)std::count(now.begin(), now.end(), '#'); };
    const auto gauge = [](int slices) { return repeated('#', slices) + repeated('-', ARC_SEGMENTS - slices); };
    for (int passMs : {1, 5, 13, 25}) {
      ScreenRig sc;
      ready(sc);
      sc.setSettingsMode(true);
      sc.showSettingsGauge(0);
      sweepToEnd(sc);
      const auto go = [&](int target, unsigned long ms) {   // towards "target" slices, for that time at most; returns the time it took
        sc.showSettingsGauge(target * SETTINGS_GAUGE_FULL / ARC_SEGMENTS);
        const unsigned long start = t;
        while (lit() != target && t - start < ms) {
          const int before = lit();
          t += passMs;
          sc.update(t);
          CHECK(ring() == gauge(lit()));   // one arc from 12 o'clock at any moment, on the way up and on the way down
          CHECK(abs(lit() - before) <= ARC_SEGMENTS_PER_UPDATE && (lit() - before) * (target - before) >= 0);
        }
        return (int)(t - start);
      };
      const auto expected = [](int slices) { return slices * (int)SETTINGS_RING_TURN_MS / ARC_SEGMENTS; };
      CHECK(abs(go(ARC_SEGMENTS, 2000) - expected(ARC_SEGMENTS)) <= passMs + 3);   // (3 ms: a slice begun)
      CHECK(abs(go(96, 2000) - expected(ARC_SEGMENTS - 96)) <= passMs + 3);
      go(216, 200);                                                                // turned back in the middle
      const int middle = lit();
      CHECK(abs(middle - 96 - 80) <= 11);
      CHECK(abs(go(24, 2000) - expected(middle - 24)) <= passMs + 3);
      CHECK(go(30, 2000) <= expected(6) + passMs + 3);                             // after a rest of any length, no jump
      t += 60000;
      sc.update(t);
      CHECK(abs(go(120, 2000) - expected(90)) <= passMs + 3);
      t += 400;                                                                    // a very long pass in a glide: its share only
      sc.showSettingsGauge(SETTINGS_GAUGE_FULL);
      sc.update(t);
      CHECK(lit() == 120 + ARC_SEGMENTS_PER_UPDATE);
    }
  }

  // ---- over a result with its graph: the mode is entered, the temperature reached (its row takes the place of the graph), the mode left. The
  // graph does not wait for the ring to be swept away, neither touches the other, and the screen ends as it was
  for (int steps : {0, -1, 2}) {
    ScreenRig sc;
    ready(sc);
    static uint8_t tenths[60];
    PressureCurve curve;
    curve.tenths = tenths;
    for (curve.count = 0; curve.count < 60; curve.count++) tenths[curve.count] = curve.count < 50 ? curve.count * 2 : 20;
    sc.showPressureGraph(curve, curve.count);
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
    pass(sc, 400);
    CHECK(rest == std::vector<uint16_t>(frameBuffer, frameBuffer + 240 * 240));

    // an arc that ends with a new graph (a flush, an extraction): erased first, in one pass, the graph in a later one
    sc.showArcProgress(0.8f);
    pass(sc, 60);
    const auto graphPixels = [] { return std::vector<uint16_t>(frameBuffer + 44 * 240, frameBuffer + 80 * 240); };
    sc.clearArc();
    tenths[10] = 90;
    curve.count = 59;
    sc.showPressureGraph(curve, 60);
    const std::vector<uint16_t> before = graphPixels();
    pass(sc);
    CHECK(ring() == repeated(' ', ARC_SEGMENTS));
    bool same = true;   // (the ring crosses these lines: only what is inside it counts)
    const std::vector<uint16_t> after = graphPixels();
    for (size_t i = 0; i < after.size(); i++) same = same && (after[i] == before[i] || hypot(i % 240 - 119.5, i / 240 + 44 - 119.5) > GRAPH_RADIUS);
    CHECK(same);
    pass(sc);
    CHECK(graphPixels() != after);
  }

  // ---- no long pass: from each parameter, the navigation, an edit with its blinking, and the exit from both
  {
    long pixels = 0, windows = 0;   // the most of a pass
    const auto passes = [&](ScreenRig &sc, int count, bool mode, bool editing) {
      for (int i = 0; i < count; i++) {
        screenTraffic() = ScreenTraffic();
        sc.setSettingsMode(mode);
        sc.setSettingsBlink(mode && editing);
        if (mode) sc.showSettingsRing(editing);
        pass(sc);
        pixels = max(pixels, screenTraffic().pixels);
        windows = max(windows, screenTraffic().windows);
      }
    };
    for (int steps = 0; steps < 8; steps++) {
      for (bool editing : {false, true}) {
        ScreenRig sc;
        ready(sc);
        sc.offerCalibration(38);
        sc.showHoldArc(0.95f);
        pass(sc, 40);
        sc.clearHoldArc();

        passes(sc, 130, true, false);   // the entry: the ring alone
        CHECK(pixels <= RING_PIXELS_MAX && windows <= RING_WINDOWS_MAX);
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
        screenTraffic() = ScreenTraffic();
        sc.selectVolume();              // the exit, as UserInterface::leaveSettingsMode()
        passes(sc, 1, false, false);
        CHECK(pixels <= PASS_PIXELS_MAX && windows <= PASS_WINDOWS_MAX);
        pixels = windows = 0;
        passes(sc, 150, false, false);  // the rest of the sweep: the ring alone
        CHECK(pixels <= RING_PIXELS_MAX && windows <= RING_WINDOWS_MAX);
        CHECK(ring() == repeated(' ', ARC_SEGMENTS));
        pixels = windows = 0;
      }
    }
  }

  // ---- the property: whatever comes, at any moment of a sweep, the ring ends as a fresh screen draws it
  for (int round = 0; round < 150; round++) {
    ScreenRig sc;
    ready(sc);
    int count = 7, place = 0, part = -1;
    sc.setSettingsMode(true);
    sc.showSettingsParts(count, place);
    for (int k = rand() % 8; k >= 0; k--) {
      for (int i = rand() % 25; i > 0; i--) {
        const std::string before = ring();
        pass(sc);
        CHECK(changed(before, ring()) <= ARC_SEGMENTS_PER_UPDATE);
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
    sweepToEnd(sc);
    const std::vector<uint16_t> incremental = ringPixels();

    ScreenRig fresh;
    ready(fresh);
    fresh.setSettingsMode(true);
    if (part >= 0) fresh.showSettingsGauge(part); else fresh.showSettingsParts(count, place);
    sweepToEnd(fresh);
    CHECK(incremental == ringPixels());
    drawNewScreen(fresh);   // the whole screen drawn again in the mode: the ring comes complete with it
    CHECK(incremental == ringPixels());
  }

  if (fails == 0) printf("test_settings_ring: ALL OK\n");
  return fails ? 1 : 0;
}
