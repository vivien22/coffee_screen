// The gestures made from the console (the line g: ConsoleCommands::handleGestureLine(), UserInput::pollRemote()): what each does in each
// state of the whole machine, its answer, and that nothing but an exact line acts.
#include "MachineRig.h"
#include "src/hw/platform/Contacts.h"

static const float SHOT_ML_PER_PASS = 0.05f;   // 5 ml/s, in passes of 10 ms

// A machine at rest, that has been started a moment ago
struct Remote {
  CoffeeMachine m;
  bool flowing = true;   // the pump finds water
  float bar = -1.0f;     // what the transducer reads while the pump runs (negative: nothing comes from it)

  explicit Remote(int slot = 0) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    SAVE(store, preinfusion, 0);
    SAVE(store, preinfusionWait, 0);
    SAVE(store, volume, 20);
    SAVE(store, profile, profileIndexOfSlot(slot));
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    stubWaterSensor = StubWaterSensor();
    Serial.in.clear();
    Serial.room = 1 << 20;
    t = 1000;
    m.begin();
    wait(500);
    Serial.out.clear();
  }

  void pass() {
    const bool runs = flowing && PUMPON;
    if (runs) flowOf(m).in += SHOT_ML_PER_PASS;
    flowOf(m).rate = runs ? 300 : 0;
    if (bar < 0.0f) {
      step(m, 10);
    } else {
      pressureWindows(m, runs ? bar : 0.0f, 1);   // (a pass of 20 ms)
    }
  }
  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 10; i++) pass(); }

  std::string taken() {
    const std::string text = said();
    Serial.out.clear();
    return text;
  }
  // A line sent, and the whole answer of the very pass that reads it, without its last newline
  std::string now(const std::string &line) {
    Serial.out.clear();
    Serial.in = line + "\n";
    pass();
    std::string text = taken();
    if (!text.empty()) text.erase(text.size() - 1);
    return text;
  }
  // The same, once a turn is made and a past coffee read
  std::string after(const std::string &line) {
    std::string text = now(line);
    for (int i = 0; i < 50 && text.empty(); i++) {
      pass();
      text = taken();
      if (!text.empty()) text.erase(text.size() - 1);
    }
    return text;
  }
  void emptyTank() { stubWaterSensor.present = true; stubWaterSensor.micrometres = 250000; wait(20000); }
  void toStandby() { mutableInForce(m).standbyMinutes = 1; wait(61000); CHECK(m.snapshot().standby); Serial.out.clear(); }
  void coffee() { now("g start"); for (int i = 0; i < 6000 && m.snapshot().active; i++) pass(); wait(12000); Serial.out.clear(); }
};

static std::string rest(CoffeeMachine &m) { return std::string("rest, profile ") + profileAt((uint8_t)inForce(m).profile).shortName; }
#define SAYS(answer, expected) do { const std::string got = answer, want = expected; \
  if (got != want) { printf("FAIL line %d: \"%s\" and not \"%s\"\n", __LINE__, got.c_str(), want.c_str()); fails++; } } while (0)

static void startAndStop() {
  Remote r;
  // the pump runs in the very pass that reads the line
  SAYS(r.now("g start"), "OK extraction");
  CHECK(PUMPON && r.m.snapshot().active);

  // a start sent twice does not stop it
  SAYS(r.now("g start"), "ERR busy: extraction");
  r.wait(2000);
  SAYS(r.now("g start"), "ERR busy: extraction");
  CHECK(PUMPON);

  SAYS(r.now("g stop"), "OK stopped: last drops counted");
  CHECK(!PUMPON && !r.m.snapshot().active);
  // a stop sent twice, a start too early
  SAYS(r.now("g stop"), "OK nothing to stop: last drops counted");
  SAYS(r.now("g start"), "ERR last drops counted");
  CHECK(!PUMPON);
  r.wait(8000);
  SAYS(r.now("g stop"), "OK nothing to stop: " + rest(r.m));
  r.wait(3000);
  CHECK(!PUMPON && !r.m.snapshot().active);
  Journal journal; JournalEntry e;
  CHECK(journal.read(0, e) && e.reason == END_USER);
  printf("start and stop: ok\n");
}

