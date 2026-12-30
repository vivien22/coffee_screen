// The control and the interface as two tasks will see each other on the ESP32: the requests of the user reach the control some passes
// later, and the interface looks at a snapshot some passes old. Nothing of the firmware changes: UserInterface is given another
// MachineRequests, a queue, and another snapshot, an older copy.
//
// First the bench itself: without a delay it draws and decides what CoffeeMachine does. Then the usual sequences: the outcome is the
// same with a delay. Last the hurried ones, a gesture made before the interface has seen what the one before did: the places where the
// outcome is NOT the same are written there as they are today, for whoever makes the port.
//
// What it does not see: two tasks that share memory (the curves of the snapshot are pointers to the buffers of the control), a snapshot
// that is skipped, and the direct calls between the two sides (animating(), settingsReplaced()).
#include <deque>
#include "MachineRig.h"

static const int PASS_MS = 10;

// ---- The machine as the sequences drive it, whoever runs its passes
struct Bench {
  virtual ~Bench() {}
  virtual void begin() = 0;
  virtual void update() = 0;
  virtual MachineControl &control() = 0;
  virtual UserInterface &ui() = 0;

  FlowSensor *flow = nullptr;
  float drips = 0;   // ml that still come after the pump stops
  std::string notes;

  // 1.5 ml/s and 8 bar while the pump runs, then the drips
  void pass() {
    t += PASS_MS;
    stubPressureCount = 1;   // (a window every pass: the past coffees are those with a curve of the pressure)
    stubPressureWindows[0].count = PRESSURE_WINDOW_SAMPLES;
    stubPressureWindows[0].sum = (uint32_t)((PRESSURE_ZERO_RATIO + (PUMPON ? 8 : 0) * PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR) * 16384.0f * PRESSURE_WINDOW_SAMPLES);
    if (PUMPON) { flow->in += 0.015f; flow->rate = 90; drips = 1.0f; }
    else { const float d = min(drips, 0.02f); flow->in += d; drips -= d; flow->rate = 0; }
    update();
  }
  void run(int ms) { for (int i = 0; i < ms / PASS_MS; i++) pass(); }
  void runToTheEnd() { for (int i = 0; i < 6000 && control().snapshot().active; i++) pass(); run(5000); }

  // The gestures, by the pins
  void hold(uint8_t pin, int ms) { pins[pin] = 0; run(ms); pins[pin] = 1; run(100); }
  void start() { hold(PIN_START_BUTTON, 100); }
  void select() { hold(PIN_SELECT_BUTTON, 100); }
  void encoderPush(int ms) { encSet(0, 1); run(ms); encSet(1, 1); run(400); }
  void encoderShort() { encoderPush(150); }
  void encoderLong() { encoderPush(LONG_PUSH_MS + 100); }
  void turn(int detents) {
    const int first = detents > 0 ? 1 : 0;
    for (int i = 0; i < abs(detents); i++) {
      encSet(first, 1 - first); run(10); encSet(0, 0); run(10); encSet(1 - first, first); run(10); encSet(1, 1); run(400);
    }
  }
  void steam(bool closed) { pins[PIN_STEAM_SWITCH] = closed ? 0 : 1; run(1000); }

  // What came of it: what runs, the settings in force, the draft, those of the data flash, the last coffee, what the screen shows. No
  // time and no measured volume: they move with the delay.
  void note(const char *where) {
    const MachineSnapshot &s = control().snapshot();
    const Settings &force = control().settings(), &draft = editorOf(ui()).settings();
    const Settings kept = SettingsStore().load();
    Journal journal; JournalEntry e; const bool coffee = journal.read(0, e);
    char text[400];
    snprintf(text, sizeof(text), "%s: state %d end %d pump %d valve %d steaming %d cooldown %d standby %d cal %d | ", where, (int)s.state,
             (int)MachineControlTestAccess::extraction(control()).endReason(), (int)PUMPON, pins[PIN_VALVE_RELAY], s.steaming, s.cooldown, s.standby, s.calOffered);
    notes += text;
    for (const Settings *set : {&force, &draft, &kept}) {
      snprintf(text, sizeof(text), "profile %d temp %d steam %d volume %d pre %d wait %d loss %.1f | ", set->profile, set->temperature,
               set->steamingTemperature, set->volume, set->preinfusion, set->preinfusionWait, set->loss);
      notes += text;
    }
    snprintf(text, sizeof(text), "coffee %d reason %d profile %d cal %d | past %d number %d | mode %d edit %d param %d profiles %d steam screen %d arc %d\n",
             coffee ? e.sequence : -1, coffee ? e.reason : 0, coffee ? e.profile : 0, coffee ? e.cal : 0, s.pastCoffee.open, s.pastCoffee.number,
             inputOf(ui()).settingsMode(), inputOf(ui()).editing(), (int)editorOf(ui()).active(), screenOf(ui()).profileScreen(),
             screenOf(ui()).steaming(), arcWanted(screenOf(ui())) > 0);
    notes += text;
  }
};

