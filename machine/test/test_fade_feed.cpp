// What ui/ScreenFeed shows when something leaves the screen for the target at rest, with the fades of the machine (test_machine is built
// without them): the old number fades out with ITS unit, the target fades in with the one of the rest. The snapshots are made by hand;
// the real ScreenFeed, ScreenController and display draw into the frame buffer of the GFX stub, for some cases under the whole UserInterface.
#include <cstdio>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/ui/ScreenFeed.h"
#include "src/user/ui/UserInterface.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "MachineTestAccess.h"
#include "ScreenControllerTestAccess.h"
#include "src/user/display/Layout.h"
#include "TestSupport.h"
#include "PlaceOf.h"

uint16_t frameBuffer[240 * 240];

typedef std::vector<uint16_t> Picture;

static Picture picture() {
  return Picture(frameBuffer, frameBuffer + 240 * 240);
}

static Settings settings() {
  Settings s = {};
  s.profile = profileIndexOfSlot(0);
  s.temperature = 93;
  s.volume = 40;
  s.loss = DEFAULT_LOSS_ML;
  return s;
}

// The screen, what feeds it, and the snapshot given to it on every pass (one per millisecond)
struct FedScreen {
  ScreenRig screen;
  UserInput input;
  ScreenFeed feed{screen, screen.editor, input};
  MachineSnapshot s;

  FedScreen() {
    screen.begin(settings());
    screen.finishWelcome();
    s.temperatureValid = true;
    screen.showLiveTemperature(t, 92.4);
    t += 2000;
    screen.update(t);
  }

  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      s.at = ++t;
      feed.showExtraction(s);
      screen.update(t);
    }
  }
};

// The whole interface, for what starts from it. The control is the snapshot made by hand: it only closes the past coffee when asked.
struct FedInterface : MachineRequests {
  MachineSnapshot s;
  UserInterface ui{*this, s};

  FedInterface(const Settings &chosen = settings()) {
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = HIGH;
    s.temperatureValid = true;
    s.celsius = 92.4;
    ui.begin(chosen);
    ui.showFirstScreen();
  }

  void run(uint32_t ms) {
    for (uint32_t i = 0; i < ms; i++) {
      s.at = ++t;
      ui.showMachine();
      ui.showStatus();
      ui.draw(t);
    }
  }

  void pastCoffeesClosed() override { s.pastCoffee.open = s.pastCoffee.ready = false; }
  void activity(uint32_t) override {}
  void wake() override {}
  void startPushed() override {}
  void stopAsked() override {}
  void selectPushed(bool) override {}
  void tareAsked() override {}
  void pastCoffeesTurned(int16_t, bool) override {}
  void pressureTurned(int16_t) override {}
  void steamSwitched(bool) override {}
  void settingsValidated(const Settings &) override {}
  void lossReset() override {}
  void cupWeightEntered(uint8_t, bool) override {}
};

static bool inVolumeRow(int i) {
  const int x = i % 240, y = i / 240;
  return x >= VOLUME_ZONE_X && x < VOLUME_ZONE_X + VOLUME_ZONE_WIDTH && y >= VOLUME_ZONE_Y && y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT;
}

// The first row of the layout of a utility: its counter and the tag under it
static bool inCounterRow(int i) {
  const int x = i % 240, y = i / 240;
  return x >= UTILITY_ZONE_X && x < CONTENT_RADIUS + 120 && y >= UTILITY_COUNTER_ZONE_Y && y < UTILITY_TAG_ZONE_Y + UTILITY_TAG_ZONE_HEIGHT;
}

// The volume row of the frame draws nothing outside of what the other picture draws there; ink: something is drawn
static bool rowInside(const Picture &frame, const Picture &other, bool &ink, bool (*inRow)(int) = inVolumeRow) {
  for (int i = 0; i < 240 * 240; i++) {
    if (inRow(i) && frame[i] != COLOR_BG) {
      ink = true;
      if (other[i] == COLOR_BG) return false;
    }
  }
  return true;
}

static bool sameRow(const Picture &a, const Picture &b, bool (*inRow)(int) = inVolumeRow) {
  for (int i = 0; i < 240 * 240; i++) {
    if (inRow(i) && a[i] != b[i]) return false;
  }
  return true;
}

// The rest screen: the target in ml, or in g with a scale that is there. The scale shows its weight in place of the target, except a moment
// after the target was turned.
enum Rest { TARGET_ML, TARGET_G, WEIGHT };

static void rest(MachineSnapshot &s, Rest look) {
  s.scaleReady = s.scaleShown = look != TARGET_ML;
  s.scaleGrams = 17.3f;
}

static void rest(FedScreen &m, Rest look) {
  rest(m.s, look);
  if (look != WEIGHT) m.feed.targetTurned(t + 60000);
}

static Picture restPicture(Rest look) {
  FedScreen m;
  rest(m, look);
  m.run(1000);
  return picture();
}