// The coffee ends by itself, on its target: a stop sent then starts nothing, whatever the pass it comes in
static void stopJustAfterTheEnd() {
  for (int late = 0; late < 4; late++) {
    Remote r;
    r.now("g start");
    for (int i = 0; i < 6000 && extractionOf(r.m).isActive(); i++) r.pass();
    CHECK(!extractionOf(r.m).isActive());
    for (int i = 0; i < late; i++) r.pass();
    SAYS(r.now("g stop"), "OK nothing to stop: last drops counted");
    r.wait(500);
    CHECK(!PUMPON && !r.m.snapshot().active);
  }
  printf("stop just after the end: ok\n");
}

static void linesInARow() {
  Remote r;
  Serial.in = "g start\ng stop\ng start\n";
  for (int i = 0; i < 6; i++) r.pass();
  SAYS(r.taken(), "OK extraction\nOK stopped: last drops counted\nERR last drops counted\n");
  CHECK(!PUMPON);
  printf("lines in a row: ok\n");
}

static void flushAndWarm() {
  Remote r;
  SAYS(r.now("g flush"), "OK flush");
  CHECK(PUMPON);
  SAYS(r.now("g flush"), "ERR busy: flush");
  SAYS(r.now("g start"), "ERR busy: flush");
  CHECK(PUMPON && r.m.snapshot().state == EXTRACTION_FLUSHING);
  SAYS(r.now("g warm"), "OK warm up");   // as under a long push
  CHECK(PUMPON);
  SAYS(r.now("g warm"), "ERR busy: warm up");
  SAYS(r.now("g flush"), "ERR busy: warm up");
  SAYS(r.now("g stop"), "OK stopped: " + rest(r.m));
  CHECK(!PUMPON);
  SAYS(r.now("g warm"), "OK warm up");
  SAYS(r.now("g stop"), "OK stopped: " + rest(r.m));
  SAYS(r.now("g flush"), "OK flush");
  SAYS(r.now("g stop"), "OK stopped: " + rest(r.m));

  // a coffee, then its last drops: a flush may start, not a warm up
  r.now("g start");
  r.wait(1000);
  SAYS(r.now("g flush"), "ERR busy: extraction");
  SAYS(r.now("g warm"), "ERR busy: extraction");
  r.now("g stop");
  SAYS(r.now("g warm"), "ERR last drops counted");
  SAYS(r.now("g flush"), "OK flush");
  r.now("g stop");

  // a warm up asked by the console leaves nothing for the button: its next push stops it, no more
  r.wait(8000);
  r.now("g flush");
  pins[PIN_SELECT_BUTTON] = 0; r.wait(LONG_PUSH_MS + 200); pins[PIN_SELECT_BUTTON] = 1; r.wait(1000);
  CHECK(!PUMPON && !r.m.snapshot().active);
  printf("flush and warm up: ok\n");
}

static void pausedCoffee() {
  for (bool resume : {true, false}) {
    Remote r;
    r.now("g start");
    r.wait(2000);
    r.flowing = false;
    r.wait(6000);
    CHECK(extractionOf(r.m).paused() && !PUMPON);
    SAYS(r.now("g flush"), "ERR busy: paused, no water");
    SAYS(r.now("g warm"), "ERR busy: paused, no water");
    if (resume) {
      r.flowing = true;
      SAYS(r.now("g start"), "OK extraction");
      CHECK(PUMPON && !extractionOf(r.m).paused());
      r.now("g stop");
      continue;
    }
    // the button would resume it: this stop ends it, as one stopped by hand
    SAYS(r.now("g stop"), "OK stopped: last drops counted");
    CHECK(!PUMPON && pins[PIN_VALVE_RELAY] == 0);
    r.flowing = true;
    r.wait(12000);
    CHECK(!PUMPON && !calOffered(r.m) && !r.m.snapshot().noWaterError);
    Journal journal; JournalEntry e;
    CHECK(journal.read(0, e) && e.reason == END_USER);
    SAYS(r.now("g start"), "OK extraction");
    r.now("g stop");
  }
  printf("paused coffee: ok\n");
}

