// The compact top of the screen (pressure transducer, branch pressure): during an extraction the pressure row (gauge) and the small
// temperature row replace the thermometer and the temperature, at rest the usual screen comes back. Property: whatever the history (the
// pressure, the temperature, a probe fault, the heater, the layout going in and out), the picture is the one a fresh screen draws for the
// final state. The graph of the pressure on the result screen takes the same place and follows the same property. The real ScreenController and Display.cpp draw into the frame buffer of the GFX stub.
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
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 240; x++) {
      const int dx = x - 120, dy = y - 120;
      if (dx * dx + dy * dy > 110 * 110) p[y * 240 + x] = 0;
    }
  return p;
}

static int differences(const Picture &a, const Picture &b) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i++) n += a[i] != b[i];
  return n;
}

// The rows of the compact top stay inside the radius 100 of the content (the ring of the arc starts at 112)
static int litOutside() {
  int n = 0;
  for (int y = COMPACT_ZONE_Y; y < COMPACT_ZONE_Y + COMPACT_ZONE_HEIGHT; y++)   // the rows (above them: the end of the ring at 12 o'clock)
    for (int x = 0; x < 240; x++) {
      const int dx = x - 120, dy = y - 120;
      if (dx * dx + dy * dy > 100 * 100 && dx * dx + dy * dy < 112 * 112 && frameBuffer[y * 240 + x] != COLOR_BG) {
        if (n++ < 3) printf("lit at x %d y %d\n", x, y);
      }
    }
  return n;
}

struct State {
  bool extracting = false;
  float bar = 0.0f;
  bool valid = true;
  double celsius = 92.4;
  bool error = false;
  bool heater = true;
  int graph = -1;                 // the curve of the result (CURVES), -1 = none; drawn at rest only
  uint16_t samples = 0, total = 0;
  int previous = -1;              // the curve of the coffee before it, -1 = none
  uint16_t previousSamples = 0;
  bool awaited = false;           // that one is not read yet
  bool temperatureSet = false;    // the settings mode has selected the temperature
  bool ready = false;             // showReady() since the last values of an extraction
  bool past = false;              // a past coffee is shown, with these values
  uint16_t pastVolume = 0, pastSeconds = 0;
  bool pastGrams = false;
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

static PressureCurve curveOf(const State &s) {
  PressureCurve curve;
  if (s.graph >= 0) {
    curve.tenths = curves[s.graph];
    curve.count = s.samples;
  }
  return curve;
}

static PressureCurve previousOf(const State &s) {
  PressureCurve curve;
  if (s.previous >= 0 && !s.awaited) {
    curve.tenths = curves[s.previous];
    curve.count = s.previousSamples;
  }
  return curve;
}

static void selectTemperature(ScreenRig &sc) {
  while (sc.activeParameter() != PARAMETER_TEMPERATURE) sc.selectNextParameter();
}

// What the machine tells the screen in every pass
static void feed(ScreenRig &sc, const State &s) {
  sc.showVolumeInGrams(s.past ? s.pastGrams : s.weight != ScreenController::NO_WEIGHT);
  sc.showWeight(s.past ? ScreenController::NO_WEIGHT : s.weight);
  if (!s.ready) sc.showExtractionProgress(26, 19);
  const PressureCurve previous = previousOf(s);
  sc.showPressureGraph(curveOf(s), max(s.total, previous.count), previous, s.awaited);
  if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
  sc.showHeaterState(s.heater);
  sc.showPressure(t, true, s.extracting, s.bar, s.valid);
}

// A fresh screen in the state: what the incremental drawing must give
static Picture fresh(const State &s) {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  if (!s.ready) sc.showExtractionStarted();
  if (s.temperatureSet) selectTemperature(sc);
  if (s.past) sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams);
  feed(sc, s);
  run(sc, 1);
  settle(sc);
  return snapshot();
}

static uint16_t pixel(int x, int y) { return frameBuffer[y * 240 + x]; }
static bool inGraph(int x, int y) {   // its rectangle, cut by the circle
  return x >= GRAPH_X && x < GRAPH_X + GRAPH_WIDTH && y >= GRAPH_Y && y < GRAPH_Y + GRAPH_HEIGHT &&
         (x - 119.5) * (x - 119.5) + (y - 119.5) * (y - 119.5) <= 110.0 * 110.0;
}