// From now on the snapshot is the one of the rest: every frame is the old row, then the target, each with its own unit
template <class Fed> static void leavesWithItsUnit(Fed &m, Rest look) {
  const Picture before = picture(), after = restPicture(look);
  std::copy(before.begin(), before.end(), frameBuffer);   // (the other screen has drawn over this one)

  bool oldSeen = false, targetSeen = false;
  for (uint32_t ms = 1; ms <= FADE_OUT_MS + FADE_IN_MS + 100; ms++) {
    m.run(1);
    const bool leaving = ms <= FADE_OUT_MS;
    CHECK(rowInside(picture(), leaving ? before : after, leaving ? oldSeen : targetSeen));
  }
  CHECK(oldSeen && targetSeen && sameRow(picture(), after));
}

// A past coffee is recalled: 42.4 g or ml in 31 s
static void recall(MachineSnapshot &s, bool weighed) {
  static const uint8_t tenths[] = {10, 50, 90, 90, 40};
  PastCoffee &past = s.pastCoffee;
  past.open = past.ready = true;
  past.changes = 1;
  past.grams = weighed;
  past.volumeTenths = 424;
  past.durationSeconds = 31;
  past.curve.tenths = tenths;
  past.curve.count = past.curve.total = sizeof(tenths);
}

// The recall of a past coffee is closed
static void pastCoffeeCloses(bool weighed, Rest look) {
  FedScreen m;
  rest(m, look);
  m.run(1000);

  PastCoffee &past = m.s.pastCoffee;
  recall(m.s, weighed);
  m.run(1000);

  past.open = past.ready = false;
  leavesWithItsUnit(m, look);
}

// The weight of the scale is over a result already: when its time ends the row stays as it is, without a fade
static void resultUnderTheWeight() {
  FedScreen m;
  rest(m, WEIGHT);
  m.s.active = m.s.weighed = true;
  m.s.state = EXTRACTION_RUNNING;
  m.run(100);

  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  m.run(1000);
  const Picture row = picture();

  for (uint32_t ms = 0; ms < EXTRACTION_RESULT_DISPLAY_MS; ms++) {
    m.run(1);
    CHECK(sameRow(picture(), row));
  }
  CHECK(!m.feed.resultShown());
}

// A warm up counts ml; the scale is there, so the target after it is in g
static void warmUpEnds() {
  FedScreen m;
  rest(m, TARGET_G);
  m.run(1000);

  m.s.active = true;
  m.s.state = EXTRACTION_WARMING;
  m.s.volumeTenths = 424;
  m.s.durationSeconds = 12;
  m.run(1000);

  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  leavesWithItsUnit(m, TARGET_G);
}

// Settings come from the phone over a weighed coffee: one recalled, or the result of the last extraction
static void settingsOverWeighed(bool result, Rest look) {
  FedInterface m;
  rest(m.s, look);
  m.run(1000);

  if (result) {
    m.s.active = m.s.weighed = true;
    m.s.state = EXTRACTION_RUNNING;
    m.s.volumeTenths = 424;
    m.s.durationSeconds = 31;
    m.run(100);
    m.s.active = false;
    m.s.state = EXTRACTION_FINISHED;
  } else {
    recall(m.s, true);
  }
  m.run(1000);

  m.ui.settingsReplaced(settings());
  leavesWithItsUnit(m, look);
}

// ----- The settings mode over a result or a past coffee (asked by the user 2026-12-24) -----

static void toggleSettings(FedInterface &m) { UserInterfaceTestAccess::toggleSettingsMode(m.ui); }
static bool resultShown(FedInterface &m) { return UserInterfaceTestAccess::feed(m.ui).resultShown(); }

static const uint8_t RESULT_TENTHS[] = {10, 50, 90, 90, 90, 90, 90, 40};

// The curve recorded so far: another count is another version
static void curve(MachineSnapshot &s, uint16_t count) {
  s.pressureCurve.tenths = RESULT_TENTHS;
  s.pressureCurve.count = count;
  s.pressureCurve.total = sizeof(RESULT_TENTHS);
  s.pressureCurve.version = newCurveVersion();
  s.pressureCurve.recording = 1000;
}

// An extraction and its result, 1 s after its stop on the target: the last drops are still counted, its arc closes
static void extraction(FedInterface &m, bool graph) {
  m.s.active = true;
  m.s.weighed = !graph;
  m.s.state = EXTRACTION_RUNNING;
  m.s.volumeTenths = 324;
  m.s.durationSeconds = 31;
  m.s.pressureCurve = PressureCurve();
  m.run(100);

  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  m.s.settlePending = true;
  m.s.settleMs = SCALE_SETTLE_MS;
  m.s.endedOnTarget = true;
  if (graph) curve(m.s, 5);
  m.run(1000);
}