// "Manual" without water ends in error: the first start clears it, as the button
static void noWaterError() {
  int manual = 0;
  while (profileStyle(manual) != PROFILE_STYLE_MANUAL) manual++;
  Remote r(profileAt(manual).slot);
  r.flowing = false;
  SAYS(r.now("g start"), "OK extraction");
  r.wait(6000);
  CHECK(r.m.snapshot().noWaterError && !r.m.snapshot().active);
  CHECK(r.now("g stop").find("OK nothing to stop: no water error, ") == 0 && r.m.snapshot().noWaterError);
  SAYS(r.now("g flush"), "ERR no water error: g start clears it");
  SAYS(r.now("g warm"), "ERR no water error: g start clears it");
  CHECK(!PUMPON);
  SAYS(r.now("g start"), "ERR no water error cleared, nothing started");
  CHECK(!PUMPON && !r.m.snapshot().noWaterError);
  SAYS(r.now("g start"), "OK extraction");
  r.now("g stop");
  printf("no water error: ok\n");
}

static void pressureLock() {
  Remote r;
  extractionOf(r.m).pressureFault();
  r.pass();
  for (const char *line : {"g start", "g flush", "g warm"}) {
    SAYS(r.now(line), "ERR pressure lock: restart the machine");
    CHECK(!PUMPON);
  }
  CHECK(r.now("g stop").find("OK nothing to stop: pressure lock, ") == 0);
  printf("pressure lock: ok\n");
}

// The transducer is unplugged in the middle of a coffee (a ratio of 0): the coffee goes on to its end, no other starts, a flush does. It comes
// back: they start again.
static void windows(Remote &r, float ratio, int passes) {
  for (int i = 0; i < passes; i++) {
    stubPressureCount = 1;
    stubPressureWindows[0].count = PRESSURE_WINDOW_SAMPLES;
    stubPressureWindows[0].sum = (uint32_t)(ratio * 16384.0f * PRESSURE_WINDOW_SAMPLES);
    flowOf(r.m).in += PUMPON ? 0.06f : 0.0f;
    step(r.m, 20);
  }
}

static void pressureLost() {
  const float AT_REST = PRESSURE_ZERO_RATIO;
  Remote r;
  windows(r, AT_REST, 20);
  SAYS(r.now("g start"), "OK extraction");
  windows(r, AT_REST, 50);
  windows(r, 0.0f, 100);
  CHECK(r.m.snapshot().pressureLost && r.m.snapshot().active && PUMPON);   // it goes on
  r.now("g stop");
  CHECK(!PUMPON);
  windows(r, 0.0f, (int)(STOP_SETTLE_MS / 20) + 50);
  SAYS(r.now("g start"), "ERR pressure lost: check the transducer");
  CHECK(!PUMPON && !r.m.snapshot().active);
  SAYS(r.now("g flush"), "OK flush");
  r.now("g stop");
  windows(r, AT_REST, 20);
  CHECK(!r.m.snapshot().pressureLost);
  SAYS(r.now("g start"), "OK extraction");
  r.now("g stop");
  stubPressureCount = 0;
  printf("pressure lost in a coffee: ok\n");
}

