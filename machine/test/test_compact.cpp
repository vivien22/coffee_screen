// The top of the screen with the pressure transducer: the graph in live and its row of values during an extraction, the graph of the result, the
// temperature row at rest, during a flush and during a warm up. Property: whatever the history (the pressure, the temperature, a probe fault, the
// heater, the layout going in and out), the picture is the one a fresh screen draws for the final state. The real ScreenController and
// Display.cpp draw into the frame buffer of the GFX stub.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/display/ScreenController.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "ScreenControllerTestAccess.h"   // drawNewScreen() (a fresh profile screen), durationSizeFor()
#include "src/user/display/Display.h"
#include "src/user/display/DisplayText.h"   // mixColors()
#include "src/user/display/Layout.h"
#include "TestSupport.h"

uint16_t frameBuffer[240 * 240];

static Settings settings() {
  Settings s = {}; s.profile = profileIndexOfSlot(0);
  s.temperature = 93; s.volume = 40; s.preinfusion = 10; s.preinfusionWait = 5; s.flush = 5; s.flowLimit = 0;
  s.loss = DEFAULT_LOSS_ML; s.steamingTemperature = 135;
  return s;
}

static void run(ScreenRig &sc, int passes) {
  for (int i = 0; i < passes; i++) {
    t += 10;
    sc.update(t);
  }
}

static void settle(ScreenRig &sc) {
  for (int i = 0; i < 300 && sc.animating(); i++) run(sc, 1);
  run(sc, 5);
}

// Only the inside of the ring of the progress arc counts (the ring is not part of this test)
typedef std::vector<uint16_t> Picture;
static Picture snapshot() {
  Picture p(frameBuffer, frameBuffer + 240 * 240);
  static int left[240], right[240];   // of each row, the pixels of the circle (found once: thousands of pictures are taken)
  if (right[120] == 0)
    for (int y = 0; y < 240; y++) {
      left[y] = 240;
      for (int x = 0; x < 240; x++) {
        const int dx = x - 120, dy = y - 120;
        if (dx * dx + dy * dy <= 110 * 110) { left[y] = min(left[y], x); right[y] = x + 1; }
      }
    }
  for (int y = 0; y < 240; y++) {
    std::fill(p.begin() + y * 240, p.begin() + y * 240 + left[y], (uint16_t)0);
    std::fill(p.begin() + y * 240 + max(left[y], right[y]), p.begin() + (y + 1) * 240, (uint16_t)0);
  }
  return p;
}

static uint16_t pixel(int x, int y) { return frameBuffer[y * 240 + x]; }

static int differences(const Picture &a, const Picture &b) {
  if (a == b) return 0;
  int n = 0;
  for (size_t i = 0; i < a.size(); i++) n += a[i] != b[i];
  return n;
}

struct State {
  bool extracting = false;        // something runs
  bool live = false;              // ...and draws its graph: an extraction, not a flush nor a warm up
  float bar = 0.0f;
  bool valid = true;
  float asked = 0.0f;             // the setpoint the user is turning, shown in place of the measure (0 = the measure)
  double celsius = 92.4;
  bool error = false;
  bool heater = true;
  int graph = -1;                 // the curve (CURVES) of the result or of what runs, -1 = none; a flush and a warm up are given none (curveOf())
  uint16_t samples = 0, total = 0;
  int setpoint = -1;              // the curve of its setpoints, -1 = none
  bool awaited = false;           // another past coffee is being read
  bool temperatureSet = false;    // the settings mode has selected the temperature
  bool ready = false;             // showReady() since the last values of an extraction
  bool past = false;              // a past coffee is shown, with these values
  uint16_t pastVolume = 0, pastSeconds = 0;
  bool pastGrams = false;
  uint8_t pastNumber = 0;         // its number in the journal and its profile, the two lines over its graph
  const char *pastProfile = nullptr;
  bool onTime = false;            // that coffee was ended by the time: the tag TIME
  Verdict verdict;                // of the past coffee or of the result: its word, and its scale on the ring
  int8_t water = -1;              // the level of the tank, % (-1 = no sensor)
  int16_t weight = ScreenController::NO_WEIGHT;   // the scale, tenths of g: not over a past coffee
};

// Some extractions, tenths of bar: a slope, 9 bar to the last sample, more than the graph shows, up and down at each sample
static uint8_t curves[4][CURVE_SAMPLES];
static void makeCurves() {
  for (int i = 0; i < CURVE_SAMPLES; i++) {
    curves[0][i] = (uint8_t)min(i * 2, 95);
    curves[1][i] = 90;
    curves[2][i] = (uint8_t)(100 + i % 60);
    curves[3][i] = i % 2 ? 120 : 0;
  }
}

// The version the control gives to other samples (model/PressureCurve.h): another curve, or another past coffee read
static uint16_t versionOf(const State &s) {
  static State last;
  static uint16_t version = newCurveVersion();
  if (s.graph != last.graph || s.samples != last.samples || s.setpoint != last.setpoint || s.pastNumber != last.pastNumber || s.pastProfile != last.pastProfile) {
    version = newCurveVersion();
    last = s;
  }
  return version;
}

static PressureCurve curveOf(const State &s) {
  PressureCurve curve;
  if (s.graph >= 0 && (s.live || !s.extracting)) {   // (as ScreenFeed::showPressureGraph())
    curve.tenths = curves[s.graph];
    curve.setpoints = s.setpoint >= 0 ? curves[s.setpoint] : nullptr;
    curve.count = s.samples;
    curve.total = s.total;
    curve.version = versionOf(s);
    curve.recording = (uint16_t)(1 + s.graph + 4 * (s.setpoint + 1));   // the samples of one are always the same: more of them are its end
  }
  return curve;
}

// ---- The level of the tank in the drop: what is inside, and that nothing is left of the level before

static bool inDrop(int x, int y) {
  return x >= ICON_DROP_X && x < ICON_DROP_X + ICON_DROP_WIDTH && y >= ICON_DROP_Y && y < ICON_DROP_Y + ICON_DROP_HEIGHT;
}

static Settings withLook(int16_t look) {
  Settings s = settings();
  s.waterLook = look;
  return s;
}

static Picture dropAt(int8_t percent, int16_t look) {
  ScreenRig sc;
  sc.begin(withLook(look));
  sc.finishWelcome();
  sc.showWaterLevel(percent);
  run(sc, 2);
  return snapshot();
}