// ---- The machine as it is
struct OneLoop : Bench {
  CoffeeMachine m;
  void begin() override { m.begin(); flow = &mockFlowSensorOf(m); }
  void update() override { m.update(); }
  MachineControl &control() override { return controlOf(m); }
  UserInterface &ui() override { return uiOf(m); }
};

// ---- The requests of the interface, given to the control in their order, `late` passes after they were made (0: at once)
class Queue : public MachineRequests {
  public:
    Queue(MachineControl &control, int late) : control_(control), late_(late) {}
    void passStarts() {
      pass_++;
      while (!waiting_.empty() && pass_ >= waiting_.front().first) { waiting_.front().second(); waiting_.pop_front(); }
    }

    void activity(uint32_t at) override { send([=] { control_.activity(at); }); }
    void wake() override { send([=] { control_.wake(); }); }
    void startPushed() override { send([=] { control_.startPushed(); }); }
    void stopAsked() override { send([=] { control_.stopAsked(); }); }
    void selectPushed(bool warm) override { send([=] { control_.selectPushed(warm); }); }
    void tareAsked() override { send([=] { control_.tareAsked(); }); }
    void pastCoffeesTurned(int16_t older, bool overResult) override { send([=] { control_.pastCoffeesTurned(older, overResult); }); }
    void pastCoffeesClosed() override { send([=] { control_.pastCoffeesClosed(); }); }
    void pressureTurned(int16_t steps) override { send([=] { control_.pressureTurned(steps); }); }
    void steamSwitched(bool closed) override { send([=] { control_.steamSwitched(closed); }); }
    void settingsValidated(const Settings &settings) override { const Settings copy = settings; send([=] { control_.settingsValidated(copy); }); }
    void lossReset() override { send([=] { control_.lossReset(); }); }
    void cupWeightEntered(uint8_t grams, bool changed) override { send([=] { control_.cupWeightEntered(grams, changed); }); }

  private:
    void send(const std::function<void()> &request) {
      if (late_ == 0) request(); else waiting_.push_back({pass_ + late_, request});
    }
    MachineControl &control_;
    const int late_;
    long pass_ = 0;
    std::deque<std::pair<long, std::function<void()>>> waiting_;
};

// ---- The two sides apart: the steps of CoffeeMachine::update() in their order, without the console, the interface behind by `late` passes
struct TwoSides : Bench {
  explicit TwoSides(int late) : late_(late), queue_(control_, late), ui_(queue_, seen_) {}

  void begin() override {
    control_.beginOutputs(); control_.loadSettings(); ui_.begin(control_.settings()); control_.beginSensors();
    seen_ = control_.snapshot(); taken_.push_back(seen_);
    ui_.showFirstScreen(); control_.activity(millis());
    flow = &mockFlowSensorOf(control_);
  }
  void update() override {
    queue_.passStarts();
    ui_.pollInputs();
    const uint32_t now = millis();
    ui_.checkSettingsTimeout(now); ui_.checkPastCoffeeTimeout(now);

    control_.updatePressure(now); control_.updateWater(now, true);
    control_.updateDimmer(now); control_.checkDimmerFault(); control_.checkSteamTimeout(now);
    const bool hasRead = control_.readPastCoffee(now);
    control_.updateStorage(now, !hasRead && !ui_.animating() && !control_.snapshotStale());
    control_.updateProbe(now); control_.updateStandby(now); control_.updateHeater(now, true);
    control_.takeSnapshot(now); publish();

    ui_.showMachine();
    if (control_.enterSteamingWhenFree(now)) { control_.takeSnapshot(now); taken_.pop_back(); publish(); ui_.followMachine(); }
    ui_.showStatus(); ui_.draw(now);
  }
  MachineControl &control() override { return control_; }
  UserInterface &ui() override { return ui_; }

  private:
    void publish() {
      taken_.push_back(control_.snapshot());
      while ((int)taken_.size() > late_ + 1) taken_.pop_front();
      seen_ = taken_.front();
    }
    const int late_;
    ConsoleEvents events_;
    MachineControl control_{events_};
    MachineSnapshot seen_;
    std::deque<MachineSnapshot> taken_;
    Queue queue_;
    UserInterface ui_;
};