// A transducer that is fitted and never gave one good window since the start refuses a coffee as a lost one does (the owner, 2027-01-02): the
// overpressure safety would see nothing. A flush and a warm up start. Good at last: the refusal is over.
extern bool stubPressureBegins;
static void neverGood() {
  const float AT_REST = PRESSURE_ZERO_RATIO;
  const char *const LOST = "ERR pressure lost: check the transducer";
  for (const int slot : {0, 2}) {   // (2: "Manual")
    for (const float ratio : {0.0f, 0.99f}) {   // unplugged, or a short to the 5 V
      Remote r(slot);
      windows(r, ratio, 20);
      CHECK(r.m.snapshot().pressureLost && !r.m.snapshot().pressureValid);
      SAYS(r.now("g start"), LOST);
      CHECK(!PUMPON && !r.m.snapshot().active);
      pins[PIN_START_BUTTON] = 0;   // the button of the hand
      r.wait(200);
      pins[PIN_START_BUTTON] = 1;
      r.wait(200);
      CHECK(!PUMPON && !r.m.snapshot().active);
      for (const char *line : {"g flush", "g warm"}) {
        if (ratio > 0.9f) continue;   // (over the range with the pump on: the overpressure, as before)
        SAYS(r.now(line), std::string("OK ") + (line + 2 == std::string("flush") ? "flush" : "warm up"));
        windows(r, ratio, 20);
        CHECK(PUMPON);   // nothing stops them either
        r.now("g stop");
        windows(r, ratio, 20);
      }
      windows(r, AT_REST, 1);
      CHECK(!r.m.snapshot().pressureLost);
      SAYS(r.now("g start"), "OK extraction");
      windows(r, AT_REST, 20);
      windows(r, ratio == 0.0f ? ratio : AT_REST, 20);   // lost from now on, and no longer "never good": this coffee goes on
      CHECK(PUMPON && r.m.snapshot().active);
      r.now("g stop");
    }
  }

  // Before the verdict (fewer than PRESSURE_FAULT_WINDOWS windows): the button acts at once. Then the transducer turns out to give nothing: the pump
  // stops in the pass of the verdict, no line in the journal, nothing starts any more.
  for (const int slot : {0, 2}) for (int before = 0; before < PRESSURE_FAULT_WINDOWS; before++) {
    Remote r(slot);
    windows(r, 0.0f, before);
    CHECK(!r.m.snapshot().pressureLost);
    SAYS(r.now("g start"), "OK extraction");
    CHECK(PUMPON);
    windows(r, 0.0f, PRESSURE_FAULT_WINDOWS - before - 1);
    CHECK(PUMPON);
    windows(r, 0.0f, 1);
    CHECK(!PUMPON && !r.m.snapshot().active && pins[PIN_VALVE_RELAY] == 0 && r.m.snapshot().pressureLost);
    windows(r, 0.0f, 400);
    SAYS(r.now("g start"), LOST);
    Journal journal; JournalEntry e;
    CHECK(!journal.read(0, e));

    // it was only late: the coffee goes on
    Remote late(slot);
    windows(late, 0.0f, before);
    SAYS(late.now("g start"), "OK extraction");
    windows(late, 0.0f, PRESSURE_FAULT_WINDOWS - before - 1);
    windows(late, AT_REST, 50);
    CHECK(PUMPON && late.m.snapshot().active);
    late.now("g stop");
  }

  // Nothing to read it with (no timer, no task): no window will come to say it
  {
    stubPressureBegins = false;
    Remote r;
    SAYS(r.now("g start"), LOST);
    CHECK(!PUMPON && r.m.snapshot().pressureLost);
    stubPressureBegins = true;
  }
  stubPressureCount = 0;
  printf("transducer never good: ok\n");
}

// The buttons are not read any more (the expander of the XIAO): what pumps stops at once, nothing starts until they are back
static void contactsLost() {
  for (const char *line : {"g start", "g flush", "g warm"}) {
    Remote r;
    r.now(line);
    CHECK(PUMPON);
    stubContactsLost = true;
    r.pass();
    CHECK(!PUMPON && !r.m.snapshot().active && extractionOf(r.m).endReason() == END_BUTTONS);
    r.wait(STOP_SETTLE_MS + 1000);
    for (const char *again : {"g start", "g flush", "g warm", "g steam 1"}) {
      SAYS(r.now(again), "ERR the buttons do not answer");
      r.wait(100);
      CHECK(!PUMPON && !r.m.snapshot().steaming);
    }
    stubContactsLost = false;
    r.pass();
    CHECK(!PUMPON);   // nothing starts by itself
    SAYS(r.now("g start"), "OK extraction");
    r.now("g stop");
  }

  // a coffee that waits for water stays paused, the pump does not start even for a moment; a calibration is refused
  Remote r;
  stubContactsLost = false;
  r.now("g start");
  r.wait(2000);
  r.flowing = false;
  r.wait(6000);
  CHECK(extractionOf(r.m).paused());
  stubContactsLost = true;
  SAYS(r.now("g start"), "ERR the buttons do not answer");
  CHECK(!PUMPON && extractionOf(r.m).paused());
  stubContactsLost = false;
  r.flowing = true;
  SAYS(r.now("g start"), "OK extraction");
  CHECK(PUMPON);
  r.now("g stop");

  Remote c;
  windows(c, PRESSURE_ZERO_RATIO, 20);
  stubContactsLost = true;
  windows(c, PRESSURE_ZERO_RATIO, 1);
  SAYS(c.now("c opv"), "ERR the buttons do not answer");
  CHECK(!PUMPON && !calibrationOf(c.m).active());
  stubContactsLost = false;
  stubPressureCount = 0;

  // the heater is off while they are lost, at rest too, and comes back with them
  Remote h;
  probeAt(40.0);
  const auto heats = [&] { bool on = false; for (int i = 0; i < 100; i++) { step(h.m, 100); on = on || HEATERON; } return on; };
  CHECK(heats());
  stubContactsLost = true;
  step(h.m, 100);
  CHECK(!HEATERON && !heats());
  stubContactsLost = false;
  CHECK(heats());
  printf("buttons lost: ok\n");
}