static void waterInTheDrop() {
  const Picture empty = dropAt(-1, WATER_LOOK_NUMBER);
  CHECK(differences(empty, dropAt(-1, WATER_LOOK_FILL)) == 0 && differences(empty, dropAt(0, WATER_LOOK_FILL)) == 0);   // the outline alone
  int before = 0;
  for (int percent = 0; percent <= 100; percent++) {
    for (int16_t look : {WATER_LOOK_NUMBER, WATER_LOOK_FILL}) {
      const Picture p = dropAt((int8_t)percent, look);
      int lit = 0, top = 240, bottom = 0;
      for (int y = 0; y < 240; y++)
        for (int x = 0; x < 240; x++) {
          const int i = y * 240 + x;
          if (p[i] == empty[i]) continue;
          // The outline is the one of the icon: only pixels of the background inside it change. The water never touches it.
          CHECK(inDrop(x, y) && empty[i] == COLOR_BG);
          for (int dy = -1; dy <= 1 && look == WATER_LOOK_FILL; dy++)
            for (int dx = -1; dx <= 1; dx++) CHECK(empty[(y + dy) * 240 + x + dx] == COLOR_BG);
          lit++; top = min(top, y); bottom = max(bottom, y);
        }
      if (look == WATER_LOOK_NUMBER) {
        CHECK(lit > 20);
        continue;
      }
      CHECK(lit >= before && (percent == 0) == (lit == 0));   // it only rises, and there is water from 1 %
      before = lit;
      if (percent) CHECK(bottom == DROP_WATER_Y + ICON_WATER_HEIGHT - 1 && top == bottom + 1 - dropWaterRows((uint8_t)percent));
      if (percent == 100) CHECK(top == DROP_WATER_Y);
    }
  }

  // Random levels, looks and blinking, with the steaming mode, the profile screen and the standby passing over: as a fresh screen
  for (int round = 0; round < 300; round++) {
    ScreenRig sc;
    int16_t look = rand() % 2;
    int8_t percent = -1;
    bool none = false;
    sc.begin(withLook(look));
    sc.finishWelcome();
    for (int step = 0; step < 25; step++) {
      switch (rand() % 7) {
        case 0: look = !look; sc.applySettings(withLook(look)); break;
        case 1: none = !none; break;
        case 2: sc.enterSteaming(); break;
        case 3: if (sc.steaming()) sc.leaveSteaming(); break;
        case 4: if (!sc.steaming()) sc.selectProfile(1); break;
        case 5: if (!sc.steaming()) { sc.leaveProfileScreen(); sc.enterStandby(); run(sc, rand() % 40); sc.showWaterLevel(percent); sc.leaveStandby(); } break;
        default: percent = (int8_t)(rand() % 102 - 1); break;
      }
      for (int i = rand() % 90; i >= 0; i--) { sc.showWaterLevel(percent); sc.showNoWater(none); run(sc, 1); }
    }
    if (sc.steaming()) sc.leaveSteaming();
    sc.leaveProfileScreen();
    sc.selectVolume();
    for (int i = 0; i < 100; i++) { sc.showWaterLevel(percent); sc.showNoWater(false); run(sc, 1); }
    settle(sc);
    const Picture ref = dropAt(percent, look);
    for (int y = ICON_DROP_Y; y < ICON_DROP_Y + ICON_DROP_HEIGHT; y++)
      for (int x = ICON_DROP_X; x < ICON_DROP_X + ICON_DROP_WIDTH; x++) CHECK(pixel(x, y) == ref[y * 240 + x]);
  }
}

static void selectTemperature(ScreenRig &sc) {
  while (sc.activeParameter() != PARAMETER_TEMPERATURE) sc.selectNextParameter();
}

// What the machine tells the screen in every pass
static void feed(ScreenRig &sc, const State &s) {
  sc.showVolumeInGrams(s.past ? s.pastGrams : s.weight != ScreenController::NO_WEIGHT);
  sc.showWeight(s.past ? ScreenController::NO_WEIGHT : s.weight);
  const bool onTime = s.onTime && !s.error && !s.extracting && (s.past || !s.ready);   // (as ScreenFeed::endedOnTime())
  if (!s.ready) sc.showExtractionProgress(264, 19, onTime);
  if (!s.extracting) sc.showEndedOnTime(onTime);
  sc.showPressureGraph(curveOf(s), s.awaited);
  if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
  sc.showHeaterState(s.heater);
  sc.showPressure(t, true, s.live, s.asked > 0 ? s.asked : s.bar, s.asked > 0 || s.valid, s.asked > 0);
  sc.showWaterLevel(s.water);
  sc.showVerdict(s.error || s.extracting || (s.ready && !s.past) ? Verdict() : s.verdict, !s.extracting);   // (as ScreenFeed::verdictToShow())
}

// Any verdict, often none
static Verdict anyVerdict() {
  Verdict v;
  v.speed = (Verdict::Speed)(rand() % 4);
  v.lowPressure = rand() % 2;
  v.rateHundredths = (uint16_t)(rand() % 400);
  return v;
}

// A fresh screen in the state: what the incremental drawing must give
static Picture fresh(const State &s) {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  if (!s.ready) sc.showExtractionStarted();
  if (s.temperatureSet) selectTemperature(sc);
  if (s.past) sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams, s.pastNumber, s.pastProfile);
  feed(sc, s);
  run(sc, 1);
  settle(sc);
  return snapshot();
}

static const int BOTTOM = GRAPH_Y + GRAPH_HEIGHT;   // the row under 0 bar
static const int DOTS_Y = BOTTOM - 27;               // the row of the dotted line (9 bar)
static bool inGraph(int x, int y) {   // its rectangle, cut by the circle
  return x >= GRAPH_X && x < GRAPH_X + GRAPH_WIDTH && y >= GRAPH_Y && y < GRAPH_Y + GRAPH_HEIGHT &&
         (x - 119.5) * (x - 119.5) + (y - 119.5) * (y - 119.5) <= CONTENT_RADIUS * CONTENT_RADIUS;
}