// The pixels of the graph: its scale, its room for the tail, its limits, what it leaves of the rest of the screen
static void graphPixels() {
  State s;
  s.graph = 1; s.samples = s.total = 60;       // 9 bar from side to side
  const Picture flat = fresh(s);
  CHECK(inGraph(18, 79) && inGraph(221, 79) && !inGraph(17, 79) && inGraph(40, 44) && !inGraph(39, 44));
  for (int x = 33; x <= 206; x++) {            // the circle at y = 52
    CHECK(pixel(x, 80 - 27) == COLOR_ICON && pixel(x, 80 - 28) == COLOR_ICON);   // 3 px per bar from y = 80, 2 px thick
    CHECK(pixel(x, 80 - 26) == COLOR_BG && pixel(x, 80 - 29) == COLOR_BG);
  }
  s.graph = -1;
  const Picture without = fresh(s);
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 240; x++) {
      if (y >= COMPACT_ZONE_Y + COMPACT_ZONE_HEIGHT) CHECK(flat[y * 240 + x] == without[y * 240 + x]);   // the other rows: unchanged
      else if (!inGraph(x, y) && y >= COMPACT_ZONE_Y && flat[y * 240 + x] != 0) CHECK(flat[y * 240 + x] == COLOR_BG);   // nothing left of the row
    }

  s.graph = 0; s.samples = 50; s.total = 60;   // the room of the tail: the dotted line alone (2 px on, 2 px off)
  fresh(s);
  const int end = GRAPH_X + GRAPH_WIDTH * 49 / 59 + 2;
  for (int x = end; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = GRAPH_Y; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      const bool dot = inGraph(x, y) && y == 53 && (x - GRAPH_X) % 4 < 2;
      CHECK((pixel(x, y) != COLOR_BG) == dot);
    }

  s.graph = 2; s.samples = s.total = 180;      // over 12 bar: along the top, never above it
  fresh(s);
  CHECK(pixel(120, GRAPH_Y) == COLOR_ICON && pixel(120, GRAPH_Y - 1) == COLOR_BG);

  // The previous coffee: a grey area under its curve, down to 0 bar, as wide as it lasted, on the scale of the longer of the two
  const uint16_t GREY = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_AREA_LEVEL), DOT = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_DOTS_LEVEL);
  CHECK(GREY == ((5 << 11) | (9 << 5) | 3));   // the 13 % validated on the screen
  s.graph = 0; s.samples = s.total = 61;       // 0, 0.2 .. 9.5 bar: under 9 bar until 22 s
  s.previous = 1; s.previousSamples = 121;     // 9 bar, twice as long
  fresh(s);
  for (int x = GRAPH_X; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = GRAPH_Y; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      if (!inGraph(x, y)) continue;
      const double line = 80 - 0.6 * (x + 0.5 - GRAPH_X) * 120 / GRAPH_WIDTH;   // 0.2 bar a sample, 3 px a bar
      const bool nearLine = x < GRAPH_X + GRAPH_WIDTH / 2 + 2 && fabs(y + 0.5 - max(line, 80 - 9.5 * 3)) < 3;
      if (nearLine) continue;
      if (y == 53) CHECK(pixel(x, y) == ((x - GRAPH_X) % 4 < 2 ? DOT : GREY));   // the dotted line over the area
      else CHECK(pixel(x, y) == (y >= 53 ? GREY : COLOR_BG));
    }
  CHECK(pixel(60, 80 - 15) == COLOR_ICON || pixel(60, 80 - 16) == COLOR_ICON);   // the line over the area, half as wide: 5 bar at x 60
  // the previous one shorter: it ends, the line goes on; its slope has a softened edge
  s.graph = 1; s.samples = s.total = 101; s.previous = 0; s.previousSamples = 41;
  fresh(s);
  const int areaEnd = GRAPH_X + GRAPH_WIDTH * 40 / 100;
  int edge = 0;
  for (int x = GRAPH_X; x < GRAPH_X + GRAPH_WIDTH; x++)
    for (int y = 56; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      if (!inGraph(x, y)) continue;
      const double top = 80 - 0.6 * (x + 0.5 - GRAPH_X) * 100 / GRAPH_WIDTH;
      const uint16_t color = pixel(x, y);
      if (x > areaEnd || y + 1.5 < top) CHECK(color == COLOR_BG);
      else if (x < areaEnd - 1 && y - 0.5 > top) CHECK(color == GREY);
      else edge += color != COLOR_BG && color != GREY;
    }
  CHECK(edge > 30);
  // the low pressure of a pre-infusion is filled too, from the left edge: 2.3 bar is 7 px of grey, down to the bottom, with the same bump
  // in this coffee (the line covers its top) or a high pressure in it (the whole 7 px are seen)
  {
    static uint8_t bump[60], high[60];
    for (int i = 0; i < 60; i++) { bump[i] = i < 20 ? 23 : 90; high[i] = 60; }
    PressureCurve before, same, over;
    before.tenths = bump; same.tenths = bump; over.tenths = high;
    before.count = same.count = over.count = 60;
    drawPressureGraph(over, before, 60, true);
    for (int x = GRAPH_X; x < GRAPH_X + 60; x++) {
      for (int y = 74; y < 80; y++) if (inGraph(x, y)) CHECK(pixel(x, y) == GREY);
      if (inGraph(x, 73)) CHECK(pixel(x, 73) != COLOR_BG && pixel(x, 72) == COLOR_BG);   // the softened edge: 6.9 px
    }
    drawPressureGraph(same, before, 60, false);
    for (int x = GRAPH_X; x < GRAPH_X + 60; x++)
      for (int y = 75; y < 80; y++) if (inGraph(x, y)) CHECK(pixel(x, y) == GREY);
  }
  // without this coffee there is no graph, whatever the previous one
  s.graph = -1;
  CHECK(differences(fresh(s), without) == 0);
  s.previous = -1; s.graph = 2; s.samples = s.total = 180;

  // The drawing alone, over a screen of another color: every pixel inside the circle is written, not one elsewhere (the ring, the volume
  // row). First over another graph, then over the rows: the zone of those is erased above and below, inside the ring too.
  const uint16_t OTHER = 0x1234;
  for (const bool eraseAround : {false, true}) {
    for (int i = 0; i < 240 * 240; i++) frameBuffer[i] = OTHER;
    State before = s;
    before.previous = 3; before.previousSamples = 150;
    drawPressureGraph(curveOf(s), previousOf(before), 180, eraseAround);
    for (int y = 0; y < 240; y++)
      for (int x = 0; x < 240; x++) {
        const bool around = y >= COMPACT_ZONE_Y && y < COMPACT_ZONE_Y + COMPACT_ZONE_HEIGHT && (y < GRAPH_Y || y >= GRAPH_Y + GRAPH_HEIGHT) &&
                           x >= COMPACT_ZONE_X && x < COMPACT_ZONE_X + COMPACT_ZONE_WIDTH;
        const double r = hypot(x - 119.5, y - 119.5);
        if (inGraph(x, y)) CHECK(pixel(x, y) != OTHER);
        else if (eraseAround && around && r < 110) CHECK(pixel(x, y) == COLOR_BG);
        else if (!(eraseAround && around && r < 112)) CHECK(pixel(x, y) == OTHER);
      }
  }

  s.samples = s.total = 1;                     // a single sample makes no line: the temperature
  CHECK(differences(fresh(s), without) == 0);
}