static void emptyTank() {
  Remote r;
  r.emptyTank();
  CHECK(r.m.snapshot().tankEmpty);
  for (const char *line : {"g start", "g flush", "g warm", "g steam 1"}) {
    SAYS(r.now(line), "ERR tank empty");
    r.wait(100);
    CHECK(!PUMPON && !r.m.snapshot().active && !r.m.snapshot().steaming);
  }
  stubWaterSensor = StubWaterSensor();
  printf("tank empty: ok\n");
}

// The first gesture only wakes, all the detents of a turn being one; a stop does not even wake
static void standby() {
  Remote r;
  r.toStandby();
  SAYS(r.now("g stop"), "OK nothing to stop: standby");
  CHECK(r.m.snapshot().standby);
  for (const char *line : {"g start", "g flush", "g warm", "g push", "g long", "g turn 3", "g turn -2"}) {
    SAYS(r.now(line), "ERR standby: woken, nothing else done");
    r.wait(200);
    CHECK(!r.m.snapshot().standby && !PUMPON && !inSettingsMode(r.m) && !screenOf(r.m).profileScreen() && !r.m.snapshot().pastCoffee.open);
    SAYS(r.taken(), "");
    r.toStandby();
  }
  SAYS(r.now("g steam 0"), "OK steam off: " + rest(r.m));   // a move of the switch wakes too
  r.toStandby();
  SAYS(r.now("g steam 1"), "OK steaming, steamtemp " + std::to_string(inForce(r.m).steamingTemperature));   // and closing it is handled at once
  printf("standby: ok\n");
}

static void settingsMode() {
  Remote r;
  const int volume = settings(r.m).volume;
  const auto says = [](const char *mode, const char *name, int value) { return std::string("OK ") + mode + " " + name + " " + std::to_string(value); };
  SAYS(r.now("g long"), says("settings", "volume", volume));
  CHECK(inSettingsMode(r.m));

  SAYS(r.now("g warm"), "ERR settings mode");
  SAYS(r.now("g flush"), says("edit", "volume", volume));   // the select button: the edit starts
  CHECK(editingParameter(r.m) && !PUMPON);
  SAYS(r.after("g turn 5"), says("edit", "volume", volume + 5));
  SAYS(r.after("g turn -2"), says("edit", "volume", volume + 3));
  CHECK(inForce(r.m).volume == volume);
  SAYS(r.now("g flush"), says("settings", "volume", volume + 3));   // validated
  CHECK(inForce(r.m).volume == volume + 3 && !PUMPON);

  SAYS(r.after("g turn -1"), says("settings", "temp", settings(r.m).temperature));
  SAYS(r.now("g push"), "OK " + rest(r.m));
  CHECK(!inSettingsMode(r.m));

  // every name it says is one of the line s, with the value of that line
  r.now("g long");
  for (int i = 0; i < 12; i++) {
    std::string text = r.after("g turn 1");
    CHECK(text.find("OK settings ") == 0);
    text = text.substr(12);
    const std::string name = text.substr(0, text.find(' '));
    CHECK(r.now("s").find("SET " + text + " ") != std::string::npos);
    CHECK(!name.empty());
  }
  // the limit of a value: the turn did nothing, and says so
  r.now("g push"); r.now("g long"); r.now("g flush");
  for (int i = 0; i < 5; i++) r.after("g turn 20");
  SAYS(r.after("g turn 1"), std::string("ERR nothing changed: edit volume ") + std::to_string(VOLUME_MAX));

  // the mode left by itself, then by the start, which starts too
  r.wait(SETTINGS_MODE_TIMEOUT_MS + 100);
  CHECK(!inSettingsMode(r.m));
  r.now("g long");
  SAYS(r.now("g start"), "OK extraction");
  CHECK(PUMPON && !inSettingsMode(r.m));
  SAYS(r.now("g long"), "ERR nothing changed: extraction");
  r.now("g stop");
  printf("settings mode: ok\n");
}

