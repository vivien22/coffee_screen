// Random walks through the whole interface: the ring, the graph, the settings mode, what runs, the past coffees, the steaming mode and the
// standby, mixed in any order and at any moment of a fade (the other random tests have one or two of them each). The gestures are levels on the
// pins; the real UserInterface, ScreenFeed, ScreenController and display draw into the frame buffer of the GFX stub. The control is
// ModelControl, a small one made here: it goes through the same states as the machine, faster, with numbers drawn at random. One walk in four
// starts with "Clean" chosen, whose layout has other places.
//
// Checked on every pass:
//   - nothing but the ring is drawn beyond CONTENT_RADIUS;
//   - no graph is drawn while something runs, nor next to the ring of a mode that fades out;
//   - while the drops of an extraction are counted, the held encoder has no arc;
//   - the arc of a coffee never goes back, stands still during the wait, and closes in the time of the last drops only after a stop on the
//     target; it is gone with the result, or ARC_CLOSED_MS after that time;
//   - the graph of the result, drawn whole at the stop, and a step of the arc have a pass each;
//   - a frame of that fade has its pass for itself: no row is drawn in it (but when a past coffee arrives just then);
//   - the ring never has two parts at full brightness;
//   - the scale of a coffee: never while something runs but to go, a part of it and a whole graph have a pass each.
// And at the end of each walk, once nothing moves any more: the screen is the one a fresh drawing gives, nothing is still "animating" (the
// data flash would wait for ever), and no window of the screen was left unfinished.
//
//   test_screen_walk [walks] [first]   more walks, or others: every one has its own seed, and must pass whatever the numbers it draws
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>
#include "src/common/config/Config.h"
#include "src/user/ui/UserInterface.h"
#include "MachineTestAccess.h"
#include "ScreenControllerTestAccess.h"
#include "src/user/display/Layout.h"
#include "TestSupport.h"
#include "PlaceOf.h"

uint16_t frameBuffer[240 * 240];

static const int WALKS = 500;

// Not rand(): its numbers are not the same on Windows and on Linux, and a walk that fails must fail everywhere
static uint32_t randomState = 1;
static uint32_t below(uint32_t n) {
  randomState = randomState * 1664525u + 1013904223u;
  return (randomState >> 8) % n;
}

static ScreenController &screenOf(UserInterface &ui) { return UserInterfaceTestAccess::screen(ui); }

// ----- The hand: levels on the pins, each at its time

struct Move { int pin, level; };
static std::multimap<unsigned long, Move> hand;
static unsigned long turnsEnd = 0;   // the detents follow each other

static void moveHand() {
  while (!hand.empty() && hand.begin()->first <= t) {
    const Move move = hand.begin()->second;
    hand.erase(hand.begin());
    pins[move.pin] = move.level;
    stubInterrupt(move.pin);
  }
}

static void at(unsigned long when, int pin, int level) { hand.insert(std::make_pair(when, Move{pin, level})); }

static void push(int pin, unsigned long length, unsigned long later = 0) {
  at(t + later, pin, LOW);
  at(t + later + length, pin, HIGH);
}

// One detent, after the one before, `later` ms from now at the earliest
static void turn(bool right, unsigned long later = 0) {
  const int first = right ? PIN_ENCODER_GB : PIN_ENCODER_GA, second = right ? PIN_ENCODER_GA : PIN_ENCODER_GB;
  const unsigned long start = max(turnsEnd, t + later);
  at(start, first, LOW);
  at(start + 5, second, LOW);
  at(start + 10, first, HIGH);
  at(start + 15, second, HIGH);
  turnsEnd = start + 20;
}

// ----- The control

static uint8_t curve[CURVE_SAMPLES], setpoints[CURVE_SAMPLES], pastCurve[60];