// The pixels of the graph: its scale, its room for the tail, its limits, what it leaves of the rest of the screen
static void graphPixels() {
  State s;
  s.graph = 1; s.samples = s.total = 60;       // 9 bar from side to side
  const Picture flat = fresh(s);
  CHECK(inGraph(28, 90) && inGraph(211, 90) && !inGraph(27, 90) && !inGraph(120, 91) && inGraph(38, 55) && !inGraph(37, 55) && !inGraph(120, 54));
  for (int x = 37; x <= 202; x++) {            // the circle at y = 63, and more
    CHECK(pixel(x, BOTTOM - 27) == COLOR_ICON && pixel(x, BOTTOM - 28) == COLOR_ICON);   // 3 px per bar from the bottom, 2 px thick
    CHECK(pixel(x, BOTTOM - 26) == COLOR_BG && pixel(x, BOTTOM - 29) == COLOR_BG);
  }
  s.graph = -1;
  const Picture without = fresh(s);
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 240; x++) {
      if (y >= UNDER_NAME_Y + UNDER_NAME_HEIGHT) CHECK(flat[y * 240 + x] == without[y * 240 + x]);   // the other rows: unchanged
      else if (!inGraph(x, y) && y >= UNDER_NAME_Y && flat[y * 240 + x] != 0) CHECK(flat[y * 240 + x] == COLOR_BG);   // nothing left of the row
    }

  s.graph = 0; s.samples = 50; s.total = 60;   // the room of the tail: the dotted line alone (2 px on, 2 px off)
  fresh(s);
  const int end = GRAPH_X + GRAPH_WIDTH * 49 / 59 + max(GRAPH_DOT_REACH + 1, 2);   // (after the dot at the tip: tipDot())
  for (int x = end; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = GRAPH_Y; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      const bool dot = inGraph(x, y) && y == DOTS_Y && (x - GRAPH_X) % 4 < 2;
      CHECK((pixel(x, y) != COLOR_BG) == dot);
    }

  s.graph = 2; s.samples = s.total = 180;      // over 12 bar: along the top, never above it
  fresh(s);
  CHECK(pixel(120, GRAPH_Y) == COLOR_ICON && pixel(120, GRAPH_Y - 1) == COLOR_BG);

  // The setpoint: a grey area under its curve, down to 0 bar, with the samples of the coffee
  const uint16_t GREY = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_AREA_LEVEL), DOT = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_DOTS_LEVEL);
  CHECK(GREY == ((5 << 11) | (9 << 5) | 3));   // the 13 % validated on the screen
  s.graph = 0; s.samples = s.total = 41;       // 0, 0.2 .. 8 bar, never the 9 bar asked for
  s.setpoint = 1;
  fresh(s);
  for (int x = GRAPH_X; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = GRAPH_Y; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      if (!inGraph(x, y)) continue;
      const double line = BOTTOM - 0.6 * (x + 0.5 - GRAPH_X) * 40 / GRAPH_WIDTH;   // 0.2 bar a sample, 3 px a bar
      if (fabs(y + 0.5 - line) < 3) continue;
      if (y == DOTS_Y) CHECK(pixel(x, y) == ((x - GRAPH_X) % 4 < 2 ? DOT : GREY));   // the dotted line over the area
      else CHECK(pixel(x, y) == (y >= DOTS_Y ? GREY : COLOR_BG));
    }
  CHECK(pixel(120, BOTTOM - 12) == COLOR_ICON || pixel(120, BOTTOM - 13) == COLOR_ICON);   // the line over the area: 4 bar in the middle
  // the pressure over its setpoint: the area under the line alone; its slope has a softened edge
  s.graph = 1; s.setpoint = 0;
  fresh(s);
  int edge = 0;
  for (int x = GRAPH_X; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = DOTS_Y + 4; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      if (!inGraph(x, y)) continue;
      const double top = BOTTOM - 0.6 * (x + 0.5 - GRAPH_X) * 40 / GRAPH_WIDTH;
      const uint16_t color = pixel(x, y);
      if (y + 1.5 < top) CHECK(color == COLOR_BG);
      else if (y - 0.5 > top) CHECK(color == GREY);
      else edge += color != COLOR_BG && color != GREY;
    }
  CHECK(edge > 30);
  // no setpoint before and after a phase: no grey there; it stops with the samples, before the room of the tail
  {
    static uint8_t part[60], high[60];
    for (int i = 0; i < 60; i++) { part[i] = i >= 20 && i < 40 ? 60 : 0; high[i] = 90; }
    PressureCurve curve;
    curve.tenths = high; curve.setpoints = part; curve.count = curve.total = 60;
    drawPressureGraph(curve, true);
    const auto at = [](double sample, uint16_t total) { return GRAPH_X + (int)(GRAPH_WIDTH * sample / (total - 1)); };
    for (int y = BOTTOM - 16; y < BOTTOM; y++) {
      for (int x = GRAPH_X + 2; x < at(19, 60); x++) if (inGraph(x, y)) CHECK(pixel(x, y) == COLOR_BG);
      for (int x = at(20, 60) + 1; x < at(39, 60); x++) CHECK(pixel(x, y) == GREY);
      for (int x = at(40, 60) + 1; x < GRAPH_X + GRAPH_WIDTH - 2; x++) if (inGraph(x, y)) CHECK(pixel(x, y) == COLOR_BG);
    }
    curve.count = 30;   // stopped while it is regulated: the tail is to come
    drawPressureGraph(curve, false);
    for (int y = BOTTOM - 16; y < BOTTOM; y++) {
      for (int x = at(20, 60) + 1; x < at(29, 60) - 2; x++) CHECK(pixel(x, y) == GREY);
      for (int x = at(29, 60) + 3; x < GRAPH_X + GRAPH_WIDTH; x++) if (inGraph(x, y)) CHECK(pixel(x, y) == COLOR_BG);
    }
  }
  // without a pressure there is no graph, whatever the setpoint
  s.graph = -1;
  CHECK(differences(fresh(s), without) == 0);
  s.setpoint = -1; s.graph = 2; s.samples = s.total = 180;

  // The drawing alone, over a screen of another color: every pixel inside the circle is written, not one elsewhere (the ring, the volume
  // row). First over another graph, then over the rows: the zone of those is erased whole, inside the ring too.
  const uint16_t OTHER = 0x1234;
  for (const bool eraseAround : {false, true}) {
    for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = OTHER;
    State regulated = s;
    regulated.setpoint = 3;
    drawPressureGraph(curveOf(regulated), eraseAround);
    for (int y = 0; y < 240; y++)
      for (int x = 0; x < 240; x++) {
        const bool rows = y >= UNDER_NAME_Y && y < UNDER_NAME_Y + UNDER_NAME_HEIGHT &&
                          x >= UNDER_NAME_X && x < UNDER_NAME_X + UNDER_NAME_WIDTH;
        const double r = hypot(x - 119.5, y - 119.5);
        if (inGraph(x, y)) CHECK(pixel(x, y) != OTHER);
        else if (eraseAround && rows && r < 111) CHECK(pixel(x, y) == COLOR_BG);
        else if (!(eraseAround && rows && r < 112)) CHECK(pixel(x, y) == OTHER);
      }
  }

  s.samples = s.total = 1;                     // a single sample makes no line: the temperature
  CHECK(differences(fresh(s), without) == 0);
}

// The tail grows on the graph of the stop, one or two samples at a time (two: a pass that came late): each drawing touches nothing of what is
// before the last sample, leaves its windows full, and gives the graph drawn in one go, to the pixel. To the last sample, so the finished
// graph too.
static int leftmost = 240;
static void watchLeft(int16_t x, int16_t, uint16_t) { leftmost = min(leftmost, (int)x); }

static void tailGrows() {
  const auto draw = [](const PressureCurve &curve, uint16_t drawn) { drawPressureGraph(curve, false, drawn); return snapshot(); };
  for (int round = 0; round < 1500; round++) {
    State s;
    s.graph = rand() % 4; s.setpoint = rand() % 5 - 1;
    s.samples = 2 + rand() % (rand() % 3 ? 100 : 6);   // (few: each sample is wider than a strip)
    s.total = s.samples + (rand() % 2 ? 4 : 10);
    PressureCurve curve = curveOf(s);
    draw(curve, 0);
    while (curve.count < curve.total) {
      const uint16_t drawn = curve.count;
      curve.count = min((uint16_t)(drawn + 1 + rand() % 2), curve.total);

      leftmost = 240;
      pixelSent() = watchLeft;
      const Picture grown = draw(curve, drawn);
      pixelSent() = nullptr;
      CHECK(leftmost >= GRAPH_X + GRAPH_WIDTH * (drawn - 1) / (curve.total - 1) - max(GRAPH_DOT_REACH, 1));   // (what the dot covered)

      CHECK(differences(grown, draw(curve, 0)) == 0);
      for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = grown[i];   // it goes on from its own pixels
    }
  }
}

// ---- The dot at the tip of the tail that grows (GRAPH_DOT_SIZE)

static long pixelsSent;
static void countPixel(int16_t, int16_t, uint16_t) { pixelsSent++; }

// The cream pixels of the graph are all in a disc on the last sample, and there are enough of them; or there is none
// fromRow: the first row where cream is looked for (during an extraction the pressure is written in cream over the graph)
static bool creamOnlyAtTip(const PressureCurve &curve, int fromRow = UNDER_NAME_Y) {
  const double x0 = GRAPH_X + GRAPH_WIDTH * (curve.count - 1.0) / (curve.total - 1), y0 = BOTTOM - 0.3 * min((int)curve.tenths[curve.count - 1], 120);
  int cream = 0, away = 0;   // (away: also anything beyond the circle of the content, where the ring is not)
  for (int y = UNDER_NAME_Y; y < UNDER_NAME_Y + UNDER_NAME_HEIGHT; y++)
    for (int x = 0; x < 240; x++) {
      const double r = hypot(x - 119.5, y - 119.5);
      if (r > CONTENT_RADIUS && r < 111) away += pixel(x, y) != COLOR_BG;
      if (y < fromRow || pixel(x, y) != COLOR_TEXT) continue;
      cream++;
      away += hypot(x + 0.5 - x0, y + 0.5 - y0) > GRAPH_DOT_SIZE / 2.0;
    }
  if (curve.count >= curve.total || GRAPH_DOT_SIZE == 0) return cream == 0 && away == 0;
  const bool whole = hypot(x0 - 120, y0 - 120) < CONTENT_RADIUS - 4 && x0 < GRAPH_X + GRAPH_WIDTH - 3 && y0 > GRAPH_Y + 3;   // (not cut)
  return away == 0 && (cream >= 9 || !whole);
}