static void profiles() {
  Remote r;
  const int first = inForce(r.m).profile, count = profileCount();
  const auto name = [&](int more) { return std::string(profileAt((first + more) % count).shortName); };
  // the first detent opens the screen, the next ones choose, one per pass: as by hand
  SAYS(r.after("g turn 1"), "OK choosing profile " + name(0));
  SAYS(r.after("g turn 2"), "OK choosing profile " + name(2));
  SAYS(r.after("g turn -1"), "OK choosing profile " + name(1));
  SAYS(r.now("g long"), "ERR nothing changed: choosing profile " + name(1));
  CHECK(screenOf(r.m).profileScreen() && !inSettingsMode(r.m));
  SAYS(r.now("g push"), "OK rest, profile " + name(1));
  CHECK(!screenOf(r.m).profileScreen() && inForce(r.m).profile == (first + 1) % count);

  SAYS(r.after("g turn 4"), "OK choosing profile " + name(1 + 3));
  SAYS(r.now("g start"), "OK extraction" + std::string(r.m.snapshot().pressureAdjustable ? ", pressure 6.0 bar" : ""));
  CHECK(inForce(r.m).profile == (first + 4) % count);
  r.now("g stop");
  printf("profiles: ok\n");
}

// The lines that follow a turn wait for its end
static void linesAfterATurn() {
  Remote r;
  const std::string name = profileAt((inForce(r.m).profile + 2) % profileCount()).shortName;
  Serial.in = "g turn 3\ng push\ns volume 33\n";
  r.pass();
  SAYS(r.taken(), "");
  for (int i = 0; i < 6; i++) r.pass();
  SAYS(r.taken(), "OK choosing profile " + name + "\nOK rest, profile " + name + "\nOK volume 33\n");

  // twenty detents, then a stop: it waits for the turn, no more
  Serial.in = "g turn 20\ng stop\n";
  for (int i = 0; i < GESTURE_TURN_MAX + 2; i++) r.pass();
  CHECK(r.taken().find("OK nothing to stop") != std::string::npos);
  printf("lines after a turn: ok\n");
}

static void pastCoffees() {
  Remote r;
  SAYS(r.after("g turn -1"), "ERR nothing changed: " + rest(r.m));   // none in the journal
  mutableInForce(r.m).volume = 60;
  setDraft(r.m, &Settings::volume, 60);
  r.bar = 6.0f;   // the past coffees are those with a curve of their pressure
  for (int i = 0; i < 3; i++) r.coffee();
  r.wait(RESULT_MS);
  SAYS(r.after("g turn -1"), "OK past coffee #2");
  SAYS(r.after("g turn -1"), "OK past coffee #1");
  SAYS(r.after("g turn -5"), "OK past coffee #0");
  SAYS(r.after("g turn -1"), "ERR nothing changed: past coffee #0");
  SAYS(r.after("g turn 1"), "OK past coffee #1");
  SAYS(r.now("g push"), "OK " + rest(r.m));
  // the detents past the most recent one are the end of the same gesture: not the profiles
  r.after("g turn -1");
  SAYS(r.after("g turn 4"), "OK " + rest(r.m));
  CHECK(!screenOf(r.m).profileScreen());

  // a line that comes before the coffee is read: the turn is answered first, the start does not wait
  SAYS(r.now("g turn -1"), "");
  const std::string both = r.now("g start");
  CHECK(both.find("OK past coffee\nOK extraction") == 0 && PUMPON);
  r.now("g stop");
  printf("past coffees: ok\n");
}

static void tare() {
  Remote r;
  SAYS(r.now("g push"), "ERR nothing changed: " + rest(r.m));   // no scale
  for (int i = 0; i < 5; i++) { Serial.in = "w 12.0\n"; r.pass(); }
  Serial.out.clear();
  Serial.in = "w 12.0\ng push\n";
  r.pass();
  SAYS(r.taken(), "TARE\nOK tare asked\n");
  Serial.in = "w 12.0\ng start\n";
  r.pass();
  SAYS(r.taken(), "TARE\nOK extraction\n");
  SAYS(r.now("g push"), "ERR nothing changed: extraction");
  r.now("g stop");
  printf("tare: ok\n");
}