// One coffee in four has none. The clock and the walk so far choose, not below(): the rare walks of main() keep their numbers
static Verdict anyVerdict() {
  const uint32_t any = (randomState ^ stubNow) * 2654435761u;
  Verdict v;
  v.speed = (Verdict::Speed)(any >> 30);
  v.lowPressure = (any >> 28 & 3) == 0;
  v.rateHundredths = (any >> 12) % 400;
  return v;
}

static bool oneInThree() { return ((randomState ^ stubNow) * 2654435761u >> 8) % 3 == 0; }   // (as anyVerdict())

struct ModelControl : MachineRequests {
  static const int FLUSH_SECONDS = 5, WAIT_SECONDS = 5, SHOT_SECONDS = 12, TAIL_SAMPLES = 10;

  MachineSnapshot s;
  bool scale = false, transducer = true;
  const ParameterEditor *editor = nullptr;   // where the profile chosen is
  bool cleaning() const { return editor && editor->utility(); }
  bool frozen = false;   // the end of a walk: the numbers stop where they are

  void begin() {
    s.temperatureValid = true;
    s.celsius = 92.4f;
    s.waterPercent = 60;
    s.pressurePresent = s.pressureValid = transducer;
    s.settingsLossMl = DEFAULT_LOSS_ML;
  }

  void step() {
    readPastCoffee();
    if (!frozen) {
      countDrops();
      runPhase();
      s.bar = 3 + t / 300 % 7;
    }
    s.pressureAdjustable = s.active && !s.noWaterError && s.state == EXTRACTION_RUNNING && s.pressureCurve.setpoints;
    s.scaleReady = s.scaleShown = scale;
    s.scaleGrams = !scale ? 0 : frozen ? 3.3f : t / 700 % 9 * 1.1f;
    s.at = t;
  }

  void stop(bool onTarget = false) {
    const bool shot = s.state <= EXTRACTION_RUNNING;
    s.active = s.noWaterError = s.stepPumps = s.programmePaused = false;
    s.step = s.stepCount = 0;
    s.phaseProgress = -1;
    s.state = EXTRACTION_FINISHED;
    if (!shot) {
      return;
    }
    s.settlePending = true;
    s.settleMs = 1000 + below(4000);
    s.endedOnTime = onTarget && oneInThree();
    s.endedOnTarget = onTarget && !s.endedOnTime;
    stoppedAt = t;
    settledAt = t + (below(4) ? s.settleMs : below(s.settleMs));   // (cut short: the cup taken off the scale)
    sampleAt = t + 500;
    if (s.pressureCurve.count >= 2) {   // the tail is still to come
      s.pressureCurve.total = s.pressureCurve.count + TAIL_SAMPLES;
    }
    s.calOffered = below(2);
    s.calEstimateMl = 38;
  }

  // ----- MachineRequests
  void activity(uint32_t when) override { s.lastActivityAt = when; }
  void wake() override { s.standby = false; }
  void tareAsked() override {}
  void settingsValidated(const Settings &settings) override {
    if (s.programmePaused && !settings.utility) {
      stop();
    }
  }
  void lossReset() override { s.settingsLossMl = DEFAULT_LOSS_ML; }
  void cupWeightEntered(uint8_t, bool) override { s.calOffered = false; }

  void startPushed() override {
    if (s.steaming) {
      return;
    }
    if (s.cooldown) {
      s.cooldown = false;
    } else if (s.noWaterError) {
      s.noWaterError = false;
    } else if (s.active && s.state == EXTRACTION_MANUAL) {   // the programme of "Clean": paused, then resumed where it was
      phaseAt = s.programmePaused ? t - pausedAfter : phaseAt;
      pausedAfter = t - phaseAt;
      s.programmePaused = !s.programmePaused;
    } else if (s.active) {
      stop();
    } else if (cleaning()) {
      endDrops();
      s.utility = true;
      startPhase(EXTRACTION_MANUAL);
    } else if (!s.settlePending) {
      s.utility = false;
      startShot();
    }
  }

  void stopAsked() override {
    if (s.active || s.cooldown) {
      s.cooldown = false;
      stop();
    }
  }