// Any pressure, sample by sample on the real screen: at each one the dot is on it and the picture is the one of a fresh screen, nothing is
// beyond the circle and nothing is sent between two samples. Then every way the tail ends or is left: no dot stays.
static void tipDot() {
  enum End { FINISHED, CUT_SHORT, RECALL, REST, EXTRACTION, TEMPERATURE, END_WAYS };
  static uint8_t tenths[CURVE_SAMPLES], setpoints[CURVE_SAMPLES];
  for (int round = 0; round < 240; round++) {
    const End end = (End)(round % END_WAYS);
    const bool falls = rand() % 2;             // to 0 bar, or anywhere
    PressureCurve curve;
    curve.tenths = tenths; curve.setpoints = rand() % 2 ? setpoints : nullptr;
    curve.count = 2 + rand() % (rand() % 3 ? 90 : 6);
    curve.total = curve.count + (rand() % 2 ? 4 : 10);
    for (int i = 0; i < CURVE_SAMPLES; i++) {
      tenths[i] = falls && i >= curve.count ? max(50 - 50 * (i - curve.count), 0) : rand() % 125;
      setpoints[i] = rand() % 3 ? 90 : 0;
    }
    curve.version = curve.recording = newCurveVersion();

    // The state is the one of feed(), without its curve
    State s;
    const auto show = [&](ScreenRig &sc) { feed(sc, s); sc.showPressureGraph(curve); run(sc, 1); };
    const auto freshGraph = [&]() {
      const Picture shown(frameBuffer, frameBuffer + 240 * 240);
      ScreenRig sc;
      sc.begin(settings()); sc.finishWelcome(); sc.showExtractionStarted();
      show(sc); settle(sc);
      const Picture drawn = snapshot();
      std::copy(shown.begin(), shown.end(), frameBuffer);
      return drawn;
    };

    ScreenRig sc;
    sc.begin(settings()); sc.finishWelcome(); sc.showExtractionStarted();
    show(sc); settle(sc);
    const int last = end == FINISHED ? curve.total : curve.count + rand() % (curve.total - curve.count);
    for (;;) {
      CHECK(creamOnlyAtTip(curve) && differences(snapshot(), freshGraph()) == 0);
      pixelsSent = 0;
      pixelSent() = countPixel;
      sc.showPressureGraph(curve); run(sc, 5);
      pixelSent() = nullptr;
      CHECK(pixelsSent == 0);                  // no new sample
      if (curve.count >= last) break;
      curve.count++;
      curve.version = newCurveVersion();
      sc.showPressureGraph(curve); run(sc, 1);
    }

    if (end == FINISHED) continue;
    if (end == CUT_SHORT) {                    // the cup taken away: the same samples, in another width
      curve.total = curve.count;
      sc.showPressureGraph(curve); run(sc, 1);
      CHECK(creamOnlyAtTip(curve) && differences(snapshot(), freshGraph()) == 0);
      continue;
    }
    if (end == RECALL) {
      s.past = true; s.pastVolume = 364; s.pastSeconds = 28; s.pastNumber = 245; s.pastProfile = "Ascaso";
      s.graph = 0; s.samples = s.total = 60;
      sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams, s.pastNumber, s.pastProfile);
    } else if (end == REST) {
      s.ready = true; sc.showReady();
    } else if (end == EXTRACTION) {
      s.extracting = true; s.live = (round / END_WAYS) % 2; s.bar = 3.0f; sc.showExtractionStarted();   // (or a warm up)
    } else {
      s.temperatureSet = true; selectTemperature(sc);
    }
    feed(sc, s); run(sc, 1); feed(sc, s); settle(sc);
    const Picture left = snapshot();           // (before fresh() draws over it)
    CHECK(differences(left, fresh(s)) == 0);
  }
}

// ---- The graph in live: an extraction from its first sample to its result

static int widest;          // the columns of the graph sent in one pass, from the first to the last
static int liveLeft, liveRight;
static void watchGraph(int16_t x, int16_t y, uint16_t) {
  if (y < GRAPH_Y || y >= BOTTOM) return;
  liveLeft = min(liveLeft, (int)x); liveRight = max(liveRight, (int)x);
}

// At each sample the picture is, once the graph has caught up, the one of a fresh screen; no pass draws more than a part of the graph, also when
// its width goes by a step; the row over it stays inside the circle and its numbers change under the eyes. Then the stop, at any moment
// (also in the middle of a step): the result is the one of a fresh screen, the name of the profile is back.
static int liveRowBeyondCircle() {   // the row of the values is higher than the zone creamOnlyAtTip() looks at (no ring in these screens)
  int lit = 0;
  for (int y = LIVE_ZONE_Y; y < GRAPH_Y; y++)
    for (int x = 0; x < 240; x++) lit += hypot(x - 119.5, y - 119.5) > CONTENT_RADIUS && pixel(x, y) != COLOR_BG;
  return lit;
}

static void liveGraph() {
  static const uint16_t STEPS[] = {60, 90, 120, 180};
  static uint8_t tenths[CURVE_SAMPLES], setpoints[CURVE_SAMPLES];
  int steps = 0, stoppedInStep = 0;
  for (int round = 0; round < 60; round++) {
    for (int i = 0; i < CURVE_SAMPLES; i++) { tenths[i] = rand() % 125; setpoints[i] = rand() % 3 ? 90 : 0; }
    PressureCurve curve;
    curve.tenths = tenths; curve.setpoints = rand() % 3 ? setpoints : nullptr;
    curve.version = curve.recording = newCurveVersion();
    curve.total = STEPS[0];

    State s;
    s.extracting = s.live = true;
    const auto show = [&](ScreenRig &sc) { feed(sc, s); sc.showPressureGraph(curve); run(sc, 1); };
    const auto freshOne = [&]() {
      const Picture shown(frameBuffer, frameBuffer + 240 * 240);
      ScreenRig sc;
      sc.begin(settings()); sc.finishWelcome(); sc.showExtractionStarted();
      for (int i = 0; i < 80; i++) show(sc);
      settle(sc);
      const Picture drawn = snapshot();
      std::copy(shown.begin(), shown.end(), frameBuffer);
      return drawn;
    };

    ScreenRig sc;
    sc.begin(settings()); sc.finishWelcome();
    if (round % 2) { s.live = false; for (int i = 0; i < 30; i++) show(sc); s.live = true; }   // from the screen of a flush, or from the rest screen
    sc.showExtractionStarted();
    show(sc);
    CHECK(sc.live());

    const int last = rand() % 4 ? 2 + rand() % (CURVE_SAMPLES - 2) : (int)STEPS[rand() % 3];
    while (curve.count < last) {
      if (rand() % 20 == 0) s.bar = (rand() % 130) / 10.0f;
      if (rand() % 20 == 0) s.valid = !s.valid;
      if (rand() % 20 == 0) s.asked = s.asked > 0 ? 0.0f : (2 + rand() % 17) / 2.0f;   // the pressure is turned, then the measure comes back
      if (rand() % 20 == 0) s.celsius = 85.0 + (rand() % 160) / 10.0;
      if (rand() % 40 == 0) s.error = !s.error;
      if (rand() % 20 == 0) s.heater = !s.heater;
      curve.count++;
      curve.version = newCurveVersion();
      const uint16_t before = curve.total;
      int step = 0;
      while (step < 3 && curve.count >= STEPS[step]) step++;
      curve.total = STEPS[step];
      const bool wider = curve.total != before;
      steps += wider;

      const int passes = curve.count == last ? 1 + rand() % 12 : 50;
      for (int i = 0; i < passes; i++) {
        liveLeft = 240; liveRight = -1;
        pixelSent() = watchGraph;
        feed(sc, s); sc.showPressureGraph(curve);
        run(sc, 1);
        pixelSent() = nullptr;
        widest = liveRight < 0 ? 0 : liveRight - liveLeft + 1;
        CHECK(widest <= 24);          // an eighth of the graph
      }
      if (passes == 50 && (wider || rand() % 12 == 0)) {
        CHECK(!sc.animating() && liveRowBeyondCircle() == 0);
        CHECK(!curve.makesLine() || creamOnlyAtTip(curve, GRAPH_Y));   // (a single sample is no graph yet)
        CHECK(differences(snapshot(), freshOne()) == 0);
      }
      if (passes < 50) stoppedInStep += wider && sc.animating();
    }

    s.extracting = s.live = false;
    s.error = false;
    s.asked = 0.0f;
    curve.total = curve.count + (rand() % 3 ? 10 : max((int)curve.total - (int)curve.count, 0));   // (the width it had already: the row changes all the same)
    for (int i = 0; i < 80; i++) show(sc);
    settle(sc);
    CHECK(creamOnlyAtTip(curve));
    CHECK(differences(snapshot(), freshOne()) == 0);
  }
  CHECK(steps > 40 && stoppedInStep > 3);
}