// The mode entered from the rest screen, or left: what it must look like from anywhere
static Picture modeFromRest(bool left) {
  FedInterface m;
  m.run(1000);
  toggleSettings(m);
  m.run(1000);
  if (left) toggleSettings(m);
  m.run(1000);
  return picture();
}

// The dotted line of the graph, left of the thermometer: nothing else is ever drawn there
static bool graphOnScreen() {
  for (int x = GRAPH_X + 4; x < ICON_THERMOMETER_X; x++) {
    for (int y = GRAPH_Y; y < GRAPH_Y + GRAPH_HEIGHT; y++) {
      if (frameBuffer[y * 240 + x] != COLOR_BG) return true;
    }
  }
  return false;
}

static void runWithoutGraph(FedInterface &m, uint32_t ms) {
  for (uint32_t i = 0; i < ms; i++) {
    m.run(1);
    CHECK(!graphOnScreen());
  }
}

// The entry ends the whole result, its graph, its arc and its numbers, also while its drops are counted: what they give is not drawn
static void settingsEndResult(bool graph) {
  const Picture restMode = modeFromRest(false), restLeft = modeFromRest(true);

  FedInterface m;
  m.run(1000);
  extraction(m, graph);
  CHECK(resultShown(m) && graphOnScreen() == graph);

  toggleSettings(m);
  CHECK(!resultShown(m));
  m.run(100);   // (the ring first, then the top)
  m.s.volumeTenths = 390;
  if (graph) curve(m.s, 7);
  runWithoutGraph(m, 1000);
  CHECK(!m.ui.animating() && picture() == restMode);

  toggleSettings(m);
  runWithoutGraph(m, 1000);
  CHECK(picture() == restLeft);

  m.s.settlePending = false;   // the last drops are counted, after the exit
  m.s.volumeTenths = 400;
  if (graph) curve(m.s, sizeof(RESULT_TENTHS));
  runWithoutGraph(m, 1000);
  CHECK(picture() == restLeft);

  // A flush: the rest screen comes back after it, not the result
  m.s.active = true;
  m.s.weighed = false;
  m.s.state = EXTRACTION_FLUSHING;
  m.run(500);
  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  runWithoutGraph(m, 1000);
  CHECK(!resultShown(m) && picture() == restLeft);

  // The next extraction has its result
  extraction(m, true);
  CHECK(resultShown(m) && graphOnScreen());
}

static void settingsOverPastCoffee() {
  const Picture restMode = modeFromRest(false), restLeft = modeFromRest(true);

  FedInterface m;
  m.run(1000);
  recall(m.s, false);
  m.run(1000);
  CHECK(graphOnScreen());

  m.pastCoffeesClosed();   // (what the gesture asks first: UserInterface::userEvent())
  toggleSettings(m);
  m.run(1000);
  CHECK(picture() == restMode);

  toggleSettings(m);
  runWithoutGraph(m, 1000);
  CHECK(picture() == restLeft);
}

// ----- A past coffee with "Clean" chosen, which has a layout of its own: the coffee has the look of its result all the same -----

static Settings clean() {
  Settings s = settings();
  s.utility = profilePlace("clean");
  CHECK(profileAt((uint8_t)s.utility).utility);
  return s;
}

// The next coffee of the turns, once it is read: 28 s in place of 31, more in the cup
static void recallNext(MachineSnapshot &s) {
  s.pastCoffee.changes++;
  s.pastCoffee.volumeTenths = 518;
  s.pastCoffee.durationSeconds = 28;
}

// The volume and the duration, under the top of the screen
static bool sameValues(const Picture &a, const Picture &b) {
  return std::equal(a.begin() + VOLUME_ZONE_Y * 240, a.end(), b.begin() + VOLUME_ZONE_Y * 240);
}

// The frames of the two values from now on: what was there fades out, then what comes fades in, never anything else nor both
static void valuesFade(FedInterface &m, const Picture &after) {
  const Picture before(picture());
  bool oldSeen = false, newSeen = false;
  for (uint32_t ms = 1; ms <= FADE_OUT_MS + FADE_IN_MS + 100; ms++) {
    m.run(1);
    const bool leaving = ms <= FADE_OUT_MS;
    const Picture &look = leaving ? before : after;
    for (int i = VOLUME_ZONE_Y * 240; i < 240 * 240; i++) {
      if (frameBuffer[i] == COLOR_BG) continue;
      (leaving ? oldSeen : newSeen) = true;
      if (look[i] == COLOR_BG) { CHECK(!"a pixel of another look"); return; }
    }
  }
  CHECK(oldSeen && newSeen && sameValues(picture(), after));
}