  void selectPushed(bool warm) override {
    if (s.steaming || s.cooldown || s.noWaterError) {
      return;
    }
    if (s.active && !warm) {
      if (s.state > EXTRACTION_RUNNING && (s.state != EXTRACTION_MANUAL || s.programmePaused)) {
        stop();
      }
    } else if (s.active) {
      if (s.state == EXTRACTION_FLUSHING) {
        s.state = EXTRACTION_WARMING;
        phaseAt = t;
      }
    } else if (cleaning()) {
      return;   // no flush nor warm up with a utility
    } else if (!warm) {   // (a flush keeps the numbers of the result)
      endDrops();
      startPhase(EXTRACTION_FLUSHING);
    } else if (!s.settlePending) {
      s.volumeTenths = s.durationSeconds = 0;
      s.weighed = false;
      startPhase(EXTRACTION_WARMING);
    }
  }

  void pastCoffeesTurned(int16_t older, bool) override {
    place = s.pastCoffee.open ? place + older : 0;
    if (place < 0) {
      pastCoffeesClosed();
      return;
    }
    s.pastCoffee.open = true;
    s.pastCoffee.ready = false;
    readAt = t + 70 + below(20);
  }
  void pastCoffeesClosed() override { s.pastCoffee.open = s.pastCoffee.ready = false; }

  void pressureTurned(int16_t steps) override {
    if (s.pressureAdjustable) {
      s.pressureTargetBar = constrain(s.pressureTargetBar + steps * PRESSURE_TURN_STEP_BAR, (float)PRESSURE_TARGET_MIN_BAR, (float)PRESSURE_TARGET_MAX_BAR);
      s.pressureTurns++;
    }
  }

  void steamSwitched(bool closed) override {
    s.standby = false;
    if (closed && !s.active && !s.settlePending) {
      s.steaming = true;
      s.cooldown = false;
      pastCoffeesClosed();
    } else if (!closed && s.steaming) {
      s.steaming = false;
      s.cooldown = below(2);
    }
  }

    unsigned long stoppedAt = 0, settledAt = 0;
    int coffees = 0;   // started so far

  private:
    unsigned long phaseAt = 0, pausedAfter = 0, sampleAt = 0, readAt = 0;
    int place = 0;   // among the past coffees
    int samplesToCome = 0;
    static const int LIVE_TOTAL = 60;

    void startPhase(ExtractionState state) {
      s.active = true;
      s.standby = false;
      s.state = state;
      s.phaseProgress = 0;
      phaseAt = t;
      s.pressureTurns = 0;
      s.pressureTargetBar = 6;
      pastCoffeesClosed();
    }

    void startShot() {
      s.volumeTenths = s.durationSeconds = 0;
      coffees++;
      s.netVolumeMl = 0;
      s.lossMl = 50;
      s.weighed = scale;
      s.calOffered = false;
      s.verdict = Verdict();

      const int samples = 20 + below(60);
      const bool regulated = below(2);
      for (int i = 0; i < CURVE_SAMPLES; i++) {   // (what follows the samples of the shot is its tail)
        curve[i] = i < samples ? below(125) : max(60 - 12 * (i - samples), 0);
        setpoints[i] = below(4) ? 90 : 0;
      }
      s.pressureCurve = PressureCurve();
      if (transducer) {
        s.pressureCurve.tenths = curve;
        s.pressureCurve.setpoints = regulated ? setpoints : nullptr;
        s.pressureCurve.total = LIVE_TOTAL;   // (its samples come one by one: runPhase())
        samplesToCome = samples;
        sampleAt = t + 500;
        s.pressureCurve.version = s.pressureCurve.recording = newCurveVersion();
      }
      startPhase(below(3) ? EXTRACTION_PREINFUSION : EXTRACTION_RUNNING);
    }