// The setpoint that the user turns is drawn at once, and so is the measure that comes back: neither waits for PRESSURE_DISPLAY_MS. It looks as a
// measure of the same value (decided by the user 2026-12-26: no other colour).
static void setpointAtOnce() {
  const auto topAfter = [](float bar, float asked, int passes) {
    static ScreenRig *sc = nullptr;
    static State s;
    if (!sc) {
      sc = new ScreenRig;
      sc->begin(settings()); sc->finishWelcome(); sc->showExtractionStarted();
      s.extracting = s.live = true;
      s.bar = 5.9f;
      for (int i = 0; i < 80; i++) { feed(*sc, s); run(*sc, 1); }
    }
    s.bar = bar; s.asked = asked;
    for (int i = 0; i < passes; i++) { feed(*sc, s); run(*sc, 1); }
    return snapshot();
  };
  const Picture measured = topAfter(5.9f, 0, 60);
  CHECK(differences(topAfter(6.0f, 0, 60), measured) != 0);   // (a measure that moved, after its delay...)
  const Picture six = topAfter(6.0f, 0, 60);
  CHECK(differences(topAfter(5.9f, 0, 60), measured) == 0);
  CHECK(differences(topAfter(5.9f, 6.0f, 1), six) == 0);      // ...and the setpoint of the same value, in one pass
  CHECK(differences(topAfter(5.9f, 0, 1), measured) == 0);    // the measure, in the next one
}

// While another coffee is being read, then while the arc is still on the screen, the graph waits, and nothing may be written
static void graphWaits() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  State s;
  s.extracting = s.live = true;
  sc.showExtractionStarted();
  for (int i = 0; i < 100; i++) { sc.showWaterSent(30); feed(sc, s); run(sc, 1); }
  const int arcX = 236, arcY = 119;            // on the ring, a quarter of a turn
  CHECK(pixel(arcX, arcY) == COLOR_ICON);
  s.extracting = s.live = false; s.graph = 1; s.samples = s.total = 60; s.awaited = true;
  feed(sc, s); run(sc, 1);
  for (int i = 0; i < 5; i++) { CHECK(sc.animating() && pixel(120, DOTS_Y - 1) != COLOR_ICON); feed(sc, s); run(sc, 1); }
  sc.clearArc(); s.awaited = false; s.setpoint = 0;
  feed(sc, s); run(sc, 1);
  CHECK(sc.animating() && pixel(120, DOTS_Y - 1) != COLOR_ICON && pixel(arcX, arcY) != COLOR_ICON);   // the arc goes in this pass...
  feed(sc, s); run(sc, 1);
  CHECK(pixel(120, DOTS_Y - 1) == COLOR_ICON && !sc.animating());                                       // ...the graph comes in the next
}

// The graph is drawn at once and does not fade; the temperature row that comes back does
static void graphAndFades() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  State s;
  s.extracting = s.live = true;
  sc.showExtractionStarted();
  for (int i = 0; i < 100; i++) { feed(sc, s); run(sc, 1); }
  s.extracting = s.live = false; s.graph = 1; s.samples = 44; s.total = 54;
  feed(sc, s);
  CHECK(sc.animating());                       // about to be drawn: no write of the data flash in this pass
  run(sc, 1);
  CHECK(pixel(60, DOTS_Y) == COLOR_ICON && pixel(190, DOTS_Y - 1) == COLOR_BG);
  s.samples = s.total = 54;
  feed(sc, s); run(sc, 1);
  CHECK(pixel(190, DOTS_Y - 1) == COLOR_ICON);         // the tail
  for (int i = 0; i < 100; i++) { feed(sc, s); run(sc, 1); }
  CHECK(!sc.animating());

  sc.showReady(); s.ready = true; s.graph = -1;
  feed(sc, s); run(sc, 1);
  int line = 0, bright = 0;
  for (int x = 90; x < 222; x++) for (int y = GRAPH_Y; y < BOTTOM; y++) line += pixel(x, y) != COLOR_BG;
  CHECK(line == 0 && sc.animating());          // erased in one pass, nothing of the row yet
  CHECK(pixel(ICON_THERMOMETER_X + 10, ICON_THERMOMETER_Y + 30) != COLOR_BG);   // its icon, which has no fade, is back
  for (int i = 0; i < 12; i++) { feed(sc, s); run(sc, 1); }
  for (int x = 90; x < 206; x++) for (int y = GRAPH_Y; y < BOTTOM; y++) { line += pixel(x, y) != COLOR_BG; bright += pixel(x, y) == COLOR_TEXT; }
  CHECK(line > 0 && bright == 0);              // coming in
  settle(sc);
  const Picture settled = snapshot();          // (taken BEFORE fresh() draws over the same screen: as arguments of one call, fresh() ran first)
  CHECK(differences(settled, fresh(s)) == 0);
}

