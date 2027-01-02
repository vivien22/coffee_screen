// The probe of the boiler fails, on the whole machine (decided by the user 2026-12-28): the coffee in progress goes to its end as if nothing had
// happened, no other one starts until the restart. A flush, a warm up and "Clean" do: they need no heat.
#include "MachineRig.h"

static const float ML_PER_PASS = 0.1f;   // 5 ml/s, in passes of 20 ms
static const uint8_t AUTO = 0, MANUAL = 2, TIME = 3;   // slots
static const char *const REFUSED = "ERR probe fault: restart the machine";

struct Rig {
  CoffeeMachine m;
  bool water = true;
  bool transducer = true;   // false: its wire is off
  bool silent = false;      // the probe is not read: a command p in every pass puts its next reading off again and again (testInputs())
  float bar = 6.0f;         // while the pump runs

  explicit Rig(uint8_t profile, unsigned long startsAt = 1000) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    SAVE(store, preinfusion, 4);
    SAVE(store, preinfusionWait, 3);
    SAVE(store, volume, 60);   // (long enough for the past coffees)
    SAVE(store, profile, profile);
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    stubWaterSensor = StubWaterSensor();
    Serial.in.clear();
    Serial.room = 1 << 20;
    t = startsAt;
    fakeProbe = FakeMax31865();
    m.begin();
    wait(500);
    Serial.out.clear();
  }
  void pass() {
    if (silent && Serial.in.empty()) Serial.in = "p\n";
    const bool runs = PUMPON && water;
    if (runs) flowOf(m).in += ML_PER_PASS;
    flowOf(m).rate = runs ? 300 : 0;
    pressureWindows(m, !transducer ? -1.4f : runs ? bar : 0.0f, 1);
  }
  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 20; i++) pass(); }
  bool runs() { return m.snapshot().active; }
  // One faulty reading, then a probe that reads well again: the fault is latched
  void loseProbe() {
    rtdRegister = 0;
    for (int i = 0; i < 50 && m.snapshot().temperatureValid; i++) pass();
    probeAt(93.0);
    CHECK(!m.snapshot().temperatureValid);
  }
  void push() { pressStart(m); pass(); }
  std::string say(const std::string &line) {
    Serial.out.clear();
    Serial.in = line + "\n";
    pass();
    std::string text = said();
    Serial.out.clear();
    if (!text.empty()) text.erase(text.size() - 1);
    return text;
  }
  void toItsEnd() { const unsigned long from = t; while (runs() && t - from < 200000) pass(); CHECK(!runs() && !PUMPON); }
  void chooseClean() { for (int i = 0; i < 20 && !settings(m).utility; i++) turnActive(m, 1); CHECK(settings(m).utility); wait(5000); }
};
#define SAYS(answer, expected) do { const std::string got = answer, want = expected; \
  if (got != want) { printf("FAIL line %d: \"%s\" and not \"%s\"\n", __LINE__, got.c_str(), want.c_str()); fails++; } } while (0)

static int journalLines() {
  Journal journal;
  JournalEntry e;
  int lines = 0;
  while (lines < JOURNAL_COUNT && journal.read(lines, e)) lines++;
  return lines;
}

enum When { NEVER, IN_PREINFUSION, IN_WAIT, IN_MAIN, IN_DROPS };

struct Coffee {
  JournalEntry line = {};
  unsigned long ms = 0;    // from the push to the stop of the pump
  bool failed = false;     // the moment asked for came
};

static Coffee coffee(uint8_t profile, When when) {
  static const ExtractionState STATES[] = {EXTRACTION_IDLE, EXTRACTION_PREINFUSION, EXTRACTION_PREINFUSION_WAIT, EXTRACTION_RUNNING, EXTRACTION_IDLE};
  Rig r(profile);
  Coffee c;
  r.push();
  CHECK(r.runs());
  const unsigned long start = t;
  while (r.runs() && t - start < 200000) {
    if (!c.failed && when >= IN_PREINFUSION && when <= IN_MAIN && r.m.snapshot().state == STATES[when]) {
      r.wait(200);
      CHECK(r.m.snapshot().state == STATES[when]);
      r.loseProbe();
      c.failed = true;
    }
    r.pass();
  }
  c.ms = t - start;
  if (when == IN_DROPS) {
    CHECK(r.m.snapshot().settlePending);
    r.loseProbe();
    CHECK(r.m.snapshot().settlePending);
    c.failed = true;
  }
  r.wait(12000);
  CHECK(journalLines() == 1);
  Journal journal;
  CHECK(journal.read(0, c.line));
  CHECK(resultShown(r.m));
  if (c.failed) {   // the next one
    r.push();
    CHECK(!r.runs() && !PUMPON);
  }
  return c;
}