    void runPhase() {
      if (!s.active || s.noWaterError || s.programmePaused) {
        return;
      }
      // The curve grows while the shot runs, in a width that goes by steps
      PressureCurve &c = s.pressureCurve;
      if (s.state <= EXTRACTION_RUNNING && c.tenths && c.count < samplesToCome && (long)(t - sampleAt) >= 0) {
        c.count++;
        c.version = newCurveVersion();
        c.total = c.count < LIVE_TOTAL ? LIVE_TOTAL : 2 * LIVE_TOTAL;
        sampleAt += 500;
      }

      const float seconds = (t - phaseAt) / 1000.0f;
      switch (s.state) {
        case EXTRACTION_PREINFUSION:
          s.netVolumeMl = 4 * seconds;
          s.preinfusionTenths = max(100 - (int)(40 * seconds), 0);
          s.phaseProgress = -1;
          if (seconds > 2.5f) {
            s.state = EXTRACTION_PREINFUSION_WAIT;
            phaseAt = t;
          }
          break;
        case EXTRACTION_PREINFUSION_WAIT:
          s.phaseSecondsLeft = max(WAIT_SECONDS - (int)seconds, 0);
          if (seconds > WAIT_SECONDS) {
            s.state = EXTRACTION_RUNNING;
            phaseAt = t;
          }
          break;
        case EXTRACTION_RUNNING:
          s.phaseProgress = -1;
          s.netVolumeMl = 10 + 5 * seconds;
          s.volumeTenths = 30 * seconds;
          s.weighed = s.weighed && scale;   // (a scale that is lost: the flow sensors go on)
          break;
        case EXTRACTION_MANUAL:   // the programme of "Clean": a second and a half of pump, as much of pause
          s.stepCount = 5;
          s.step = min(1 + (int)(seconds / 3), 5);
          s.stepPumps = seconds - 3 * (s.step - 1) < 1.5f;
          s.phaseSecondsLeft = max(90 - (int)(6 * seconds), 0);
          s.phaseProgress = min(fmodf(seconds, 1.5f) / 1.2f, 1.0f);   // a circle for each
          break;
        default:   // a flush or a warm up
          s.phaseSecondsLeft = max(FLUSH_SECONDS - (int)seconds, 0);
          s.phaseProgress = min(seconds / FLUSH_SECONDS, 1.0f);
          if (s.state == EXTRACTION_WARMING) {
            s.volumeTenths = 40 * seconds;
          } else {
            s.flushTenths = 70 * seconds;
          }
          break;
      }
      if (s.state <= EXTRACTION_RUNNING) {
        s.durationSeconds = t / 1000 % 60;
      }
      if (seconds > (s.state <= EXTRACTION_RUNNING ? SHOT_SECONDS : s.state == EXTRACTION_MANUAL ? 15 : FLUSH_SECONDS)) {
        stop(true);
      }
    }

    // The water after the stop: a sample of the curve every 0.5 s, some more tenths, until the count ends (before the tail is whole, or after)
    void countDrops() {
      if (!s.settlePending) {
        return;
      }
      PressureCurve &c = s.pressureCurve;
      if (c.count < c.total && (long)(t - sampleAt) >= 0) {
        c.count++;
        c.version = newCurveVersion();
        s.volumeTenths += 3;
        sampleAt += 500;
      }
      if ((long)(t - settledAt) >= 0) {
        s.volumeTenths += 2;
        endDrops();
      }
    }

    void endDrops() {
      if (s.settlePending) {
        s.settlePending = false;
        s.pressureCurve.total = s.pressureCurve.count;
        s.verdict = anyVerdict();
      }
    }