// The name of the profile in use is at the top of the main screen, but over the graph of a past coffee, which has its two lines there
// instead: from the pass in which one comes, nothing is left of the other.
static bool topIs(const Picture &reference, int bottom) {   // the rows from the top of the zone to 'bottom', inside the ring
  const Picture shown = snapshot();
  return std::equal(shown.begin() + TOP_ZONE_Y * 240, shown.begin() + bottom * 240, reference.begin() + TOP_ZONE_Y * 240);
}
static void topOfTheScreen() {
  beginDisplay(); drawTopName(profileAt(settings().profile).shortName);
  const Picture name = snapshot();
  beginDisplay(); drawPastCoffeeLines(245, "Const Flow");
  const Picture lines = snapshot();

  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  CHECK(topIs(name, UNDER_NAME_Y) && !topIs(lines, UNDER_NAME_Y));
  State s;
  s.graph = 2; s.samples = s.total = 180;      // over 12 bar: up to the top of the graph
  sc.showExtractionStarted();
  feed(sc, s); run(sc, 1); settle(sc);
  CHECK(topIs(name, GRAPH_Y));                 // a result: the name, and nothing between it and the graph

  s.past = true; s.pastVolume = 364; s.pastSeconds = 28; s.pastNumber = 245; s.pastProfile = "Const Flow";
  for (const bool warm : {false, true}) {
    sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams, s.pastNumber, s.pastProfile);
    s.graph = 2; s.extracting = false;
    feed(sc, s); run(sc, 1); settle(sc);
    CHECK(topIs(lines, GRAPH_Y));
    s.graph = -1; s.extracting = warm;         // left for the rest screen, or for a warm up
    if (warm) sc.showExtractionStarted(); else sc.showReady();
    feed(sc, s); run(sc, 1);
    CHECK(topIs(name, UNDER_NAME_Y));
  }
}

// A flush and a warm up show the temperature alone, exactly as at rest (asked by the user 2026-12-26). From rest nothing of the top is even sent
// again, whatever the pressure does, but for a temperature that changes. Over a result: the graph goes at once, the row takes its place, and
// the graph comes back whole at the end. An extraction started right after, or in the middle of it, has its graph in live.
static long sentAtTop;
static void countTop(int16_t, int16_t y, uint16_t) { sentAtTop += y >= TOP_ZONE_Y && y < UNDER_NAME_Y + UNDER_NAME_HEIGHT; }
static void temperatureOnly() {
  for (const bool warm : {false, true}) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    State s;
    s.ready = true;                              // (feed() leaves the volume and the duration alone)
    const auto pass = [&]() {
      if (s.extracting && warm) sc.showWarm(120, 3); else if (s.extracting) sc.showFlush(40, 4, true);
      feed(sc, s);
      run(sc, 1);
    };
    const auto topOfThePass = [&]() { const Picture p = snapshot(); return Picture(p.begin(), p.begin() + (UNDER_NAME_Y + UNDER_NAME_HEIGHT) * 240); };
    const auto start = [&]() { s.extracting = true; if (warm) sc.showExtractionStarted(); };
    for (int i = 0; i < 100; i++) pass();
    const Picture rest = topOfThePass();

    // from rest
    start();
    sentAtTop = 0;
    pixelSent() = countTop;
    for (int i = 0; i < 300; i++) { s.bar = (i / 7 % 130) / 10.0f; s.valid = i % 90 < 60; pass(); }
    CHECK(sentAtTop == 0 && !sc.live());
    CHECK(topOfThePass() == rest);
    s.celsius = 88.7;
    for (int i = 0; i < 100; i++) pass();
    pixelSent() = nullptr;
    CHECK(sentAtTop > 0);
    const Picture cooler = topOfThePass();
    s.extracting = false; sc.showReady();
    for (int i = 0; i < 100; i++) pass();
    CHECK(topOfThePass() == cooler && cooler != rest);
    s.celsius = 92.4;

    // over a result
    s.ready = false; s.graph = 1; s.samples = s.total = 60;
    sc.showExtractionStarted();
    for (int i = 0; i < 200; i++) pass();
    const Picture result = topOfThePass();
    CHECK(pixel(120, DOTS_Y) == COLOR_ICON);
    s.ready = true;
    start();
    pass();
    for (int x = GRAPH_X + GRAPH_WIDTH / 2; x < GRAPH_X + GRAPH_WIDTH; x++)
      for (int y = GRAPH_Y; y < BOTTOM; y++) if (inGraph(x, y)) CHECK(pixel(x, y) == COLOR_BG);   // the graph gone in one pass, the row not there yet
    for (int i = 0; i < 200; i++) pass();
    CHECK(topOfThePass() == rest);
    s.extracting = false; s.ready = false;       // its end
    for (int i = 0; i < 200; i++) pass();
    CHECK(topOfThePass() == result);

    // followed by an extraction: once settled, and in the middle of the fade of the row over the result
    for (const int passes : {200, 1, 15, 40}) {
      s.ready = true; s.extracting = s.live = false; s.graph = 1; s.samples = s.total = 60;
      for (int i = 0; i < 200; i++) pass();
      start();
      for (int i = 0; i < passes; i++) pass();
      s.live = true; s.ready = false; s.graph = 0; s.samples = 20;
      sc.showExtractionStarted();
      for (int i = 0; i < 200; i++) { feed(sc, s); run(sc, 1); }
      CHECK(sc.live() && !sc.animating());
      const Picture live = snapshot();
      ScreenRig ref;
      ref.begin(settings());
      ref.finishWelcome();
      ref.showExtractionStarted();
      for (int i = 0; i < 200; i++) { feed(ref, s); run(ref, 1); }
      CHECK(differences(live, snapshot()) == 0);
      std::copy(live.begin(), live.end(), frameBuffer);   // (sc goes on from its own pixels)
      sc.showReady();
    }
  }
}

// The pre-infusion, under the graph in live: the water left goes down (now and then a little up: Out is subtracted), or up ("Auto"), while the
// tag PRE fades in and after. Once the tag is there its pixels are sent again only when the number gets a digit longer or shorter (it follows
// the "ml"), and the picture is the one of a fresh screen with that number.
static long sentInTag;
static int preTagLeft;   // the first column of the tag on the screen
static void preinfusionCountdown() {
  struct Count { int from, to; };
  for (const Count count : {Count{500, 0}, Count{100, 0}, Count{32, 0}, Count{1100, 0}, Count{1, 1100}}) {
    const int direction = count.to > count.from ? 1 : -1;
    const int span = max(count.from, count.to);
    const auto digits = [](int tenths) { return tenths < 100 ? 1 : (tenths < 1000 ? 2 : 3); };
    ScreenRig sc;
    State s;
    sc.begin(settings());
    sc.finishWelcome();
    std::vector<std::pair<int, Picture>> counted;
    s.extracting = s.live = s.ready = true;      // (ready: feed() does not show the main phase)
    sc.showExtractionStarted();
    int tenths = count.from, before = count.from, crossings = 0;
    for (int i = 0; (count.to - tenths) * direction > 0; i++) {
      const bool settled = !sc.animating() && i > 8;   // the fade of the tag is over
      sc.showPreinfusion((uint16_t)tenths, 3);
      feed(sc, s);
      sentInTag = 0;
      preTagLeft = 240;
      for (int y = VOLUME_ZONE_Y; y < VOLUME_TAG_BASELINE; y++) for (int x = VOLUME_ZONE_X + VOLUME_ZONE_WIDTH - 1; x >= VOLUME_ZONE_X; x--) {
        const uint16_t pixel = frameBuffer[y * 240 + x];
        if ((pixel >> 11) > (pixel & 0x1F) + 8 && x < preTagLeft) preTagLeft = x;   // orange: more red than blue (the digits are white)
      }
      pixelSent() = [](int16_t x, int16_t y, uint16_t) {
        sentInTag += x >= preTagLeft && x < VOLUME_ZONE_X + VOLUME_ZONE_WIDTH && y >= VOLUME_ZONE_Y && y <= VOLUME_TAG_BASELINE;
      };
      run(sc, 25);                               // the sensors are read every 250 ms
      pixelSent() = nullptr;
      if (settled) {
        CHECK(preTagLeft < 240 && (sentInTag == 0) == (digits(tenths) == digits(before)));
        crossings += digits(tenths) != digits(before);
        counted.push_back({tenths, snapshot()});
      }
      before = tenths;
      if (settled) {                             // (the count waits for the tag: a size crossed before it is settled would not be counted)
        tenths += direction * (rand() % 8 == 0 ? -1 : rand() % max(span / 50, 3));
      }
      if (tenths < 0) tenths = 0;
    }
    CHECK(counted.size() > 10);
    CHECK(crossings >= (span > 1000 ? 2 : (span > 100 ? 1 : 0)));   // the tag did move
    for (const auto &one : counted) {            // (after the count: the two screens would share the frame buffer)
      ScreenRig ref;
      ref.begin(settings());
      ref.finishWelcome();
      ref.showExtractionStarted();
      ref.showPreinfusion((uint16_t)one.first, 3);
      feed(ref, s);
      run(ref, 1);
      settle(ref);
      CHECK(differences(one.second, snapshot()) == 0);
    }
  }
}