// The two layouts of the main screen replace each other in the dark, whole: every picture is the one before, then the one after
static void layoutChanges(FedInterface &m, const Picture &after) {
  const Picture before(picture());
  bool changed = false;
  for (uint32_t ms = 1; ms <= 1000; ms++) {
    m.run(1);
    const Picture now = picture();
    if (!changed && now != before) {
      changed = true;
      CHECK(pins[PIN_TFT_BL] == 0 && ms <= PROFILE_FADE_OUT_MS + 5);
    }
    if (now != (changed ? after : before)) { CHECK(!"a picture of neither layout"); return; }
  }
  CHECK(changed && pins[PIN_TFT_BL] == 255 && !m.ui.animating());
}

enum Look { REST, RESULT, RECALLED, RECALLED_NEXT };

// What the screen must look like, reached straight from its start
static Picture lookFrom(const Settings &chosen, Look look) {
  FedInterface m(chosen);
  m.run(1000);
  if (look == RESULT) {   // of the coffee that recall() gives
    m.s.active = true;
    m.s.state = EXTRACTION_RUNNING;
    m.s.volumeTenths = 424;
    m.s.durationSeconds = 31;
    m.run(100);
    m.s.active = false;
    m.s.state = EXTRACTION_FINISHED;
  } else if (look == RECALLED || look == RECALLED_NEXT) {
    recall(m.s, false);
    if (look == RECALLED_NEXT) recallNext(m.s);
  }
  m.run(1000);
  return picture();
}

static void pastCoffeeOverClean() {
  const Picture restClean = lookFrom(clean(), REST), result = lookFrom(settings(), RESULT);
  const Picture first = lookFrom(settings(), RECALLED), second = lookFrom(settings(), RECALLED_NEXT);
  CHECK(sameValues(first, result) && !sameValues(first, second) && !sameValues(restClean, lookFrom(settings(), REST)));

  FedInterface m(clean());
  m.run(1000);
  CHECK(picture() == restClean);

  recall(m.s, false);
  layoutChanges(m, first);
  CHECK(picture() == first);

  // From one coffee to the next, and before the fade of the first one is over
  recallNext(m.s);
  valuesFade(m, second);
  CHECK(picture() == second);
  recall(m.s, false);
  m.s.pastCoffee.changes = 3;
  m.run(FADE_OUT_MS / 2);
  recallNext(m.s);
  m.run(1000);
  CHECK(picture() == second);

  // Closed: the steps and the time of the programme are back, nothing of the coffee is left
  m.pastCoffeesClosed();
  layoutChanges(m, restClean);
  CHECK(picture() == restClean);
}

// The programme of the utility runs: this step, its pump on or in the pause after it
static void programme(MachineSnapshot &s, uint8_t step, bool pumps) {
  s.active = s.utility = true;
  s.state = EXTRACTION_MANUAL;
  s.step = step;
  s.stepCount = 5;
  s.stepPumps = pumps;
}

static void stops(MachineSnapshot &s) {
  s.active = false;
  s.state = EXTRACTION_FINISHED;
  s.step = s.stepCount = 0;
  s.stepPumps = s.programmePaused = false;
}

// The screen drawn step by step is the one drawn at once
static void sameAsFresh(FedInterface &m) {
  const Picture shown = picture();
  drawNewScreen(UserInterfaceTestAccess::screen(m.ui));
  CHECK(picture() == shown);
}

// The first row from now on: the old look fades out, the new one fades in, never both, and the new one is what a fresh drawing gives
static void rowFades(FedInterface &m) {
  const Picture before = picture();
  std::vector<Picture> frames;
  for (uint32_t ms = 1; ms <= FADE_OUT_MS + FADE_IN_MS + 100; ms++) {
    m.run(1);
    frames.push_back(picture());
  }
  const Picture after = picture();
  bool oldSeen = false, newSeen = false;
  for (uint32_t ms = 0; ms < frames.size(); ms++) {
    const bool leaving = ms < FADE_OUT_MS;
    CHECK(rowInside(frames[ms], leaving ? before : after, leaving ? oldSeen : newSeen, inCounterRow));
  }
  CHECK(oldSeen && newSeen && !sameRow(before, after, inCounterRow));
  sameAsFresh(m);
}