// Whatever the phase it fails in, the coffee is the same to the pass, and so is its line
static void coffeeGoesToItsEnd() {
  int phases = 0;
  for (uint8_t profile = 0; profile < profileCount(); profile++) {
    const uint8_t slot = profileAt(profile).slot;
    if (profileAt(profile).utility || slot == MANUAL || slot == TIME) continue;   // (these two have no line)
    const Coffee healthy = coffee(profile, NEVER);
    CHECK(wentToItsEnd(healthy.line));
    for (When when : {IN_PREINFUSION, IN_WAIT, IN_MAIN, IN_DROPS}) {
      const Coffee c = coffee(profile, when);
      CHECK(c.ms == healthy.ms && memcmp(&c.line, &healthy.line, sizeof(JournalEntry)) == 0);
      if (slot == AUTO || when == IN_MAIN) CHECK(c.failed);
      phases += c.failed;
    }
  }

  // "Time" to its end, "Manual" until the push that stops it
  unsigned long ends[2];
  for (int lost = 0; lost < 2; lost++) {
    Rig r(profileIndexOfSlot(TIME));
    r.push();
    const unsigned long start = t;
    r.wait(2000);
    if (lost) r.loseProbe();
    r.toItsEnd();
    ends[lost] = t - start;
  }
  CHECK(ends[0] == ends[1] && ends[0] > 20000);
  Rig r(profileIndexOfSlot(MANUAL));
  r.push();
  r.wait(2000);
  r.loseProbe();
  r.wait(10000);
  CHECK(r.runs() && PUMPON);
  r.push();
  CHECK(!r.runs() && !PUMPON);
  printf("the coffee in progress: ok (%d phases)\n", phases);
}

// Every profile but the utility, by the button and by the console, until the restart
static void noOtherCoffee() {
  for (uint8_t profile = 0; profile < profileCount(); profile++) {
    if (profileAt(profile).utility) continue;
    Rig r(profile);
    Serial.in = "w 12.0\n";   // a scale that is not at 0: a start would tare it
    r.wait(100);
    r.loseProbe();
    Serial.in = "w 12.0\n";
    r.pass();
    CHECK(r.m.snapshot().scaleReady);
    const uint8_t tares = r.m.snapshot().taresAsked;
    r.push();
    CHECK(!r.runs() && !PUMPON && pins[PIN_VALVE_RELAY] == 0 && r.m.snapshot().taresAsked == tares);
    SAYS(r.say("g start"), REFUSED);
    r.wait(30000);
    r.push();
    CHECK(!r.runs() && !PUMPON && !HEATERON && journalLines() == 0);

    // The restart
    CoffeeMachine again;
    t += 1000;
    again.begin();
    step(again, 500);
    pressStart(again);
    step(again, 20);
    CHECK(again.snapshot().temperatureValid && again.snapshot().active && PUMPON);
  }

  // The no-water error is still cleared by the button
  Rig r(profileIndexOfSlot(MANUAL));
  r.water = false;
  r.push();
  r.wait(8000);
  CHECK(r.m.snapshot().noWaterError && !r.runs());
  r.loseProbe();
  r.push();
  CHECK(!r.m.snapshot().noWaterError && !r.runs());
  SAYS(r.say("g start"), REFUSED);
  CHECK(!r.runs());
  printf("no other coffee: ok\n");
}