// While the previous coffee is not read, then while the arc is still on the screen, the graph waits, and nothing may be written
static void graphWaits() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  State s;
  s.extracting = true;
  sc.showExtractionStarted();
  for (int i = 0; i < 100; i++) { sc.showWaterSent(30, 0); feed(sc, s); run(sc, 1); }
  const int arcX = 236, arcY = 119;            // on the ring, a quarter of a turn
  CHECK(pixel(arcX, arcY) == COLOR_ICON);
  s.extracting = false; s.graph = 1; s.samples = s.total = 60; s.awaited = true;
  feed(sc, s); run(sc, 1);
  for (int i = 0; i < 5; i++) { CHECK(sc.animating() && pixel(120, 52) != COLOR_ICON); feed(sc, s); run(sc, 1); }
  sc.clearArc(); s.awaited = false; s.previous = 0; s.previousSamples = 50;
  feed(sc, s); run(sc, 1);
  CHECK(sc.animating() && pixel(120, 52) != COLOR_ICON && pixel(arcX, arcY) != COLOR_ICON);   // the arc goes in this pass...
  feed(sc, s); run(sc, 1);
  CHECK(pixel(120, 52) == COLOR_ICON && !sc.animating());                                       // ...the graph comes in the next
}

// The graph is drawn at once and does not fade; the temperature row that comes back does
static void graphAndFades() {
  ScreenRig sc;
  sc.begin(settings());
  sc.finishWelcome();
  State s;
  s.extracting = true;
  sc.showExtractionStarted();
  for (int i = 0; i < 100; i++) { feed(sc, s); run(sc, 1); }
  s.extracting = false; s.graph = 1; s.samples = 44; s.total = 54;
  feed(sc, s);
  CHECK(sc.animating());                       // about to be drawn: no write of the data flash in this pass
  run(sc, 1);
  CHECK(pixel(60, 53) == COLOR_ICON && pixel(190, 52) == COLOR_BG);
  s.samples = s.total = 54;
  feed(sc, s); run(sc, 1);
  CHECK(pixel(190, 52) == COLOR_ICON);         // the tail
  for (int i = 0; i < 100; i++) { feed(sc, s); run(sc, 1); }
  CHECK(!sc.animating());

  sc.showReady(); s.ready = true; s.graph = -1;
  feed(sc, s); run(sc, 1);
  int line = 0, bright = 0;
  for (int x = 90; x < 222; x++) for (int y = 44; y < 80; y++) line += pixel(x, y) != COLOR_BG;
  CHECK(line == 0 && sc.animating());          // erased in one pass, nothing of the row yet
  CHECK(pixel(ICON_THERMOMETER_X + 10, ICON_THERMOMETER_Y + 30) != COLOR_BG);   // its icon, which has no fade, is back
  for (int i = 0; i < 12; i++) { feed(sc, s); run(sc, 1); }
  for (int x = 90; x < 206; x++) for (int y = 44; y < 80; y++) { line += pixel(x, y) != COLOR_BG; bright += pixel(x, y) == COLOR_TEXT; }
  CHECK(line > 0 && bright == 0);              // coming in
  settle(sc);
  CHECK(differences(snapshot(), fresh(s)) == 0);
}