// The programme of "Clean" from its rest and back, with and without the scale: the same picture in both
static void stepsOfClean(bool scale, std::vector<Picture> &looks) {
  FedInterface m(clean());
  rest(m.s, scale ? WEIGHT : TARGET_ML);
  m.run(2000);   // (past the battery of the scale)
  sameAsFresh(m);
  looks.push_back(picture());
  const Picture restClean = picture();

  for (int phase = 0; phase < 9; phase++) {
    programme(m.s, (uint8_t)(phase / 2 + 1), phase % 2 == 0);
    m.s.phaseSecondsLeft = 90 - 10 * phase;
    rowFades(m);
    looks.push_back(picture());

    // The seconds and the weight go on: nothing of the row is sent again
    static long inRow;
    inRow = 0;
    pixelSent() = [](int16_t x, int16_t y, uint16_t) { inRow += inCounterRow(y * 240 + x); };
    for (int second = 1; second < 4; second++) {
      m.s.phaseSecondsLeft--;
      m.s.scaleGrams += 1.7f;
      m.run(400);
    }
    pixelSent() = nullptr;
    CHECK(inRow == 0);
  }
  stops(m.s);
  rowFades(m);
  CHECK(picture() == restClean);

  // A flush over it: its water in the row, the scale or not, with FLUSH, which then blinks; then the steps again
  m.s.active = true;
  m.s.utility = true;
  m.s.state = EXTRACTION_FLUSHING;
  m.s.flushTenths = 57;
  m.s.phaseSecondsLeft = 4;
  const auto tagComes = [&m] {
    m.run(1000);
    while (!tagVisible(UserInterfaceTestAccess::screen(m.ui))) m.run(1);
  };
  m.run(FADE_OUT_MS + FADE_IN_MS - 2);
  CHECK(tagVisible(UserInterfaceTestAccess::screen(m.ui)));   // (its first blink waits for the end of the fade of its row)
  tagComes();
  CHECK(!sameRow(picture(), restClean, inCounterRow));
  sameAsFresh(m);
  looks.push_back(picture());
  m.s.flushTenths = 123;   // (a digit more: its "ml" moves)
  m.run(1);
  sameAsFresh(m);
  looks.push_back(picture());
  while (tagVisible(UserInterfaceTestAccess::screen(m.ui))) m.run(1);
  CHECK(!sameRow(picture(), looks.back(), inCounterRow));
  tagComes();
  CHECK(picture() == looks.back());
  stops(m.s);
  m.run(1000);
  CHECK(picture() == restClean);

  // The scale comes or goes at rest: the row does not change
  rest(m.s, scale ? TARGET_ML : WEIGHT);
  m.run(3000);
  CHECK(picture() == restClean);
}

static void stepsWithAndWithoutScale() {
  std::vector<Picture> alone, weighed;
  stepsOfClean(false, alone);
  stepsOfClean(true, weighed);
  CHECK(alone.size() == 12 && weighed.size() == 12);
  for (size_t i = 0; i < alone.size(); i++) CHECK(alone[i] == weighed[i]);
}

// The profile changes on the profile screen: the volume of the coffee, then the steps, nothing of the other look left
static void fromCleanToCoffeeAndBack() {
  const Picture restClean = lookFrom(clean(), REST);
  FedInterface m(clean());
  m.run(1000);
  const auto turnTo = [&](bool utility) {
    do { UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1); m.run(200); }
    while ((UserInterfaceTestAccess::editor(m.ui).settings().utility != 0) != utility);
    m.run(6000);
    sameAsFresh(m);
  };
  turnTo(false);
  CHECK(!sameRow(picture(), restClean));
  turnTo(true);
  CHECK(picture() == restClean);

  // A setting of the coffee under it comes from the phone: the steps stay
  Settings changed = clean();
  changed.volume = 33;
  m.ui.settingsReplaced(changed);
  m.run(1000);
  CHECK(picture() == restClean);
}

// Something starts over the past coffee: from there on, the screen is the one of "Clean" as from its rest
static void whatFollowsPastCoffeeOverClean() {
  for (ExtractionState state : {EXTRACTION_MANUAL, EXTRACTION_FLUSHING}) {
    Picture running[2], after[2];
    for (int recalled = 0; recalled < 2; recalled++) {
      FedInterface m(clean());
      m.run(1000);
      if (recalled) recall(m.s, false);
      m.run(1000);

      m.pastCoffeesClosed();
      m.s.active = true;
      m.s.utility = true;
      m.s.state = state;
      m.s.phaseSecondsLeft = 5;
      if (state == EXTRACTION_MANUAL) programme(m.s, 1, true);
      m.run(1000);
      while (tagBlinking(UserInterfaceTestAccess::screen(m.ui)) && !tagVisible(UserInterfaceTestAccess::screen(m.ui))) m.run(1);
      running[recalled] = picture();

      m.s.active = false;
      m.s.state = EXTRACTION_FINISHED;
      m.run(1000);
      after[recalled] = picture();
    }
    CHECK(running[0] == running[1] && after[0] == after[1] && after[0] == lookFrom(clean(), REST));
  }
}

// ----- The layout of "Clean": no temperature, the counter and the time in large digits -----