// "Flat" lets the pressure be turned while it runs
static void pressureTurned() {
  Remote r(6);
  for (int i = 0; i < 300; i++) pressureWindows(r.m, 0.0f, 1);
  r.now("g start");
  for (int i = 0; i < 1000 && !r.m.snapshot().pressureAdjustable; i++) { flowOf(r.m).in += 0.05f; pressureWindows(r.m, 6.0f, 1); }
  CHECK(r.m.snapshot().pressureAdjustable);
  SAYS(r.after("g turn 2"), "OK extraction, pressure 7.0 bar");
  SAYS(r.after("g turn -1"), "OK extraction, pressure 6.5 bar");
  r.now("g stop");
  printf("pressure turned: ok\n");
}

static void steam() {
  Remote r;
  const auto hand = [&](bool closed) { pins[PIN_STEAM_SWITCH] = closed ? 0 : 1; r.wait(200); Serial.out.clear(); };
  const std::string steaming = "steaming, steamtemp " + std::to_string(inForce(r.m).steamingTemperature);
  SAYS(r.now("g steam 0"), "OK steam off: " + rest(r.m));

  // on from afar, the switch being open: it stays, whatever the position of the switch
  SAYS(r.now("g steam 1"), "OK " + steaming);
  SAYS(r.now("g steam 1"), "OK " + steaming);
  r.wait(1000);
  CHECK(r.m.snapshot().steaming);
  SAYS(r.now("g start"), "ERR steaming");
  SAYS(r.now("g flush"), "ERR steaming");
  SAYS(r.now("g warm"), "ERR steaming");
  SAYS(r.now("g stop"), "OK nothing to stop: " + steaming);
  CHECK(!PUMPON);
  const int before = inForce(r.m).steamingTemperature;
  SAYS(r.after("g turn 2"), "OK steaming, steamtemp " + std::to_string(before + 2));
  // by hand: closed (nothing more), then open, which leaves it
  hand(true);
  CHECK(r.m.snapshot().steaming);
  probeAt(130.0); r.wait(500);
  hand(false);
  CHECK(!r.m.snapshot().steaming && r.m.snapshot().cooldown);
  SAYS(r.now("g start"), "ERR busy: cooldown");
  CHECK(r.m.snapshot().cooldown);
  SAYS(r.now("g stop"), "OK stopped: " + rest(r.m));
  CHECK(!PUMPON);

  // on by hand, off from afar: it stays off with the switch closed, until the switch moves again
  probeAt(93.0); r.wait(500);
  hand(true);
  CHECK(r.m.snapshot().steaming);
  probeAt(130.0); r.wait(500);
  SAYS(r.now("g steam 0"), "OK steam off: cooldown");
  r.now("g stop");
  r.wait(2000);
  CHECK(!r.m.snapshot().steaming);
  hand(false);
  CHECK(!r.m.snapshot().steaming);
  probeAt(93.0); r.wait(500);

  // asked during a coffee: once it is over; withdrawn before: never
  r.now("g start");
  SAYS(r.now("g steam 1"), "OK steaming asked, it waits for the end of: extraction");
  SAYS(r.now("g steam 0"), "OK steam off: extraction");
  r.now("g steam 1");
  r.now("g stop");
  r.wait(10000);
  CHECK(r.m.snapshot().steaming);
  r.now("g steam 0");
  r.now("g stop");
  printf("steam: ok\n");
}

static void calibration() {
  Remote r;
  for (int i = 0; i < 300; i++) pressureWindows(r.m, 0.0f, 1);
  Serial.in = "c filter\n";
  for (int i = 0; i < 50; i++) pressureWindows(r.m, 0.0f, 1);
  CHECK(r.m.snapshot().calibrating);
  SAYS(r.now("g start"), "ERR busy: calibration");
  CHECK(r.m.snapshot().calibrating);
  const std::string stopped = r.now("g stop");
  CHECK(stopped.find("OK stopped: " + rest(r.m)) != std::string::npos && !PUMPON && !r.m.snapshot().calibrating);
  printf("calibration: ok\n");
}