int main() {
  srand(7);
  makeCurves();
  graphPixels();
  graphWaits();
  graphAndFades();

  // ---- the layouts: compact while something runs, the usual one at rest; the rows inside the round screen
  {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    sc.showExtractionStarted();
    sc.showExtractionProgress(26, 19);
    // the widest pressure texts: from 10.0 to 12.9 bar (the most the transducer reads), with their tenths
    for (int tenths = 100; tenths <= 129; tenths++) {
      t += 600;
      sc.showPressure(t, true, true, tenths / 10.0f, true);
      run(sc, 1);
      settle(sc);
      CHECK(sc.compact());
      CHECK(litOutside() == 0);
    }
    sc.showPressure(t, true, false, 0.0f, true);
    CHECK(!sc.compact());
    sc.showPressure(t, false, true, 0.0f, true);   // no transducer: never compact
    CHECK(!sc.compact());
  }

  // ---- random histories against a fresh drawing
  for (int round = 0; round < 150; round++) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showExtractionStarted();
    sc.showExtractionProgress(26, 19);
    State s;
    for (int step = 0; step < 30; step++) {
      // a change of one thing at a time, PRESSURE_DISPLAY_MS and TEMPERATURE_DISPLAY_MS apart (each is drawn)
      t += 600;
      switch (rand() % 6) {
        case 0: s.extracting = !s.extracting; break;
        case 1: s.bar = (rand() % 130) / 10.0f - 0.5f; s.valid = true; break;
        case 2: s.valid = !s.valid; break;
        case 3: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
        case 4: s.error = !s.error; break;
        default: s.heater = !s.heater; break;
      }
      if (s.error) sc.showTemperatureError(); else sc.showLiveTemperature(t, s.celsius);
      sc.showHeaterState(s.heater);
      sc.showPressure(t, true, s.extracting, s.bar, s.valid);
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
          break;
        case 1: s.bar = (rand() % 130) / 10.0f; s.awaited = false; break;
        case 2: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
        case 3: if (rand() % 3 == 0) s.error = true; break;
        case 4: s.heater = !s.heater; break;
        case 5: case 6: case 7:   // a result, with or without the room of its tail (something ran before it: the last one had gone)
          s.graph = -1; feed(sc, s);
          s.graph = rand() % 4; s.samples = 1 + rand() % 170; s.total = s.samples + (rand() % 2 ? 10 : 0);
          s.previous = rand() % 5 - 1; s.previousSamples = 2 + rand() % 178;   // the coffee before it, read a moment later or already
          s.awaited = rand() % 2;
          break;
        case 8:   // the tail is known, or another previous coffee
          if (rand() % 2) s.samples = s.total; else s.previousSamples = 2 + rand() % 178;
          break;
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
  int pastCompared = 0;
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
          s.pastVolume = rand() % 3 ? 20 + rand() % 60 : 40; s.pastSeconds = rand() % 3 ? 10 + rand() % 90 : 0; s.pastGrams = rand() % 2;
          s.graph = rand() % 4; s.samples = rand() % 2 ? 60 : 2 + rand() % 178;
          s.previous = rand() % 5 - 1; s.previousSamples = rand() % 2 ? 60 : 2 + rand() % 178;
          s.total = s.samples;
          sc.showPastCoffee(s.pastVolume, s.pastSeconds, s.pastGrams);
          break;
        case 5: case 6:   // closed: the rest screen (ScreenFeed: the unit and the weight first)
          if (!s.past) break;
          close(); feed(sc, s);
          sc.showReady();
          break;
        case 7:   // an extraction, over it or not; or its end, with its result
          if (!s.extracting) {
            close(); s.extracting = true; s.ready = false;
            sc.showExtractionStarted();
          } else {
            s.extracting = false; s.graph = rand() % 4; s.samples = s.total = 60; s.previous = -1;
          }
          break;
        case 8:   // the profile screen, which closes it, and back
          if (s.extracting) break;
          if (s.past || !s.ready) { close(); feed(sc, s); sc.showReady(); s.ready = true; }
          if (sc.profileScreen()) sc.leaveProfileScreen(); else sc.selectProfile(1);
          break;
        case 9: s.weight = rand() % 2 ? ScreenController::NO_WEIGHT : rand() % 600; break;
        case 10: s.celsius = 85.0 + (rand() % 300) / 10.0; s.error = false; break;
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
  }
  CHECK(pastCompared > 100);

  // ---- the steaming screen: the pressure under STEAM, drawn again when it changes and as a fresh screen draws it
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
    CHECK(!sc.compact());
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

  // ---- the blinking of the settings mode (not the compact top, but the same property): hidden = the row is gone (the background),
  // shown again = what a fresh screen draws, for each parameter and after turns made while hidden
  // turnAt: the turn made in the fade out, while hidden and in the fade in; the comparison is made at the natural end of a fade in
  for (int parameter = 0; parameter < 4; parameter++)
  for (int turnAt : {3, 12, 30, 60, 70}) {
    ScreenRig sc;
    sc.begin(settings());
    sc.finishWelcome();
    sc.showLiveTemperature(t, 92.4);
    sc.showHeaterState(true);
    run(sc, 1);
    settle(sc);
    const Picture rest = snapshot();
    for (int i = 0; i < parameter; i++) sc.selectNextParameter();
    settle(sc);
    sc.setSettingsBlink(true);
    int hiddenSeen = 0;
    for (int i = 0; i < 300; i++) {
      run(sc, 1);
      if (sc.settingsRowHidden()) {
        hiddenSeen++;
        if (hiddenSeen == turnAt) sc.adjustActiveParameter(1);   // a turn while it blinks: shown at once with the new value
      }
    }
    CHECK(hiddenSeen > 0);
    while (sc.settingsRowHidden()) run(sc, 1);
    settle(sc);
    const Picture shown = snapshot();
    // the reference: the same parameter selected and set, no blinking
    ScreenRig ref;
    ref.begin(settings());
    ref.finishWelcome();
    ref.showLiveTemperature(t, 92.4);
    ref.showHeaterState(true);
    run(ref, 1);
    for (int i = 0; i < parameter; i++) ref.selectNextParameter();
    if (hiddenSeen >= turnAt) ref.adjustActiveParameter(1);
    settle(ref);
    const int diff = differences(shown, snapshot());
    if (diff) printf("settings blink, parameter %d: %d pixels differ\n", parameter, diff);
    CHECK(diff == 0);
    (void)rest;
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
      sc.setSettingsMode(true); sc.setSettingsBlink(true);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_LARGE);
      run(sc, when);
      sc.setSettingsMode(false);
      CHECK(durationSizeFor(sc, PARAMETER_VOLUME) == TEXT_SIZE_SMALL);
      settle(sc);
      CHECK(differences(atRest, snapshot()) == 0);
    }
  }

  // ---- the profile screen (not the compact top, the same property): turns at any moment, in the middle of the fades of the name; once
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

  if (fails == 0) {
    printf("test_compact: ALL OK\n");
  }
  return fails;
}