// Every pixel of the picture is in the name, an icon, a row or the ring of that layout
static bool onlyCleanLayout(const Picture &p) {
  const auto inside = [](int x, int y, int left, int top, int width, int height) {
    return x >= left && x < left + width && y >= top && y < top + height;
  };
  for (int i = 0; i < 240 * 240; i++) {
    const int x = i % 240, y = i / 240, dx = 2 * x - 239, dy = 2 * y - 239;
    if (p[i] == COLOR_BG || dx * dx + dy * dy > 4 * 110 * 110) continue;
    if (inside(x, y, TOP_ZONE_X, 27, TOP_ZONE_WIDTH, 13) || inside(x, y, UTILITY_DROP_X, UTILITY_DROP_Y, ICON_DROP_WIDTH, ICON_DROP_HEIGHT) ||
        inside(x, y, UTILITY_CLOCK_X, UTILITY_CLOCK_Y, ICON_CLOCK_WIDTH, ICON_CLOCK_HEIGHT) || inCounterRow(i) ||
        inside(x, y, UTILITY_ZONE_X, UTILITY_TIME_ZONE_Y, UTILITY_ZONE_WIDTH, UTILITY_ZONE_HEIGHT)) continue;
    return false;
  }
  return true;
}

// Whatever the temperature, the heater and the pressure do, nothing of them is sent, at rest nor while the programme or a flush runs
static void cleanHasNoTemperature() {
  for (int what = 0; what < 3; what++) {
    FedInterface m(clean());
    m.s.pressurePresent = m.s.pressureValid = true;
    m.run(1000);
    if (what == 1) programme(m.s, 2, true);
    if (what == 2) {
      m.s.active = m.s.utility = true;
      m.s.state = EXTRACTION_FLUSHING;
    }
    m.run(1000);
    CHECK(onlyCleanLayout(picture()));

    static long sentAbove;
    sentAbove = 0;
    pixelSent() = [](int16_t, int16_t y, uint16_t) { sentAbove += y < UTILITY_TAG_ZONE_Y; };
    for (int pass = 0; pass < 20; pass++) {
      m.s.celsius -= 3.3f;
      m.s.bar += 0.4f;
      m.s.heaterOn = !m.s.heaterOn;
      m.run(100);
    }
    pixelSent() = nullptr;
    CHECK(sentAbove == 0 && onlyCleanLayout(picture()));
  }
}

// The drop (its level, its number, its blinking) is the one of a coffee, at the place of this layout
static void dropOfClean() {
  for (int look : {WATER_LOOK_FILL, WATER_LOOK_NUMBER}) {
    Picture drops[2][5];
    for (int utility = 0; utility < 2; utility++) {
      Settings chosen = utility ? clean() : settings();
      chosen.waterLook = look;
      FedInterface m(chosen);
      const int left = utility ? UTILITY_DROP_X : ICON_DROP_X, top = utility ? UTILITY_DROP_Y : ICON_DROP_Y;
      const int levels[5] = {-1, 7, 60, 100, 0};
      for (int i = 0; i < 5; i++) {
        m.s.waterPercent = (int8_t)levels[i];
        m.s.tankEmpty = levels[i] == 0;
        m.run(i < 4 ? 1000 : 10);   // (empty: hidden first)
        for (int y = 0; y < ICON_DROP_HEIGHT; y++) {
          for (int x = 0; x < ICON_DROP_WIDTH; x++) drops[utility][i].push_back(frameBuffer[(top + y) * 240 + left + x]);
        }
      }
      if (utility) CHECK(onlyCleanLayout(picture()));
      m.run(DROP_BLINK_MS);
      sameAsFresh(m);
    }
    for (int i = 0; i < 5; i++) CHECK(drops[0][i] == drops[1][i]);
    CHECK(drops[0][1] != drops[0][2] && drops[0][4] != drops[0][0]);
  }
}

// The steaming mode and its cooldown over "Clean": the screen of a coffee profile, with its temperature; then the layout of "Clean" again
static void steamingOverClean() {
  Picture steaming[2], cooling[2], after[2];
  for (int utility = 0; utility < 2; utility++) {
    FedInterface m(utility ? clean() : settings());
    m.run(1000);
    m.s.steaming = true;
    m.s.celsius = 133;
    m.run(1000);
    m.s.celsius = 135;
    m.run(1000);
    steaming[utility] = picture();
    m.s.steaming = false;
    m.s.cooldown = true;
    m.s.celsius = 118;
    m.run(1000);
    cooling[utility] = picture();
    m.s.cooldown = false;
    m.s.celsius = 92.4f;
    m.run(1000);
    after[utility] = picture();
  }
  CHECK(steaming[0] == steaming[1] && cooling[0] == cooling[1] && steaming[0] != cooling[0]);
  CHECK(after[0] == lookFrom(settings(), REST) && after[1] == lookFrom(clean(), REST));
}