// What a refused start leaves as it is: the same as after the refusal that was there before it, the pressure lost for a profile that needs it ("Flat")
static void refusedAsBefore() {
  enum Over { RESULT, PAST_COFFEE, SETTINGS_MODE, STANDBY, OVERS };
  for (int over = 0; over < OVERS; over++) {
    std::string left[2];
    for (int probe = 0; probe < 2; probe++) {
      Rig r(profileIndexOfSlot(6));
      r.push();
      r.toItsEnd();
      r.wait(5000);
      if (over != RESULT) r.wait(RESULT_MS + 1000);
      if (probe) r.loseProbe(); else { r.transducer = false; r.wait(1000); }
      if (over == PAST_COFFEE) { r.say("g turn -1"); r.wait(1500); CHECK(r.m.snapshot().pastCoffee.open); }
      if (over == SETTINGS_MODE) { r.say("g long"); r.wait(500); CHECK(inSettingsMode(r.m)); }
      if (over == STANDBY) { forceStandby(r.m); r.wait(500); CHECK(r.m.snapshot().standby); }
      if (over == RESULT) CHECK(resultShown(r.m));
      pins[PIN_START_BUTTON] = 0;   // the button itself: it is what wakes
      r.wait(200);
      pins[PIN_START_BUTTON] = 1;
      r.wait(200);
      const MachineSnapshot &s = r.m.snapshot();
      CHECK(!r.runs() && !PUMPON && !s.standby);
      char text[96];
      snprintf(text, sizeof(text), "result %d past %d settings %d parameter %d lines %d volume %d seconds %d", resultShown(r.m), s.pastCoffee.open,
               inSettingsMode(r.m), activeParameter(r.m), journalLines(), s.volumeTenths, s.durationSeconds);
      left[probe] = text;
    }
    SAYS(left[1], left[0]);
  }
  printf("what a refused start leaves: ok\n");
}

// The coffee that waits for water is still the one in progress
static void pausedCoffee() {
  for (bool console : {false, true}) for (bool before : {false, true}) {
    Rig r(profileIndexOfSlot(AUTO));
    r.push();
    while (r.runs() && r.m.snapshot().state != EXTRACTION_RUNNING) r.pass();
    if (before) r.loseProbe();
    r.water = false;
    r.wait(8000);
    CHECK(extractionOf(r.m).paused() && !PUMPON);
    if (!before) r.loseProbe();
    r.water = true;
    if (console) SAYS(r.say("g start"), "OK extraction"); else r.push();
    CHECK(PUMPON && !extractionOf(r.m).paused());
    r.toItsEnd();
    r.wait(12000);
    Journal journal;
    JournalEntry e;
    CHECK(journalLines() == 1 && journal.read(0, e) && e.reason == END_TARGET);
    SAYS(r.say("g start"), REFUSED);
    CHECK(!r.runs());
  }
  printf("paused coffee: ok\n");
}

static void cleaningAndWater() {
  Rig r(profileIndexOfSlot(AUTO));
  r.loseProbe();
  SAYS(r.say("g flush"), "OK flush");
  CHECK(PUMPON);
  SAYS(r.say("g warm"), "OK warm up");
  r.say("g stop");
  r.wait(5000);
  pushSelect(r.m, PUSH_SHORT);
  r.pass();
  CHECK(extractionOf(r.m).isFlush() && PUMPON);
  r.toItsEnd();

  // "Clean" by the button, by the console, and when the probe fails in the middle of it
  r.bar = 9.0f;
  r.chooseClean();
  r.push();
  CHECK(r.runs() && PUMPON);
  r.toItsEnd();
  CHECK(r.m.snapshot().durationSeconds == 90 && !r.m.snapshot().basketMissing);
  SAYS(r.say("g start").substr(0, 9), "OK Clean,");
  r.say("g stop");
  CHECK(!r.runs());

  Rig c(profileIndexOfSlot(AUTO));
  c.bar = 9.0f;
  c.chooseClean();
  c.push();
  c.wait(15000);
  c.loseProbe();
  c.toItsEnd();
  CHECK(c.m.snapshot().durationSeconds == 90 && !c.m.snapshot().basketMissing);

  // Its own refusal is the one said, and the coffee under it stays refused once it is chosen again
  c.transducer = false;
  c.wait(1000);
  SAYS(c.say("g start"), "ERR no pressure to trust for a cleaning program");
  c.transducer = true;
  c.wait(1000);
  calls.clear();
  c.wait(1000);
  CHECK(!has("temperr(0,0,0,0)"));   // "Clean" says nothing of it...
  for (int i = 0; i < 3; i++) turnActive(c.m, 1);   // (past "Descale")
  CHECK(!inForce(c.m).utility);
  c.wait(5000);
  CHECK(has("temperr(0,0,0,0)"));    // ...the coffee profile does
  SAYS(c.say("g start"), REFUSED);
  CHECK(!c.runs());
  printf("Clean, flush and warm up: ok\n");
}

