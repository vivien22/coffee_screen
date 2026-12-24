// What ui/ScreenFeed shows when something leaves the screen for the target at rest, with the fades of the machine (test_machine is built
// without them): the old number fades out with ITS unit, the target fades in with the one of the rest. The snapshots are made by hand;
// the real ScreenFeed, ScreenController and display draw into the frame buffer of the GFX stub, for some cases under the whole UserInterface.
#include <cstdio>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/ui/ScreenFeed.h"
#include "src/user/ui/UserInterface.h"
#include "ScreenRig.h"   // the screen with the editor of the machine
#include "src/user/display/Layout.h"
#include "TestSupport.h"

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

  FedInterface() {
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = HIGH;
    s.temperatureValid = true;
    s.celsius = 92.4;
    ui.begin(settings());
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
  void selectPushed(bool) override {}
  void tareAsked() override {}
  void pastCoffeesTurned(int16_t, bool) override {}
  void steamSwitched(bool) override {}
  void settingsValidated(const Settings &) override {}
  void cupWeightEntered(uint8_t, bool) override {}
};

static bool inVolumeRow(int i) {
  const int x = i % 240, y = i / 240;
  return x >= VOLUME_ZONE_X && x < VOLUME_ZONE_X + VOLUME_ZONE_WIDTH && y >= VOLUME_ZONE_Y && y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT;
}

// The volume row of the frame draws nothing outside of what the other picture draws there; ink: something is drawn
static bool rowInside(const Picture &frame, const Picture &other, bool &ink) {
  for (int i = 0; i < 240 * 240; i++) {
    if (inVolumeRow(i) && frame[i] != COLOR_BG) {
      ink = true;
      if (other[i] == COLOR_BG) return false;
    }
  }
  return true;
}

static bool sameRow(const Picture &a, const Picture &b) {
  for (int i = 0; i < 240 * 240; i++) {
    if (inVolumeRow(i) && a[i] != b[i]) return false;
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

// ----- The settings mode over a graph (asked by the user 2026-12-24) -----

enum Over { OVER_REST, OVER_RESULT, OVER_RESULT_WITHOUT_GRAPH, OVER_PAST_COFFEE };

// The two halves of section 4 of a pass, one pass per millisecond
static void passes(FedScreen &m, uint32_t ms) {
  for (uint32_t i = 0; i < ms; i++) {
    m.s.at = ++t;
    m.feed.showExtraction(m.s);
    m.feed.showStatus(m.s);
    m.screen.update(t);
  }
}

static const uint8_t RESULT_TENTHS[] = {10, 50, 90, 90, 90, 90, 90, 40};

// The curve recorded so far: another count is another version
static void curve(FedScreen &m, uint16_t count) {
  m.s.pressureCurve.tenths = RESULT_TENTHS;
  m.s.pressureCurve.count = count;
  m.s.pressureCurve.total = sizeof(RESULT_TENTHS);
  m.s.pressureCurve.version = newCurveVersion();
  m.s.pressureCurve.recording = 1000;
}

static void extraction(FedScreen &m, bool graph) {
  m.s.active = true;
  m.s.state = EXTRACTION_RUNNING;
  m.s.volumeTenths = 424;
  m.s.durationSeconds = 31;
  m.s.pressureCurve = PressureCurve();
  passes(m, 100);

  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  if (graph) curve(m, 5);
  passes(m, 1000);
}

static void show(FedScreen &m, Over over) {
  m.s.celsius = 92.4;
  passes(m, 1000);
  if (over == OVER_PAST_COFFEE) {
    recall(m.s, false);
    passes(m, 1000);
  } else if (over != OVER_REST) {
    extraction(m, over == OVER_RESULT);
  }
}

static void enterMode(FedScreen &m) {
  m.input.enterSettingsMode();
  m.s.pastCoffee.open = m.s.pastCoffee.ready = false;   // (the gesture closes it: UserInterface::userEvent())
}

static Picture modePicture(Over over) {
  FedScreen m;
  show(m, over);
  enterMode(m);
  passes(m, 1000);
  return picture();
}

static Picture leftPicture(Over over) {
  FedScreen m;
  show(m, over);
  enterMode(m);
  passes(m, 1000);
  m.input.endSettingsMode();
  passes(m, 1000);
  return picture();
}

// The same everywhere but in the rows of the volume and of the duration: the ring, the name, the temperature and its icon
static bool sameAroundTheNumbers(const Picture &a, const Picture &b) {
  for (int i = 0; i < 240 * 240; i++) {
    const int y = i / 240;
    const bool inside = (i % 240 - 120) * (i % 240 - 120) + (y - 120) * (y - 120) < CONTENT_RADIUS * CONTENT_RADIUS;
    if (!(inside && y >= VOLUME_ZONE_Y) && a[i] != b[i]) return false;
  }
  return true;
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

// The graph goes at the entry, the temperature row comes, and the exit does not bring the graph back: at no pass
static void settingsOverResult() {
  const Picture restMode = modePicture(OVER_REST);
  const Picture resultMode = modePicture(OVER_RESULT_WITHOUT_GRAPH), resultLeft = leftPicture(OVER_RESULT_WITHOUT_GRAPH);

  FedScreen m;
  show(m, OVER_RESULT);
  CHECK(graphOnScreen());

  enterMode(m);
  passes(m, 100);   // (the ring first, then the top)
  for (uint16_t count = 6; count <= sizeof(RESULT_TENTHS); count++) {
    curve(m, count);   // a sample of the tail: not drawn any more
    for (int i = 0; i < 300; i++) { passes(m, 1); CHECK(!graphOnScreen()); }
  }
  CHECK(!m.screen.animating());
  CHECK(sameAroundTheNumbers(picture(), restMode));
  CHECK(picture() == resultMode);   // the numbers of the result stay

  m.input.endSettingsMode();
  for (int i = 0; i < 1000; i++) { passes(m, 1); CHECK(!graphOnScreen()); }
  CHECK(m.feed.resultShown() && picture() == resultLeft);

  // A flush: the result comes back after it, still without its graph
  m.s.active = true;
  m.s.state = EXTRACTION_FLUSHING;
  passes(m, 500);
  m.s.active = false;
  m.s.state = EXTRACTION_FINISHED;
  for (int i = 0; i < 1000; i++) { passes(m, 1); CHECK(!graphOnScreen()); }
  CHECK(m.feed.resultShown() && picture() == resultLeft);

  // The next extraction has its graph
  extraction(m, true);
  CHECK(m.feed.resultShown() && graphOnScreen());
}

static void settingsOverPastCoffee() {
  const Picture restMode = modePicture(OVER_REST), restLeft = leftPicture(OVER_REST);

  FedScreen m;
  show(m, OVER_PAST_COFFEE);
  CHECK(graphOnScreen());

  enterMode(m);
  passes(m, 1000);
  CHECK(picture() == restMode);

  m.input.endSettingsMode();
  for (int i = 0; i < 1000; i++) { passes(m, 1); CHECK(!graphOnScreen()); }
  CHECK(picture() == restLeft);
}

int main() {
  settingsOverResult();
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