// With "Clean" chosen nothing is said of a probe fault (decided by the user 2026-12-28): the same screen, frame by frame. "ERR" is there with whatever
// else is shown, wherever the fault came
static void probeFaultOverClean() {
  FedInterface good(clean()), m(clean());
  // (the two machines share the frame buffer: each draws its whole screen before it is looked at)
  const auto look = [](FedInterface &f) { drawNewScreen(UserInterfaceTestAccess::screen(f.ui)); return picture(); };
  good.run(1000);
  m.run(1000);
  for (int when = 0; when < 4; when++) {   // at rest, while a step runs, in a flush, after them
    for (FedInterface *f : {&good, &m}) {
      if (when == 1) programme(f->s, 2, true);
      if (when == 2) { stops(f->s); f->s.active = true; f->s.state = EXTRACTION_FLUSHING; f->s.phaseSecondsLeft = 5; }
      if (when == 3) stops(f->s);
      if (f == &m) f->s.temperatureValid = false;
      f->run(1000);
    }
    CHECK(look(good) == look(m));
  }

  // The frames too, from the pass of the fault on
  Picture frames[2];
  for (int lost = 0; lost < 2; lost++) {
    FedInterface f(clean());
    programme(f.s, 1, true);
    f.run(1000);
    f.s.temperatureValid = !lost;
    f.run(1);
    frames[lost] = picture();
  }
  CHECK(frames[0] == frames[1]);
}

// "ERR" as soon as the temperature has its place again, the fault come while "Clean" ran: what a coffee profile shows, to the pixel
static void probeFaultLeavingClean() {
  enum Next { COFFEE, RECALL, STEAM, NEXTS };
  Picture shown[NEXTS][2], healthy[NEXTS];
  for (int next = 0; next < NEXTS; next++) {
    for (int start = 0; start < 3; start++) {   // over a coffee profile, over "Clean", over "Clean" with a good probe
      FedInterface m(start ? clean() : settings());
      m.run(1000);
      if (start) {
        programme(m.s, 3, true);
        m.run(500);
      }
      m.s.temperatureValid = start == 2;
      m.run(500);
      if (start) stops(m.s);
      m.run(1000);
      if (next == COFFEE && start) {
        do { UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1); m.run(200); } while (UserInterfaceTestAccess::editor(m.ui).settings().utility);
        while (UserInterfaceTestAccess::editor(m.ui).settings().profile != settings().profile) { UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1); m.run(200); }
        m.run(6000);
      }
      if (next == RECALL) recall(m.s, false);
      if (next == STEAM) m.s.steaming = true;
      m.run(1000);
      (start == 2 ? healthy[next] : shown[next][start]) = picture();
      sameAsFresh(m);
    }
    // (under the name: over a past coffee it is the one of the profile chosen)
    CHECK(std::equal(shown[next][0].begin() + UNDER_NAME_Y * 240, shown[next][0].end(), shown[next][1].begin() + UNDER_NAME_Y * 240));
    CHECK(shown[next][1] != healthy[next]);
  }
}

// From a phase of "Clean" to the next: the arc goes back to 0 while the tag fades, each frame being a ring of one lit arc from 12 o'clock with its dot (the
// one a fresh drawing gives), and in the end the whole screen is the one of a fresh drawing
static void arcFromPhaseToPhase() {
  const auto ringOnly = [](const Picture &p) {
    Picture ring(p);
    for (int i = 0; i < 240 * 240; i++) {
      const double r = hypot(i % 240 - 119.5, i / 240 - 119.5);
      if (r <= ARC_OUTER_RADIUS - ARC_WIDTH - 0.6) ring[i] = COLOR_BG;
    }
    return ring;
  };
  for (bool pumps : {true, false}) {
    FedInterface m(clean());
    m.run(1000);
    programme(m.s, 2, pumps);
    m.s.phaseSecondsLeft = 60;
    for (int ms = 0; ms <= 2000; ms++) { m.s.phaseProgress = ms / 2000.0f; m.run(1); }
    m.run(ARC_CLOSED_MS);
    CHECK(arcDrawn(UserInterfaceTestAccess::screen(m.ui)) == ARC_SEGMENTS);

    programme(m.s, pumps ? 2 : 3, !pumps);
    int before = ARC_SEGMENTS, frames = 0, emptyAt = -1;
    for (int ms = 0; ms < 1500; ms++) {
      m.s.phaseProgress = ms / 9700.0f;
      m.run(1);
      const int shown = arcDrawn(UserInterfaceTestAccess::screen(m.ui));
      if (emptyAt < 0 && shown <= 2) emptyAt = ms;
      if (shown == before) continue;
      CHECK(before - shown <= ARC_SEGMENTS_PER_UPDATE && (emptyAt >= 0 || shown < before));
      before = shown;
      frames++;
      const Picture now = picture();
      eraseArc();
      ProgressRing fresh;
      fresh.showStep(1.0f);   // (its faint circle comes with its first segments)
      fresh.step(ARC_SEGMENTS, false);
      fresh.showStep((shown + 0.4f) / ARC_SEGMENTS);
      fresh.step(ARC_SEGMENTS, false);
      CHECK(ringOnly(picture()) == ringOnly(now));
      std::copy(now.begin(), now.end(), frameBuffer);
    }
    CHECK(frames >= ARC_SEGMENTS / ARC_SEGMENTS_PER_UPDATE && emptyAt >= 0 && emptyAt < 600);
    while (!tagVisible(UserInterfaceTestAccess::screen(m.ui))) m.run(1);
    sameAsFresh(m);
    stops(m.s);
    m.s.phaseProgress = -1.0f;
    m.run(1000);
    CHECK(picture() == lookFrom(clean(), REST));
  }
}