// ---------- The probe is good but not read (decided by the owner 2026-12-28): the heater alone waits for it ----------

// No reading for `gap` ms, from one in this very pass to the next. Returns how long after the first the heater was found off; 0: it stayed on
static unsigned long noReadingFor(Rig &r, unsigned long gap) {
  while (probeOf(r.m).sinceReading(t) != 0) r.pass();
  const unsigned long from = t;
  CHECK(HEATERON && !r.m.snapshot().probeSilent);
  unsigned long cutAfter = 0;
  while (t - from < gap - 20) {
    r.silent = t + 20 - from <= gap - 260;   // the reading comes 250 ms after the last command p
    r.pass();
    if (cutAfter == 0 && !HEATERON) cutAfter = t - from;
    if (cutAfter != 0) CHECK(!HEATERON && !r.m.snapshot().heaterOn);
    CHECK(probeOf(r.m).sinceReading(t) == t - from && r.m.snapshot().probeSilent == (t - from > 1000) && r.m.snapshot().temperatureValid);
  }
  r.pass();
  CHECK(probeOf(r.m).sinceReading(t) == 0 && HEATERON && !r.m.snapshot().probeSilent);   // on again in the pass of the reading
  return cutAfter;
}

static std::string gapSaid(Rig &r) {
  const std::string text = r.say("p");
  const size_t at = text.find(" | longest gap ");
  CHECK(at != std::string::npos && text.find("PROBE ok | ") < at);
  return at == std::string::npos ? "" : text.substr(at + 3, text.find('\n', at) - at - 3);
}

static void heaterWaitsForTheProbe() {
  enum Where { REST, STEAM, CLEAN, WARM, COFFEE, WRAP, WHERES };
  for (int where = 0; where < WHERES; where++) {
    Rig r(profileIndexOfSlot(AUTO), where == WRAP ? 0xFFFFFFFFul - 9000 : 1000);
    probeAt(60.0);   // full power
    if (where == STEAM) pins[PIN_STEAM_SWITCH] = 0;
    if (where == CLEAN) { r.bar = 9.0f; r.chooseClean(); r.push(); CHECK(r.runs()); }
    if (where == WARM) SAYS(r.say("g warm"), "OK warm up");
    if (where == COFFEE) r.push();
    r.wait(6000);
    CHECK(isSteaming(r.m) == (where == STEAM));
    gapSaid(r);
    calls.clear();
    CHECK(noReadingFor(r, 900) == 0);
    CHECK(noReadingFor(r, 1000) == 0);
    SAYS(gapSaid(r), "longest gap 1000 ms | heater cuts since the start: 0");
    CHECK(noReadingFor(r, 1100) == 1020);   // the first pass over 1 s
    CHECK(noReadingFor(r, 9000) == 1020);
    SAYS(gapSaid(r), "longest gap 9000 ms | heater cuts since the start: 2");
    // (40 ms: this p comes 2 passes after the reading; the p sent in every pass start the longest gap again, the one going on is told whole)
    SAYS(gapSaid(r), "longest gap 40 ms | heater cuts since the start: 2");
    CHECK(!has("temperr(0,0,0,0)"));
    if (where == WRAP) CHECK((uint32_t)t < 0x80000000u);
  }

  // At the start: nothing before the first pass, then the reading of the start lasts 1 s as any other
  probeAt(60.0);
  t += 5000;
  Serial.in.clear();
  CoffeeMachine m;
  m.begin();
  CHECK(!HEATERON);
  const unsigned long from = t;
  bool heated = false;
  while (t - from < 3000) { Serial.in = "p\n"; step(m, 20); heated = heated || HEATERON; CHECK(t - from <= 1000 || !HEATERON); }
  CHECK(heated && m.snapshot().temperatureValid);

  // A fault is still a fault, found at the end of a silence, and a silence after it is nothing more
  Rig r(profileIndexOfSlot(AUTO));
  r.silent = true;
  r.wait(3000);
  CHECK(r.m.snapshot().probeSilent && r.m.snapshot().temperatureValid && !HEATERON);
  r.silent = false;
  calls.clear();
  r.loseProbe();
  r.wait(1000);
  CHECK(!r.m.snapshot().temperatureValid && !r.m.snapshot().probeSilent && !HEATERON && has("temperr(0,0,0,0)"));
  r.push();
  CHECK(!r.runs() && !PUMPON);
  r.silent = true;
  r.wait(3000);
  CHECK(!r.m.snapshot().probeSilent && !r.m.snapshot().temperatureValid);
  printf("the heater waits for the probe: ok\n");
}