typedef void (*Sequence)(Bench &);

// The same machine at the start of every run: blank but no pre-infusion, 20 ml
static std::string outcome(Bench &b, Sequence sequence) {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  SettingsStore store; store.load(); SAVE(store, preinfusion, 0); SAVE(store, preinfusionWait, 0); SAVE(store, volume, 20);
  memset(pins, 0, sizeof(int) * 32);
  for (uint8_t pin : {PIN_START_BUTTON, PIN_SELECT_BUTTON, PIN_STEAM_SWITCH}) pins[pin] = 1;
  encSet(1, 1);
  Serial.in.clear(); Serial.out.clear(); stubPressureCount = 0; calls.clear(); probeAt(93); t = 1000;
  b.begin();
  bootLogWrite();   // (the cause of the start, that only CoffeeMachine keeps)
  b.run(500);
  sequence(b);
  return b.notes;
}

// ---- The usual sequences
static void coffee(Bench &b) { b.start(); b.note("started"); b.runToTheEnd(); b.note("target"); }
static void stoppedByHand(Bench &b) { b.start(); b.run(10000); b.start(); b.note("stopped"); b.run(6000); b.note("counted"); }
static void settingEdited(Bench &b) {
  b.encoderLong(); b.note("mode"); b.turn(1); b.note("next"); b.select(); b.turn(3); b.note("turned"); b.select(); b.note("validated");
  b.encoderLong(); b.note("left"); b.run(5000); b.note("written");
}
static void startWhileEditing(Bench &b) { b.encoderLong(); b.select(); b.turn(5); b.start(); b.note("started"); b.runToTheEnd(); b.note("target"); }
static void profileChosen(Bench &b) { b.turn(2); b.note("turned"); b.encoderShort(); b.note("chosen"); b.start(); b.note("started"); b.run(5000); b.start(); b.run(5000); b.note("stopped"); }
static void pastRecalled(Bench &b) {
  for (int i = 0; i < 2; i++) { b.start(); b.runToTheEnd(); }
  b.run(EXTRACTION_RESULT_DISPLAY_MS); b.note("rest");
  b.turn(-1); b.note("last"); b.turn(-1); b.note("before"); b.turn(1); b.note("last again"); b.encoderShort(); b.note("closed");
  b.turn(-1); b.start(); b.note("started over it"); b.runToTheEnd(); b.note("target");
}
static void steamed(Bench &b) {
  b.steam(true); b.note("steaming"); b.turn(2); b.note("hotter"); b.run(5000); b.steam(false); b.note("cooldown"); b.start(); b.run(500); b.note("stopped");
}
static void steamWhileEditing(Bench &b) { b.encoderLong(); b.select(); b.turn(4); b.steam(true); b.run(5000); b.note("steaming"); b.steam(false); b.start(); b.run(5000); b.note("back"); }
static void steamDuringCoffee(Bench &b) { b.start(); b.run(3000); b.steam(true); b.note("asked"); b.runToTheEnd(); b.note("steaming"); }
static void flushThenWarm(Bench &b) {
  b.select(); b.note("flush"); b.select(); b.note("warm"); b.run(2000); b.select(); b.note("stopped"); b.run(3000); b.select(); b.runToTheEnd(); b.note("flushed");
}
static void weightEntered(Bench &b) {
  b.start(); b.runToTheEnd(); b.note("offered"); b.encoderLong(); b.turn(1); b.note("cal"); b.select(); b.turn(5); b.note("turned"); b.start(); b.note("started"); b.runToTheEnd(); b.note("target");
}
static void wokenUp(Bench &b) {
  MachineModesTestAccess::setStandby(MachineControlTestAccess::modes(b.control())); b.run(500); b.note("standby"); b.start(); b.note("awake"); b.start(); b.note("started");
}