// Nothing but an exact, whole line acts
static void garbage() {
  Remote r;
  const auto silentMachine = [&] { r.wait(300); const bool ok = !PUMPON && !r.m.snapshot().active && !screenOf(r.m).profileScreen(); Serial.out.clear(); return ok; };
  for (const char *line : {"g", "g ", "gstart", "g  start", "g start ", "g starts", "g Start", "g star", "g start 1", "g\tstart", "g stop start",
                           "g turn", "g turn ", "g turn 0", "g turn 21", "g turn -21", "g turn 100", "g turn 1x", "g turn --1", "g turn 1 ",
                           "g steam", "g steam 2", "g steam 10", "xg start", "x g start", " g start", "7g flush", "g startg start", "g stag start"}) {
    const std::string text = r.now(line);
    if (text.find("ERR syntax: g start|") != 0 || text.find("|steam 1|0") == std::string::npos) { printf("FAIL: \"%s\" answered \"%s\"\n", line, text.c_str()); fails++; }
    CHECK(silentMachine());
  }
  // far too long: dropped with its tail
  r.now("g start" + std::string(40, ' ') + "g start");
  CHECK(silentMachine());
  // cut by another line that took its place, without its newline
  Serial.in = "g startw 36.4\n"; r.pass(); CHECK(silentMachine());
  Serial.in = "g start";         r.pass(); CHECK(silentMachine());
  Serial.in = "v";               r.pass(); Serial.in = "\n"; r.pass(); CHECK(silentMachine());
  // left without its newline: forgotten, a newline that comes much later does not start the pump
  Serial.in = "g start"; r.pass(); r.wait(6000);
  Serial.in = "\n";      r.pass(); CHECK(silentMachine());
  // and the next line is read as usual, also in two pieces, or after a letter sent without a newline
  Serial.in = "g sto"; r.pass(); Serial.in = "p\r\n"; r.pass();
  SAYS(r.taken(), "OK nothing to stop: " + rest(r.m) + "\n");
  Serial.in = "hg flush\r\n"; r.pass(); r.pass();
  CHECK(PUMPON);
  r.now("g stop");

  // random bytes, with the letters of the line among them: the pump never runs
  srand(7);
  const char letters[] = "gg startopflushwarm 10-+xyz\n\n\r";
  for (int i = 0; i < 20000; i++) {
    Serial.in += letters[rand() % (sizeof(letters) - 1)];
    if (i % 8 == 0) { r.pass(); CHECK(!PUMPON); }
  }
  printf("garbage: ok\n");
}

// The journal is being sent: the answer comes on a line of its own, and the pump does not wait for the end of the journal
static void duringTheJournal() {
  Remote r;
  r.coffee();
  Serial.room = 30;
  stubMillisStep = 1;   // the clock moves in a pass: a little of the journal in each
  Serial.in = "j";
  for (int i = 0; i < 6; i++) r.pass();
  CHECK(consoleOf(r.m).sendingJournal());
  Serial.in = "g flush\n";
  r.pass();
  CHECK(PUMPON);
  stubMillisStep = 0;
  Serial.room = 1 << 20;
  r.wait(3000);
  const std::string text = r.taken();
  CHECK(text.find("\nOK flush\n") != std::string::npos && text.find("\nEND\n") != std::string::npos);
  r.now("g stop");
  printf("during the journal: ok\n");
}

// The encoder of the hand knows nothing of the gestures of the console: no arc of a hold, and its own push works after them
static void handAfterConsole() {
  Remote r;
  r.now("g long");
  for (int i = 0; i < 150; i++) { r.pass(); CHECK(inSettingsMode(r.m)); }   // no second long push follows
  r.now("g push");
  pins[PIN_START_BUTTON] = 0; r.wait(100); pins[PIN_START_BUTTON] = 1; r.wait(100);
  CHECK(PUMPON);
  SAYS(r.now("g start"), "ERR busy: extraction");
  pins[PIN_START_BUTTON] = 0; r.wait(100); pins[PIN_START_BUTTON] = 1; r.wait(100);
  CHECK(!PUMPON);
  printf("the hand after the console: ok\n");
}

int main() {
  SPI.hook = answer;
  startAndStop(); stopJustAfterTheEnd(); linesInARow(); flushAndWarm(); pausedCoffee(); noWaterError(); pressureLock(); emptyTank(); pressureLost(); neverGood(); contactsLost(); standby();
  settingsMode(); profiles(); linesAfterATurn(); pastCoffees(); tare(); pressureTurned(); steam(); calibration(); garbage(); duringTheJournal();
  handAfterConsole();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