// The chip that loses its configuration and gives its last value for ever: set again, or the heater goes off
static void configurationLost() {
  for (bool coffee : {false, true}) {
    Rig r(profileIndexOfSlot(AUTO));
    probeAt(60.0);
    if (coffee) r.push();
    r.wait(3000);
    calls.clear();
    // once: one reading missed, the heater does not see it
    while (probeOf(r.m).sinceReading(t) != 0) r.pass();
    fakeProbe.config = 0x81;
    for (int i = 0; i < 50; i++) { r.pass(); CHECK(HEATERON); }
    CHECK(gapSaid(r) == "longest gap 520 ms | heater cuts since the start: 0" && probeOf(r.m).configsLost() == 1);
    // for good: off after 1 s, no fault, no coffee lost; then it comes back by itself
    while (probeOf(r.m).sinceReading(t) != 0) r.pass();
    const unsigned long from = t;
    fakeProbe.config = 0x81;
    fakeProbe.deaf = true;
    while (t - from < 5000) { r.pass(); CHECK(HEATERON == (t - from <= 1000) && r.m.snapshot().temperatureValid && r.runs() == coffee); }
    const std::string text = r.say("p");
    CHECK(text.find("PROBE ok | config 0x81 ") != std::string::npos && text.find(" | config lost: 20 | longest gap ") != std::string::npos);
    if (!coffee) { r.push(); CHECK(r.runs()); }
    fakeProbe.deaf = false;
    r.wait(600);
    CHECK(HEATERON && !r.m.snapshot().probeSilent && !has("temperr(0,0,0,0)"));
    // the chip restarts: a fault, as before
    fakeProbe.config = 0;
    fakeProbe.held = 0;
    r.wait(600);
    CHECK(!HEATERON && !r.m.snapshot().temperatureValid && r.runs());
  }
  printf("the configuration lost: ok\n");
}

// A coffee started and run to its end without a reading is the same to the pass, and so is its line; the next one starts
static void coffeeWithoutReadings() {
  for (uint8_t profile = 0; profile < profileCount(); profile++) {
    const uint8_t slot = profileAt(profile).slot;
    if (profileAt(profile).utility || slot == MANUAL || slot == TIME) continue;
    const Coffee healthy = coffee(profile, NEVER);
    Rig r(profile);
    r.silent = true;
    r.wait(3000);
    CHECK(r.m.snapshot().probeSilent && !HEATERON);
    calls.clear();
    r.push();
    CHECK(r.runs() && PUMPON);
    const unsigned long start = t;
    while (r.runs() && t - start < 200000) { r.pass(); CHECK(!HEATERON); }
    CHECK(t - start == healthy.ms);
    CHECK(heaterModelWater(r.m) > 20);   // the model of the boiler has followed the water all along
    r.wait(12000);
    Journal journal;
    JournalEntry line = {};
    CHECK(journalLines() == 1 && journal.read(0, line) && memcmp(&line, &healthy.line, sizeof(line)) == 0);
    CHECK(resultShown(r.m) && !has("temperr(0,0,0,0)"));
    r.push();
    CHECK(r.runs() && PUMPON);
  }
  printf("coffees without a reading: ok\n");
}

int main() {
  SPI.hook = answer;
  coffeeGoesToItsEnd(); noOtherCoffee(); refusedAsBefore(); pausedCoffee(); cleaningAndWater();
  heaterWaitsForTheProbe(); configurationLost(); coffeeWithoutReadings();
  stubPressureCount = 0;
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