// ---- The hurried ones: the second gesture comes in the pass after the first (called directly: the pins need several passes)
static void startTwice(Bench &b) { pressStart(b.ui()); b.pass(); pressStart(b.ui()); b.run(3000); b.note("twice"); }
static void startAfterProfile(Bench &b) { turnActive(b.ui(), 1); turnActive(b.ui(), 1); b.pass(); pressStart(b.ui()); b.run(1000); b.note("started"); }
static void turnAfterStart(Bench &b) { pressStart(b.ui()); b.pass(); turnActive(b.ui(), 1); b.run(1000); b.note("turned"); }
static void turnsAfterStart(Bench &b) {
  pressStart(b.ui()); b.pass(); turnActive(b.ui(), 1); b.pass(); turnActive(b.ui(), 1); b.run(1000); b.note("turned");
  b.runToTheEnd();
  Journal journal; JournalEntry e;
  b.notes += journal.read(0, e) && e.cupTenths > 300 ? "a cup of 40" : "a cup of 20";
}
static void modeAfterStart(Bench &b) { pressStart(b.ui()); b.pass(); toggleSettings(b.ui()); b.run(8000); b.note("mode"); }
static void backAfterRecall(Bench &b) {
  b.start(); b.runToTheEnd(); b.run(EXTRACTION_RESULT_DISPLAY_MS);
  turnActive(b.ui(), -1); b.pass(); turnActive(b.ui(), 1); b.run(1000); b.note("back");
}
static void turnAfterSteam(Bench &b) {
  pins[PIN_STEAM_SWITCH] = 0; while (!b.control().snapshot().steaming) b.pass();
  turnActive(b.ui(), 1); b.run(5000); b.note("turned");
}

struct Usual { const char *name; Sequence run; };
static const Usual USUAL[] = {
  {"a coffee to its target", coffee}, {"a coffee stopped by hand", stoppedByHand}, {"a setting edited", settingEdited},
  {"a start while editing", startWhileEditing}, {"a profile chosen, then a start", profileChosen}, {"past coffees", pastRecalled},
  {"the steaming mode and its cooldown", steamed}, {"the steam switch while editing", steamWhileEditing},
  {"the steam switch during a coffee", steamDuringCoffee}, {"a flush, a warm up", flushThenWarm}, {"the weight of CAL, then a start", weightEntered},
  {"the end of the standby", wokenUp},
};

// from: the first delay (passes) that changes the outcome, 0 = none does. now, then: what tells the two outcomes apart
struct Hurried { const char *name; Sequence run; int from; const char *now, *then; };
static const Hurried HURRIED[] = {
  {"start, start", startTwice, 0, "end 2 pump 0", ""},
  {"a profile, start", startAfterProfile, 0, "pump 1", ""},
  {"start, one turn", turnAfterStart, 0, "profile 1", ""},
  // The interface still believes the machine at rest: the first turn opens the profile screen, the second one chooses. The settings of the
  // other profile come into force UNDER the coffee that runs, its target too: 40 ml in a cup of 20
  {"start, two turns", turnsAfterStart, 2, "a cup of 20", "a cup of 40"},
  // The settings mode opens during the coffee, and stays: its timeout counts from the last activity, which an extraction renews
  {"start, long push of the encoder", modeAfterStart, 1, "mode 0", "mode 1"},
  // The past coffees are not seen open yet: the turn back opens the profile screen in place of the rest screen
  {"a past coffee, back", backAfterRecall, 1, "profiles 0", "profiles 1"},
  // The steaming mode is not seen yet: the turn is not the one of its setpoint, it is lost
  {"the steaming mode, a turn", turnAfterSteam, 1, "steam 136", "steam 135"},
};

static bool contains(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

// The pump starts in the pass of the push today (asked by the user: it must be felt); with two tasks, when the request is handled
static int passesToThePump(int late) {
  TwoSides b(late); outcome(b, [](Bench &) {});
  int passes = 0; pressStart(b.ui()); while (!PUMPON) { b.pass(); passes++; }
  return passes;
}

int main() {
  SPI.hook = answer;
  const int delays[] = {1, 2, 5};

  for (const Usual &s : USUAL) {
    OneLoop one; const std::string wanted = outcome(one, s.run); const std::vector<std::string> drawn = calls;
    { TwoSides none(0); CHECK(outcome(none, s.run) == wanted && calls == drawn); }   // the bench is the machine, drawing for drawing
    for (int late : delays) {
      TwoSides two(late); const std::string got = outcome(two, s.run);
      CHECK(got == wanted);
      if (got != wanted) printf("%s, %d passes late:\n%sin place of\n%s", s.name, late, got.c_str(), wanted.c_str());
    }
    printf("%s: the same\n", s.name);
  }

  for (const Hurried &s : HURRIED) {
    TwoSides none(0); const std::string wanted = outcome(none, s.run);
    CHECK(contains(wanted, s.now));
    for (int late : delays) {
      TwoSides two(late); const std::string got = outcome(two, s.run);
      if (s.from == 0 || late < s.from) CHECK(got == wanted); else CHECK(contains(got, s.then) && !contains(wanted, s.then));
    }
    if (s.from == 0) printf("%s: the same\n", s.name); else printf("%s: from %d passes late \"%s\", not \"%s\"\n", s.name, s.from, s.then, s.now);
  }

  CHECK(passesToThePump(0) == 0); for (int late : delays) CHECK(passesToThePump(late) == late);
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