int main() {
  srand(7);
  makeCurves();
  graphPixels();
  tailGrows();
  tipDot();
  liveGraph();
  setpointAtOnce();
  topOfTheScreen();
  graphWaits();
  graphAndFades();
  temperatureOnly();

  // ---- the layouts: the row of the graph in live while an extraction runs, the usual one at rest; that row inside the round screen
  {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    sc.showExtractionStarted();
    sc.showExtractionProgress(264, 19);
    // the widest pressure texts: from 10.0 to 12.9 bar (the most the transducer reads), with their tenths
    for (int tenths = 100; tenths <= 129; tenths++) {
      t += 600;
      sc.showPressure(t, true, true, tenths / 10.0f, true);   // (live)
      run(sc, 1);
      settle(sc);
      CHECK(sc.live());
      CHECK(liveRowBeyondCircle() == 0);
    }
    sc.showPressure(t, true, false, 0.0f, true);
    CHECK(!sc.live());
    sc.showPressure(t, false, true, 0.0f, true);   // no transducer: never
    CHECK(!sc.live());
  }

  waterInTheDrop();
  preinfusionCountdown();

  // ---- random histories against a fresh drawing
  for (int round = 0; round < 150; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showExtractionStarted();
    sc.showExtractionProgress(264, 19);
    State s;
    for (int step = 0; step < 30; step++) {
      // a change of one thing at a time, PRESSURE_DISPLAY_MS and TEMPERATURE_DISPLAY_MS apart (each is drawn)
      t += 600;
      switch (rand() % 6) {
        case 0: s.extracting = s.live = !s.extracting; break;
        case 1: s.bar = (rand() % 130) / 10.0f - 0.5f; s.valid = true; break;
        case 2: s.valid = !s.valid; break;
        case 3: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
        case 4: s.error = !s.error; break;
        default: s.heater = !s.heater; break;
      }
      if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
      sc.showHeaterState(s.heater);
      sc.showPressure(t, true, s.live, s.bar, s.valid);
      run(sc, 1);
    }
    settle(sc);
    const Picture incremental = snapshot();
    const int diff = differences(incremental, fresh(s));
    if (diff != 0) {
      const Picture ref = fresh(s);
      for (size_t i = 0; i < ref.size(); i++) if (ref[i] != incremental[i]) printf("  x %d y %d: %04x instead of %04x\n", (int)(i % 240), (int)(i / 240), incremental[i], ref[i]);
      printf("round %d: %d pixels differ (extracting %d, %.1f bar valid %d, %.1f C error %d, heater %d)\n", round, diff,
             s.extracting, s.bar, s.valid, s.celsius, s.error, s.heater);
    }
    CHECK(diff == 0);
  }

  // ---- the same with the graph of the result: it comes and goes, its tail arrives, the samples move in the memory; an extraction or a
  // flush starts, the temperature is selected and left, the profile screen, the standby and the steaming mode pass over it, a fault comes.
  // The changes come at any moment: in the middle of the fades too.
  int graphsCompared = 0;
  for (int round = 0; round < 600; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showExtractionStarted();
    State s;
    for (int step = 0; step < 30; step++) {
      switch (rand() % 14) {
        case 0:   // what starts leaves the settings mode: the volume is selected first (UserInterface::keepWhatIsSet())
          if (s.temperatureSet) sc.selectVolume();
          s.temperatureSet = false;
          s.extracting = !s.extracting;
          s.live = s.extracting && rand() % 2;   // an extraction (its curve comes with cases 5 to 9), or a flush
          break;
        case 1: s.bar = (rand() % 130) / 10.0f; s.awaited = false; s.water = (int8_t)(rand() % 102 - 1); break;
        case 2: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
        case 3: if (rand() % 3 == 0) s.error = true; break;
        case 4: s.heater = !s.heater; break;
        case 5: case 6: case 7:   // a result, with or without the room of its tail (something ran before it: the last one had gone)
          s.graph = -1; feed(sc, s);
          s.graph = rand() % 4; s.samples = 1 + rand() % 170; s.total = s.samples + (rand() % 2 ? 10 : 0);
          s.setpoint = rand() % 5 - 1;
          s.awaited = rand() % 2;
          break;
        case 8: s.samples = s.total; break;   // the tail is known
        case 9: s.graph = -1; break;
        case 10:   // the end of the 30 s
          s.ready = true; s.graph = -1;
          sc.showReady();
          break;
        case 11:   // the settings mode, on the temperature or back (at rest only)
          if (s.extracting) break;
          sc.leaveProfileScreen();
          s.temperatureSet = !s.temperatureSet;
          if (s.temperatureSet) selectTemperature(sc); else sc.selectVolume();
          break;
        case 12:   // the profile screen and back, or the standby and back
          if (sc.profileScreen()) sc.leaveProfileScreen();
          else if (rand() % 2 && !s.temperatureSet) sc.selectProfile(1);
          else { sc.enterStandby(); run(sc, 3); feed(sc, s); sc.leaveStandby(); }
          break;
        default:
          if (rand() % 3 == 0) {   // the steaming mode: the result is over
            sc.leaveProfileScreen();
            sc.enterSteaming(); run(sc, 2); sc.leaveSteaming();
            s.ready = true; s.graph = -1; s.temperatureSet = false;
          } else if (s.ready) {    // something starts again
            s.ready = false; s.graph = -1;
            sc.showExtractionStarted();
          }
          break;
      }
      const int passes = rand() % 3 ? 1 + rand() % 8 : 70;
      for (int i = 0; i < passes; i++) { feed(sc, s); run(sc, 1); }
    }
    sc.leaveProfileScreen();
    s.awaited = false;
    for (int i = 0; i < 70; i++) { feed(sc, s); run(sc, 1); }   // the last values are taken (TEMPERATURE_DISPLAY_MS, PRESSURE_DISPLAY_MS)
    settle(sc);
    const Picture incremental = snapshot();
    const int diff = differences(incremental, fresh(s));
    if (diff != 0) {
      printf("graph, round %d: %d pixels differ (extracting %d, graph %d %u/%u, error %d, temperature set %d, ready %d)\n", round, diff,
             s.extracting, s.graph, s.samples, s.total, s.error, s.temperatureSet, s.ready);
      const Picture ref = fresh(s);
      int left = 240, right = 0, top = 240, bottom = 0;
      for (int i = 0; i < 240 * 240; i++) if (ref[i] != incremental[i]) {
        left = min(left, i % 240); right = max(right, i % 240); top = min(top, i / 240); bottom = max(bottom, i / 240);
      }
      printf("  in x %d..%d y %d..%d\n", left, right, top, bottom);
    }
    CHECK(diff == 0);
    graphsCompared += !s.extracting && s.graph >= 0 && s.samples >= 2 && !s.error && !s.temperatureSet;
  }
  CHECK(graphsCompared > 60);

  // ---- the past coffees: shown from the rest screen or over a result, one after the other (also two with as many samples), closed, an
  // extraction or a flush started over one, the profile screen, the scale that comes and goes, a fault. At any moment, in the fades too.
  int pastCompared = 0, timesCompared = 0;
  static const char *const PROFILES[] = {"Ascaso", "Const Flow", "Flat 6 bar", "Time", nullptr};   // (nullptr: a slot without a profile)
  for (int round = 0; round < 600; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    State s;
    s.ready = true;
    const auto close = [&]() { s.past = false; s.graph = -1; s.awaited = false; };
    for (int step = 0; step < 30; step++) {
      switch (rand() % 12) {
        case 0: case 1: case 2: case 3: case 4:   // another coffee: the graph of the last one waits for its reading, then the new values come
          if (s.extracting) break;
          sc.leaveProfileScreen();
          if (s.past) { s.awaited = true; for (int i = rand() % 4; i > 0; i--) { feed(sc, s); run(sc, 1); } s.awaited = false; }
          s.ready = s.past = true;
          s.pastVolume = rand() % 3 ? 200 + rand() % 600 : 400; s.pastSeconds = rand() % 3 ? 10 + rand() % 111 : 0; s.pastGrams = rand() % 2;
          s.pastNumber = rand() % 256; s.pastProfile = PROFILES[rand() % 5];
          s.graph = rand() % 4; s.samples = rand() % 2 ? 60 : 2 + rand() % 178;
          s.setpoint = rand() % 5 - 1;
          s.total = s.samples;
          s.verdict = anyVerdict();
          s.onTime = rand() % 2;
          sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams, s.pastNumber, s.pastProfile, s.error ? Verdict() : s.verdict, s.onTime && !s.error);
          break;
        case 5: case 6:   // closed: the rest screen (ScreenFeed: the unit and the weight first)
          if (!s.past) break;
          close(); feed(sc, s);
          sc.showReady();
          break;
        case 7:   // an extraction, over it or not; or its end, with its result
          if (!s.extracting) {
            close(); s.extracting = true; s.live = rand() % 2; s.ready = false;
            sc.showExtractionStarted();
          } else {
            s.extracting = s.live = false; s.graph = rand() % 4; s.samples = s.total = 60; s.setpoint = rand() % 5 - 1; s.verdict = anyVerdict();
            s.onTime = rand() % 2;
          }
          break;
        case 8:   // the profile screen, which closes it, and back
          if (s.extracting) break;
          if (s.past || !s.ready) { close(); feed(sc, s); sc.showReady(); s.ready = true; }
          if (sc.profileScreen()) sc.leaveProfileScreen(); else sc.selectProfile(1);
          break;
        case 9: s.weight = rand() % 2 ? ScreenController::NO_WEIGHT : rand() % 600; break;
        case 10: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; s.water = (int8_t)(rand() % 102 - 1); break;
        default: if (rand() % 3 == 0) s.error = true; else s.heater = !s.heater; break;
      }
      const int passes = rand() % 3 ? 1 + rand() % 8 : 110;
      for (int i = 0; i < passes; i++) { feed(sc, s); run(sc, 1); }
    }
    sc.leaveProfileScreen();
    for (int i = 0; i < 70; i++) { feed(sc, s); run(sc, 1); }
    settle(sc);
    const Picture incremental = snapshot();
    const int diff = differences(incremental, fresh(s));
    if (diff != 0) printf("past coffees, round %d: %d pixels differ (past %d %u %u %d, graph %d %u, extracting %d, ready %d, weight %d, error %d)\n", round, diff, s.past,
                          s.pastVolume, s.pastSeconds, s.pastGrams, s.graph, s.samples, s.extracting, s.ready, s.weight, s.error);
    CHECK(diff == 0);
    pastCompared += s.past && !s.error;
    CHECK((durationTagShown(sc) == PHASE_TAG_TIME) == (s.onTime && !s.error && !s.extracting && (s.past || !s.ready)));
    timesCompared += durationTagShown(sc) == PHASE_TAG_TIME;
  }
  CHECK(pastCompared > 100 && timesCompared > 50);

  // ---- the steaming screen: the pressure under the temperature, drawn again when it changes and as a fresh screen draws it
  {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 131.0);
    sc.showHeaterState(true);
    sc.enterSteaming();
    settle(sc);
    sc.showPressure(t, true, false, 12.0f, true);
    run(sc, 1);
    t += 600;
    sc.showPressure(t, true, false, 1.9f, true);
    run(sc, 1);
    settle(sc);
    CHECK(!sc.live());
    const Picture incremental = snapshot();

    ScreenRig ref;
    ref.begin(settings());
    ref.finishWelcome();
    ref.showLiveTemperature(t, 131.0);
    ref.showHeaterState(true);
    ref.enterSteaming();
    ref.showPressure(t, true, false, 1.9f, true);
    settle(ref);
    CHECK(differences(incremental, snapshot()) == 0);
  }

  // ---- the "Time" profile: the volume large at rest, the duration while it is set (settings mode): the incremental drawing
  // equals a fresh one
  {
    Settings timed = settings();
    timed.profile = profileIndexOfSlot(3);
    timed.timeSeconds = 30;
    const int turns[] = {-25, 4, 1, 85, 5, -21, -90};
    int total = timed.timeSeconds;
    ScreenRig sc;
    sc.begin(timed);
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    for (int turn : turns) {
      sc.adjustActiveParameter(turn);
      total = constrain(total + turn, TIME_MIN_SECONDS, TIME_MAX_SECONDS);
      settle(sc);
      const Picture incremental = snapshot();
      Settings now = timed;
      now.timeSeconds = (int16_t)total;
      ScreenRig ref;
      ref.begin(now);
      ref.finishWelcome();
      ref.showLiveTemperature(t, 92.4);
      ref.showHeaterState(true);
      settle(ref);
      const int diff = differences(incremental, snapshot());
      if (diff) printf("time %d s: %d pixels differ\n", total, diff);
      CHECK(diff == 0);
    }
    // into the settings mode and out of it: the two rows change size, and come back to what they were
    const Picture atRest = snapshot();
    for (int when : {1, 100, 700, 1300}) {
      sc.setSettingsMode(true);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_LARGE);
      run(sc, when);
      sc.setSettingsMode(false);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_SMALL);
      settle(sc);
      CHECK(differences(atRest, snapshot()) == 0);
    }
  }

  // ---- the profile screen (not the top of the main screen, the same property): turns at any moment, in the middle of the fades of the name; once
  // settled the picture is what a fresh profile screen of the last profile gives (backlight fades are off in this test: drawn at once)
  for (int round = 0; round < 60; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    sc.selectProfile(1);
    const int turns = rand() % 6;
    for (int k = 0; k < turns; k++) {
      run(sc, rand() % 70);
      sc.selectProfile(rand() % 2 ? 1 : -1);
    }
    settle(sc);
    CHECK(sc.profileScreen());
    const Picture incremental = snapshot();
    drawNewScreen(sc);   // a fresh profile screen of the same profile
    const int diff = differences(incremental, snapshot());
    if (diff) printf("profile screen, round %d (%d turns): %d pixels differ\n", round, turns, diff);
    CHECK(diff == 0);
  }

  CHECK(unfinishedWindows() == 0);
  if (fails == 0) {
    printf("test_compact: ALL OK\n");
  }
  return fails;
}