// The recall opened, closed and started from at any moment of a fade: one layout at a time, and in the end the picture of a fresh drawing
static void layoutsAtAnyMoment() {
  const auto dropIn = [](int left, int top) {   // the lowest rows of its outline
    for (int x = left + 8; x < left + 24; x++) {
      if (frameBuffer[(top + ICON_DROP_HEIGHT - 3) * 240 + x] != COLOR_BG) return true;
    }
    return false;
  };
  for (uint32_t moment = 1; moment < 700; moment += moment < 260 ? 7 : 60) {
    for (int next = 0; next < 4; next++) {
      FedInterface m(clean());
      m.run(1000);
      const auto step = [&](uint32_t ms) {
        for (uint32_t i = 0; i < ms; i++) {
          m.run(1);
          CHECK(dropIn(UTILITY_DROP_X, UTILITY_DROP_Y) != dropIn(ICON_DROP_X, ICON_DROP_Y));
        }
      };
      recall(m.s, false);
      step(moment);
      if (next < 3) m.pastCoffeesClosed();
      if (next == 0) step(moment / 2 + 1), recallNext(m.s), m.s.pastCoffee.open = m.s.pastCoffee.ready = true;
      if (next == 1) programme(m.s, 1, true);
      if (next == 3) recallNext(m.s);
      step(1000);
      sameAsFresh(m);
      if (next == 1 || next == 2) CHECK(onlyCleanLayout(picture()));
    }
  }
}

// The pause: the tag alone changes, by the fade of the row; over the profile screen and back on Clean the same picture, on a coffee nothing of it
static void pauseOfClean() {
  for (bool pumps : {true, false}) {
    FedInterface m(clean());
    m.run(1000);
    programme(m.s, 3, pumps);
    m.s.phaseSecondsLeft = 45;
    m.s.phaseProgress = 0.4f;
    m.run(3000);
    const Picture runs = picture();
    m.s.programmePaused = true;
    rowFades(m);
    const Picture paused = picture();
    CHECK(paused != runs && onlyCleanLayout(paused));
    for (int i = 0; i < 240 * 240; i++) CHECK(paused[i] == runs[i] || inCounterRow(i));
    m.run(20000);
    CHECK(picture() == paused);

    UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1);
    m.run(1000);
    CHECK(UserInterfaceTestAccess::screen(m.ui).profileScreen() && picture() != paused);
    sameAsFresh(m);
    UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1);
    m.run(1000);
    UserInterfaceTestAccess::adjustActiveParameter(m.ui, -1);
    m.run(PROFILE_NAME_SHOW_MS + 2000);
    CHECK(!UserInterfaceTestAccess::screen(m.ui).profileScreen() && picture() == paused);
    sameAsFresh(m);

    m.s.programmePaused = false;
    rowFades(m);
    CHECK(picture() == runs);

    // Given up for another profile: the usual rest screen of a coffee
    m.s.programmePaused = true;
    m.run(1000);
    UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1);
    UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1);
    UserInterfaceTestAccess::adjustActiveParameter(m.ui, 1);   // (past "Descale")
    m.run(PROFILE_NAME_SHOW_MS + 200);
    stops(m.s);
    m.s.phaseProgress = -1.0f;
    m.run(2000);
    CHECK(!onlyCleanLayout(picture()));
    sameAsFresh(m);
  }
}

int main() {
  cleanHasNoTemperature();
  dropOfClean();
  steamingOverClean();
  arcFromPhaseToPhase();
  pauseOfClean();
  probeFaultOverClean();
  probeFaultLeavingClean();
  layoutsAtAnyMoment();
  stepsWithAndWithoutScale();
  fromCleanToCoffeeAndBack();
  pastCoffeeOverClean();
  whatFollowsPastCoffeeOverClean();
  settingsEndResult(true);
  settingsEndResult(false);
  settingsOverPastCoffee();
  settingsOverWeighed(false, TARGET_ML);
  settingsOverWeighed(false, WEIGHT);
  settingsOverWeighed(true, TARGET_ML);
  pastCoffeeCloses(true, TARGET_ML);
  pastCoffeeCloses(false, TARGET_G);
  pastCoffeeCloses(true, WEIGHT);
  pastCoffeeCloses(false, WEIGHT);
  resultUnderTheWeight();
  warmUpEnds();
  if (fails == 0) printf("test_fade_feed: ALL OK\n");
  return fails ? 1 : 0;
}