    void readPastCoffee() {
      PastCoffee &past = s.pastCoffee;
      if (!past.open || past.ready || (long)(t - readAt) < 0) {
        return;
      }
      past.ready = true;
      past.changes++;
      past.number = below(256);
      past.profile = below(12);   // (some of a slot that nobody has)
      past.grams = below(2);
      past.volumeTenths = 200 + below(400);
      past.durationSeconds = 10 + below(50);
      for (uint8_t &tenths : pastCurve) {
        tenths = below(125);
      }
      past.verdict = anyVerdict();
      past.endedOnTime = oneInThree();
      past.curve.tenths = pastCurve;
      past.curve.setpoints = below(2) ? setpoints : nullptr;
      past.curve.count = past.curve.total = 20 + below(41);
      past.curve.version = newCurveVersion();
      past.curve.recording = 0;
    }
};

static Settings settings() {
  Settings s = {};
  s.profile = profileIndexOfSlot(0);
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

// ----- What a pass sends to the screen

enum Place : uint8_t { INSIDE, IN_GRAPH, IN_DROP, BEYOND, EDGE, IN_RING };
static uint8_t placeOf[240 * 240];
static int sliceAt[240 * 240];   // the slice of the ring whose middle is that pixel, -1 anywhere else
static bool sliceLit[ARC_SEGMENTS];

static struct Sent { bool whole, ring, graph, rows, beyond; } sent;

static void preparePlaces() {
  for (int y = 0; y < 240; y++) {
    for (int x = 0; x < 240; x++) {
      const double radius = hypot(x - 119.5, y - 119.5);
      Place place = INSIDE;
      if (radius > ARC_OUTER_RADIUS - ARC_WIDTH + 0.5) {
        place = IN_RING;
      } else if (radius > ARC_OUTER_RADIUS - ARC_WIDTH - 1.1) {
        place = EDGE;       // the smooth edge of the ring and its dot
      } else if (radius > CONTENT_RADIUS + 0.01) {
        place = BEYOND;
      } else if (y >= GRAPH_Y && y < GRAPH_Y + GRAPH_HEIGHT && x >= GRAPH_X && x < UNDER_NAME_X) {
        place = IN_GRAPH;   // the left end of the graph: no row goes there
      } else if (x >= ICON_DROP_X && x < VOLUME_ZONE_X && y >= VOLUME_ZONE_Y && y < VOLUME_ZONE_Y + VOLUME_ZONE_HEIGHT) {
        place = IN_DROP;    // it follows the tank, and blinks, whatever else is drawn
      }
      placeOf[y * 240 + x] = place;
      sliceAt[y * 240 + x] = -1;
    }
  }
  for (int slice = 0; slice < ARC_SEGMENTS; slice++) {
    const double angle = (slice + 0.5) * 2 * 3.14159265358979 / ARC_SEGMENTS, radius = ARC_OUTER_RADIUS - ARC_WIDTH / 2;
    sliceAt[(int)floor(120 - radius * cos(angle)) * 240 + (int)floor(120 + radius * sin(angle))] = slice;
  }
}

static void watchPixel(int16_t x, int16_t y, uint16_t color) {
  const int i = y * 240 + x;
  sent.whole |= i == 80;   // only a cleared screen reaches this place, on the first line and outside the disc
  switch (placeOf[i]) {
    case IN_RING:
      sent.ring = true;
      if (sliceAt[i] >= 0) sliceLit[sliceAt[i]] = color == COLOR_ICON;
      break;
    case BEYOND:   sent.beyond |= color != COLOR_BG; break;
    case IN_GRAPH: sent.graph |= color != COLOR_BG; break;
    case INSIDE:   sent.rows = true; break;
  }
}

// How many arcs at full brightness the ring has, all around; the dot of the scale may lie inside its lit part: one arc all the same
// (a slice that is lit and has not that color is under the dot)
static int litParts(const ScreenController &screen) {
  int parts = 0;
  for (int slice = 0; slice < ARC_SEGMENTS; slice++) {
    int before = slice;
    do before = (before + ARC_SEGMENTS - 1) % ARC_SEGMENTS; while (!sliceLit[before] && ringLook(screen, before) == ARC_LIT && before != slice);
    parts += sliceLit[slice] && !sliceLit[before];
  }
  return parts;
}

// ----- A walk

struct Walk {
  ModelControl control;
  UserInterface ui{control, control.s};
  ScreenController &screen = screenOf(ui);
  int timeSeen = 0;    // the passes with the tag TIME
  std::string story;   // what was done and when, printed at the first failure

  Walk(int number) : number_(number) {
    randomState = number + 1;
    for (int i = 0; i < 5; i++) below(2);   // (the first numbers of close seeds look alike)
    hand.clear();
    turnsEnd = 0;
    for (int pin : {(int)PIN_START_BUTTON, (int)PIN_SELECT_BUTTON, (int)PIN_STEAM_SWITCH, (int)PIN_ENCODER_GA, (int)PIN_ENCODER_GB}) {
      pins[pin] = HIGH;
    }
    control.scale = below(2);
    control.transducer = below(5) > 0;
    control.begin();
    Settings chosen = settings();
    if (number % 4 == 3) chosen.utility = profilePlace("clean");
    ui.begin(chosen);
    control.editor = &UserInterfaceTestAccess::editor(ui);
    ui.showFirstScreen();
  }

  void expect(bool right, const char *what) {
    if (right || failed_) {
      return;   // (one failure for a walk: the next ones often come from it)
    }
    failed_ = true;
    fails++;
    printf("FAIL walk %d: %s, at %lu:%s\n", number_, what, (unsigned long)t, story.c_str());
  }

  void pass(unsigned long ms) {
    const bool leaving = ringLeaving();   // the ring of the settings mode is in its fade out
    const uint8_t coffeesRead = control.s.pastCoffee.changes;
    const int coffee = control.coffees, arc = arcWanted(screen);
    const int scaleBefore = scaleSlices();
    const ExtractionState state = control.s.state;
    const bool ran = control.s.active;
    sent = Sent();
    t += ms;
    moveHand();
    ui.pollInputs();
    ui.checkSettingsTimeout(t);
    ui.checkPastCoffeeTimeout(t);
    ui.checkProfileChoice();
    control.step();
    ui.showMachine();
    ui.showStatus();
    ui.draw(t);

    expect(litParts(screen) <= 1, "two parts of the ring at full brightness");
    if (sent.whole || screen.steaming() || screen.coolingDown() || screen.profileScreen() || control.s.standby) {
      return;   // another screen, or the usual one drawn whole in the dark
    }
    expect(!sent.beyond, "something but the ring beyond CONTENT_RADIUS");
    expect(!(sent.graph && control.s.active && control.s.state > EXTRACTION_RUNNING), "a graph while a flush or a warm up runs");
    expect(!(sent.graph && ringLeaving()), "a graph next to the ring that fades out");
    expect(!(ran && !control.s.active && sent.graph && sent.ring), "the graph of the result and a step of the arc in one pass");
    // The tag TIME belongs to a coffee that the time ended, on the screen: never over what runs, nor on the target
    const bool past = control.s.pastCoffee.open;
    if (durationTagShown(screen) == PHASE_TAG_TIME) {
      timeSeen++;
      expect(!control.s.active && control.s.temperatureValid, "the tag TIME while something runs, or on a probe fault");
      expect(past || (control.s.endedOnTime && UserInterfaceTestAccess::feed(ui).resultShown()), "the tag TIME without its coffee");
    } else if (!control.s.active && control.s.temperatureValid && !past && UserInterfaceTestAccess::feed(ui).resultShown()) {
      expect(!control.s.endedOnTime, "the tag TIME is missing");
    }
    if (control.s.settlePending) {   // the drops of an extraction are counted
      expect(!holdArcShown(screen), "the arc of the held encoder over the one of the drops");
    }
    expect(!(sent.graph && sent.ring && (scaleBefore > 0 || scaleSlices() > 0)), "a graph and a part of the scale in one pass");
    expect(!(control.s.active && scaleSlices() > scaleBefore), "the scale comes while something runs");
    watchArc(coffee, arc, state);
    // (but a past coffee that arrives: it finishes at once what was fading, the pump is off)
    const bool coffeeArrives = control.s.pastCoffee.changes != coffeesRead;
    expect(coffeeArrives || !(leaving && ringLeaving() && sent.ring && sent.rows), "a row and a frame of the ring in one pass");
  }

  // The arc of a coffee, against the one of the pass before
  void watchArc(int coffeeBefore, int before, ExtractionState stateBefore) {
    const MachineSnapshot &s = control.s;
    const int arc = arcWanted(screen);
    const bool same = control.coffees == coffeeBefore;
    if (s.active && s.state <= EXTRACTION_RUNNING && same) {
      expect(arc >= before, "the arc goes back");
      expect(s.state != EXTRACTION_PREINFUSION_WAIT || stateBefore != EXTRACTION_PREINFUSION_WAIT || arc == before, "the arc moves in the wait");
    }
    // (the standby of the model can come while the encoder is held, unlike the one of the machine: the arc of the hold then stays until the
    // next thing that clears the ring)
    ofHold_ = holdArcShown(screen) || (ofHold_ && arc > 0 && !s.active);
    if (s.active || ofHold_ || control.coffees == 0) {
      return;
    }
    const unsigned long since = t - control.stoppedAt;
    if (s.settlePending && UserInterfaceTestAccess::feed(ui).resultShown()) {
      expect(arc >= before, "the arc goes back after the stop");
      expect(s.endedOnTarget || stateBefore != EXTRACTION_FINISHED || arc == before, "the arc moves after a stop by the user");
      expect(since >= s.settleMs || arc < ARC_SEGMENTS || before == ARC_SEGMENTS, "the circle is full before the end of the drops");
    } else if (!s.settlePending && (long)(t - control.settledAt) >= 0 && since >= s.settleMs + ARC_CLOSED_MS) {
      expect(arc == 0, "an arc is left");
    } else if (!UserInterfaceTestAccess::feed(ui).resultShown()) {
      expect(arc == 0, "an arc without its result");
    }
  }

  void gesture() {
    const MachineSnapshot &s = control.s;
    const int what = below(22);
    story += " " + std::to_string(what) + "@" + std::to_string(t);
    if (what < 3) {
      push(PIN_START_BUTTON, 60);
    } else if (what < 5) {
      push(PIN_SELECT_BUTTON, 60);
    } else if (what < 6) {
      push(PIN_SELECT_BUTTON, settingsModeOn(screen) && below(2) ? SETTINGS_RESET_HOLD_MS + 200 : 900);   // the defaults; warm up, or a hold given up
    } else if (what < 10) {
      // In or out of the settings mode, or both; sometimes with a turn right behind, during the fade of the ring
      const unsigned long held = LONG_PUSH_MS + 20 + below(80);
      const unsigned long again = what < 8 ? held + 200 + below(600) : 0;
      push(PIN_ENCODER_GA, held);
      if (again > 0) push(PIN_ENCODER_GA, held, again);
      if (below(2)) turn(below(3) == 0, again + held + 5 + below(60));
    } else if (what < 11) {
      push(PIN_ENCODER_GA, 200 + below(550));   // released before
    } else if (what < 17) {
      const bool right = what < 14;
      for (int detents = 1 + below(4); detents > 0; detents--) turn(right);
    } else if (what < 18) {
      at(t, PIN_STEAM_SWITCH, pins[PIN_STEAM_SWITCH] == LOW ? HIGH : LOW);
    } else if (what < 19) {
      if (s.active && s.state <= EXTRACTION_RUNNING) {
        control.s.noWaterError = !s.noWaterError;
      } else if (!s.active && !s.steaming && !s.cooldown) {
        control.s.standby = !s.standby;
      }
    } else if (what < 20) {
      control.s.temperatureValid = below(4) > 0;
    } else if (what < 21) {
      if (below(2)) control.scale = !control.scale;
      else control.s.waterPercent = below(100);
    } else {
      control.s.cooldown = false;
      control.s.heaterOn = !s.heaterOn;
    }
  }

  void walk() {
    for (int gestures = 4 + below(14); gestures > 0; gestures--) {
      gesture();
      // Often the next one comes during the fades of this one, sometimes long after
      const unsigned long until = t + (below(3) ? below(400) : below(3) ? 1000 : below(9000));
      do pass(1 + below(below(4) ? 6 : 25)); while (t < until);
    }
  }

  void settle() {
    while (!hand.empty()) pass(3);
    if (control.s.active && control.s.state > EXTRACTION_RUNNING && !control.s.programmePaused) {
      control.stop();   // a flush or a warm up has a tag that blinks: the fresh drawing would not have the same half of it
    }
    control.frozen = true;
    for (int i = 0; i < 320; i++) pass(10);   // (longer than STEAM_SETPOINT_SHOW_MS, the glides and the fades)
    for (int i = 0; i < 200 && screen.animating(); i++) pass(10);   // (the time of a result can end just then, with its own fade)
    expect(!screen.animating(), "still animating");

    const std::vector<uint16_t> settled(frameBuffer, frameBuffer + 240 * 240);
    drawNewScreen(screen);
    expect(std::equal(settled.begin(), settled.end(), frameBuffer), "not the screen a fresh drawing gives");
  }

  // Where the walk ended: every kind of screen must have been compared (but the profiles: they leave by themselves meanwhile)
  const char *ending() const {
    const MachineSnapshot &s = control.s;
    return s.standby ? "standby" : screen.steaming() || screen.coolingDown() ? "steaming"
         : s.programmePaused ? "paused Clean" : s.active ? "running" : control.cleaning() && !s.pastCoffee.ready ? "rest of Clean" : settingsModeOn(screen) ? "settings" : s.pastCoffee.ready ? "past coffee" : "rest or result";
  }

  private:
    int number_;
    bool failed_ = false;
    bool ofHold_ = false;   // the arc is the one of the held encoder

    // The slices of the scale of a coffee on the ring: an arc, or the ring of the settings mode, has the first slice too
    int scaleSlices() const {
      int slices = 0;
      for (int slice = 0; slice < ARC_SEGMENTS; slice++) slices += ringLook(screen, slice) != ARC_OFF;
      return ringLook(screen, 0) == ARC_OFF ? slices : 0;
    }

    bool ringLeaving() const {
      for (int slice = 0; slice < ARC_SEGMENTS && !settingsModeOn(screen); slice++) {
        if (ringLook(screen, slice) == ARC_GOING) return true;
      }
      return false;
    }
};

int main(int argc, char **argv) {
  const int walks = argc > 1 ? atoi(argv[1]) : WALKS, first = argc > 2 ? atoi(argv[2]) : 0;
  preparePlaces();
  pixelSent() = watchPixel;

  std::map<std::string, int> endings;
  int timeSeen = 0;
  for (int number = first; number < first + walks; number++) {
    Walk walk(number);
    walk.walk();
    walk.settle();
    endings[walk.ending()]++;
    timeSeen += walk.timeSeen;
  }
  // Rare ones: the arc still has steps to draw in the very pass of a stop, which draws the graph of the result (one in 40000); "Clean" given up in
  // a pause that began just after a change of phase, its arc back at 0 (one in 10000)
  for (int number : {903841, 10311}) {
    if (argc > 1) break;
    Walk walk(number);
    walk.walk();
    walk.settle();
  }
  pixelSent() = nullptr;

  CHECK(unfinishedWindows() == 0);
  CHECK(walks < WALKS || timeSeen > 1000);
  CHECK(walks < WALKS || endings.size() == 8);   // (no kind of screen was missed)
  for (const auto &ending : endings) printf("%d %s, ", ending.second, ending.first.c_str());
  printf("\n");
  if (fails == 0) printf("test_screen_walk: ALL OK\n");
  return fails ? 1 : 0;
}
