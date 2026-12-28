// "Clean" (docs/profiles/clean.json), a utility, on the whole machine: its cycles, that nothing of it is kept, what stops it, and the coffee that comes
// back after it.
#include "MachineRig.h"

static const int CYCLES = 5;
static const uint8_t COFFEE_SLOT = 0;

#define SAYS_LINE(answer, expected) do { const std::string got = answer, want = expected; \
  if (got != want) { printf("FAIL line %d: \"%s\" and not \"%s\"\n", __LINE__, got.c_str(), want.c_str()); fails++; } } while (0)

enum Basket { BLIND, FORGOTTEN };

// A machine at rest on the AUTO profile, and what its pump finds
struct Machine {
  CoffeeMachine m;
  Basket basket = BLIND;
  bool water = true;
  bool sensor = true;     // false: the wire of the transducer is off
  float bar = 0.0f;

  Machine() {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    start();
  }
  // The power comes: what the data flash holds is all that is left of before
  void start() {
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    stubWaterSensor = StubWaterSensor();
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(500);
    Serial.out.clear();
  }

  // 20 ms. A blind basket fills with a few ml, then nothing flows; without it the water runs out freely, at 1 bar. The valve closed: the pump side
  // keeps its pressure, the basket is emptied (it has to be filled again).
  void pass() {
    const bool pump = PUMPON, open = pins[PIN_VALVE_RELAY] == 1;
    float ml = 0.0f;
    if (open && !wasOpen_) bar = 0.0f;
    if (pump && water) {
      if (basket == FORGOTTEN) { bar = 1.0f; ml = 0.16f; }
      else if (bar < 9.0f) { bar += 0.15f; ml = 0.06f; }
    }
    if (open && !pump) bar = 0.0f;
    wasOpen_ = open;
    flowOf(m).in += ml;
    flowOf(m).rate = ml * 3000.0f;
    if (weights) Serial.in += "w 12.0\n";
    pressureWindows(m, sensor ? bar : -1.4f, 1);
  }
  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 20; i++) pass(); }

  // "Clean" chosen as the user does: to the last profile of the menu, one detent after the other
  void chooseClean() {
    turnActive(m, 1);
    while (!settings(m).utility) turnActive(m, 1);
    wait(5000);   // the usual screen is back, the settings are written
  }
  void push() { pressStart(m); }
  bool runs() { return m.snapshot().active; }
  // Until it ends; its time in ms
  unsigned long toItsEnd() {
    const unsigned long from = t;
    while (runs() && t - from < 200000) pass();
    return t - from;
  }

  bool weights = false;   // a scale sends its weight in every pass
 private:
  bool wasOpen_ = false;
};

static void inTheMenu() {
  Machine r;
  const uint8_t last = profileCount() - 1;
  CHECK(strcmp(profileAt(last).shortName, "Clean") == 0 && profileAt(last).utility);
  for (uint8_t i = 0; i < last; i++) CHECK(!profileAt(i).utility);

  // Chosen over the coffee in use, whatever the turns passed; its time is the target
  const int16_t coffee = inForce(r.m).profile;
  const uint8_t slotWritten = EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE];
  calls.clear();
  r.chooseClean();
  CHECK(inForce(r.m).profile == coffee && inForce(r.m).chosenProfile() == last);
  CHECK(has("time(90,0,0,0)"));   // 90 s in large digits
  CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] == slotWritten && slotWritten == COFFEE_SLOT);

  // A coffee chosen after it takes its place
  turnActive(r.m, 1); turnActive(r.m, 1);
  CHECK(inForce(r.m).utility == 0 && inForce(r.m).profile == 0);
  printf("in the menu: ok\n");
}

// Five times 10 s with the pump and the valve open, 10 s between them with everything off
static void cycles() {
  Machine r;
  r.chooseClean();
  calls.clear();
  r.push();
  CHECK(PUMPON && pins[PIN_VALVE_RELAY] == 1);   // in the pass of the push
  r.pass();
  const unsigned long start = t;
  float highest = 0.0f;
  for (int step = 0; step < 2 * CYCLES - 1; step++) {
    while (t - start < step * 10000UL + 5000UL) {
      r.pass();
      highest = max(highest, r.m.snapshot().bar);
    }
    const bool pressurise = step % 2 == 0;
    CHECK(r.runs() && pins[PIN_VALVE_RELAY] == pressurise && (extractionOf(r.m).pumpLevel() > 0 || !PUMPON));
    if (!pressurise) CHECK(!PUMPON);
    CHECK(pumpRegulated(r.m) == pressurise && extractionOf(r.m).phaseIndex() == step);
    // the time left is the one of the whole programme, the arc the one of the phase
    CHECK(abs((int)r.m.snapshot().phaseSecondsLeft - (85 - 10 * step)) <= 1);
    CHECK(fabsf(r.m.snapshot().phaseProgress - 5000.0f / (10000 - ARC_CLOSED_MS)) < 0.01f);
  }
  r.toItsEnd();
  CHECK(highest > UTILITY_PRESSURE_BAR && highest < 10.0f);
  CHECK(labs((long)(t - start) - 90000L) < 100 && !PUMPON && pins[PIN_VALVE_RELAY] == 0);
  CHECK(extractionOf(r.m).endReason() == END_TIMER && !r.m.snapshot().noWaterError && !r.m.snapshot().basketMissing);

  // No result: the time of the programme is back at once, ready for the clear water, and no graph was drawn
  r.wait(100);
  CHECK(!resultShown(r.m) && has("time(90,0,0,0)"));
  for (const std::string &call : calls) CHECK(call.compare(0, 5, "graph") != 0 && call.compare(0, 4, "live") != 0);
  printf("cycles: ok\n");
}

// The arc: a circle for each phase, the pauses too (asked by the user 2026-12-28), from 0 to closed, seen so before it goes back to 0
static void arcOfEachPhase() {
  Machine r;
  r.chooseClean();
  r.push();
  r.pass();
  const ShotProfile &clean = profileAt(profileCount() - 1);
  int circles = 0;
  while (r.runs() && circles < 20) {
    const uint8_t phase = extractionOf(r.m).phaseIndex();
    const unsigned long from = t, lasts = clean.phases[phase].durationSeconds * 1000UL;
    float progress = 0.0f;
    int drawn = 0;
    unsigned long closed = 0, emptyAt = 0;
    CHECK(r.m.snapshot().phaseProgress < 0.01f);
    while (r.runs() && extractionOf(r.m).phaseIndex() == phase) {
      const int shown = arcDrawn(screenOf(r.m));
      const bool back = t - from < 1000;   // (the circle before unwinds)
      CHECK(r.m.snapshot().phaseProgress >= progress && (back || shown >= drawn));
      if (emptyAt == 0 && shown <= 24) emptyAt = t;
      CHECK(!arcOnScreen || shown > 0 || arcWanted(screenOf(r.m)) <= 24);
      progress = r.m.snapshot().phaseProgress;
      drawn = shown;
      if (shown == ARC_SEGMENTS && !back) closed += 20;
      r.pass();
    }
    CHECK(emptyAt - from <= 600 && progress == 1.0f && drawn == ARC_SEGMENTS);
    CHECK(closed >= ARC_CLOSED_MS - 60 && closed <= ARC_CLOSED_MS + 60);
    CHECK(labs((long)(t - from - lasts)) <= 40);
    circles++;
  }
  CHECK(circles == clean.phaseCount && circles == 2 * CYCLES - 1);
  r.wait(60);
  CHECK(arcWanted(screenOf(r.m)) == 0 && arcDrawn(screenOf(r.m)) == 0 && !arcOnScreen);

  // Cut in the middle of a phase, by the hand or without the basket; the next programme starts from an empty ring, a flush has its own circle
  for (int how = 0; how < 3; how++) {
    r.push();
    r.wait(how == 1 ? 14000 : 4000);
    CHECK(arcDrawn(screenOf(r.m)) > 60);
    if (how == 2) { r.basket = FORGOTTEN; r.toItsEnd(); CHECK(r.m.snapshot().basketMissing); } else r.push();
    r.wait(60);
    CHECK(arcWanted(screenOf(r.m)) == 0 && arcDrawn(screenOf(r.m)) == 0 && !arcOnScreen);
    r.wait(3000);
  }
  pushSelect(r.m, PUSH_SHORT);
  int before = 0;
  for (r.pass(); r.runs(); r.pass()) { const int shown = arcDrawn(screenOf(r.m)); CHECK(shown >= before || shown == 0); before = shown; }
  r.wait(60);
  CHECK(before > 200 && !arcOnScreen);
  printf("arc of each phase: ok\n");
}

// Not a coffee: no line in the journal, no curve, no sample nor NEWSHOT for the bridge, no tare, no CAL, nothing learned, nothing written
static void nothingKept() {
  Machine r;
  r.chooseClean();
  r.weights = true;
  r.wait(500);
  Serial.out.clear();
  static uint8_t before[sizeof(EEPROM.mem)];
  memcpy(before, EEPROM.mem, sizeof(before));
  const float loss = inForce(r.m).loss;

  for (int run = 0; run < 2; run++) {   // with detergent, then with clear water
    r.push();
    CHECK(PUMPON && !extractionOf(r.m).weighed());
    r.pass();
    r.toItsEnd();
    CHECK(extractionOf(r.m).endReason() == END_TIMER && !r.m.snapshot().settlePending);
    r.wait(10000);
  }
  CHECK(Serial.out.empty());   // (the samples "S ..." too)
  CHECK(!calOffered(r.m) && inForce(r.m).loss == loss && journalOf(r.m).pressureCurve().tenths == nullptr);
  CHECK(memcmp(before, EEPROM.mem, sizeof(before)) == 0);
  Journal journal; JournalEntry e;
  CHECK(!journal.read(0, e));
  printf("nothing kept: ok\n");
}

static void stopped() {
  for (int step = 0; step < 2; step++) {   // in a pressurise phase, in a release
    Machine r;
    r.chooseClean();
    r.push();
    r.wait(step * 10000 + 5000);
    CHECK(PUMPON == (step == 0));
    if (step == 0) r.push(); else { Serial.in = "g stop\n"; r.pass(); CHECK(Serial.out.find("OK stopped: rest, profile Clean\n") != std::string::npos); }
    CHECK(!PUMPON && pins[PIN_VALVE_RELAY] == 0 && !extractionOf(r.m).isActive());
    r.pass();
    // still chosen: the next push starts it from its beginning
    CHECK(inForce(r.m).utility != 0 && !r.m.snapshot().basketMissing);
    r.push();
    r.pass();
    CHECK(r.runs() && extractionOf(r.m).phaseIndex() == 0 && r.m.snapshot().phaseSecondsLeft == 90);
  }
  printf("stopped: ok\n");
}

static void safeties() {
  {   // the tank is empty: no water, no pressure
    Machine r;
    r.chooseClean();
    r.water = false;
    r.push();
    r.pass();
    CHECK(r.toItsEnd() <= NO_FLOW_TIMEOUT_MS + 100);
    CHECK(r.m.snapshot().noWaterError && !r.m.snapshot().basketMissing && !PUMPON && pins[PIN_VALVE_RELAY] == 0);
  }
  {   // it empties during the programme
    Machine r;
    r.chooseClean();
    r.push();
    r.wait(35000);
    r.water = false;
    CHECK(r.toItsEnd() < 15000 && r.m.snapshot().noWaterError && !PUMPON);
  }
  {   // the blind basket was forgotten: the first phase, not the next ones
    Machine r;
    r.chooseClean();
    r.basket = FORGOTTEN;
    r.push();
    r.pass();
    const unsigned long ran = r.toItsEnd();
    CHECK(ran >= 9900 && ran <= 10100);
    CHECK(r.m.snapshot().basketMissing && !r.m.snapshot().noWaterError && !PUMPON && pins[PIN_VALVE_RELAY] == 0);
    Serial.out.clear(); Serial.in = "g stop\n"; r.pass();
    SAYS_LINE(said(), "OK nothing to stop: rest, profile Clean, no basket\n");
    // put in place: the next push starts, and says so
    r.basket = BLIND;
    r.push();
    r.pass();
    CHECK(r.runs() && !r.m.snapshot().basketMissing);
    r.toItsEnd();
    CHECK(extractionOf(r.m).endReason() == END_TIMER);
  }
  {   // an overpressure goes to the journal, as one of a flush
    Machine r;
    r.chooseClean();
    r.push();
    r.wait(3000);
    pressureWindows(r.m, 12.5f, PRESSURE_MAX_WINDOWS);
    CHECK(r.m.snapshot().pressureLocked && !PUMPON);
    r.wait(5000);
    Journal journal; JournalEntry e;
    CHECK(journal.read(0, e) && e.reason == END_OVERPRESSURE);
  }
  {   // the transducer cannot be trusted: it does not start, and says so; lost during the programme: the pump stops at once, never at full power
    Machine r;
    r.chooseClean();
    r.sensor = false;
    r.wait(1000);
    CHECK(!r.m.snapshot().pressureValid);
    Serial.out.clear(); Serial.in = "g start\n"; r.wait(100);
    SAYS_LINE(said(), "ERR no pressure to trust for a cleaning program\n");
    r.push(); r.wait(100);
    CHECK(!PUMPON && !r.runs() && pins[PIN_VALVE_RELAY] == 0 && has("topName(No sensor,1)"));
    r.sensor = true;
    r.wait(2000);
    CHECK(r.m.snapshot().pressureValid);
    r.push(); r.wait(5000);
    CHECK(r.runs());
    r.sensor = false;
    int full = 0;
    while (r.runs()) { r.pass(); full += PUMPON && r.m.snapshot().pressureValid == false; }
    CHECK(full == 0 && !PUMPON && pins[PIN_VALVE_RELAY] == 0 && !r.m.snapshot().basketMissing && !r.m.snapshot().noWaterError);
  }
  printf("safeties: ok\n");
}

// It stays chosen after its run, but it is never what the machine starts with
static void coffeeComesBack() {
  {
    Machine r;
    r.chooseClean();
    r.push();
    r.pass();
    r.toItsEnd();
    CHECK(inForce(r.m).utility != 0);
    mutableInForce(r.m).standbyMinutes = 1;
    r.wait(62000);
    CHECK(r.m.snapshot().standby && inForce(r.m).utility == 0);
    calls.clear();
    wake(r.m);
    r.wait(100);
    CHECK(profileAt(inForce(r.m).chosenProfile()).slot == COFFEE_SLOT && has("vol(40,1,0,1)"));
    r.push();
    CHECK(strcmp(extractionOf(r.m).profile().id, "current_auto") == 0);
  }
  {   // the power is cut: the flash of the first machine is the one the next one reads
    Machine r;
    r.chooseClean();
    std::unique_ptr<CoffeeMachine> next(new CoffeeMachine);
    next->begin();
    CHECK(inForce(*next).utility == 0 && profileAt((uint8_t)inForce(*next).profile).slot == COFFEE_SLOT);
  }
  printf("the coffee comes back: ok\n");
}

// The settings are those of the coffee: no settings mode, the console lists the coffee and says that the utility is chosen
static void settingsAndConsole() {
  Machine r;
  r.chooseClean();
  Serial.in = "s\n";
  r.pass();
  std::string list = said();
  CHECK(list.find("\nPROFILE 0 1 Ascaso\n") != std::string::npos && list.find("\nUTILITY Clean\nEDIT 0\n") != std::string::npos);
  int profiles = 0;
  for (size_t at = 0; (at = list.find("PROFILE ", at)) != std::string::npos; at++) profiles++;
  CHECK(profiles == profileCount() - 1);

  // a value changed from the phone: of the coffee, the utility stays chosen
  Serial.out.clear();
  Serial.in = "s volume 33\n";
  r.pass();
  SAYS_LINE(said(), "OK volume 33\n");
  r.wait(3000);
  CHECK(inForce(r.m).volume == 33 && inForce(r.m).utility != 0);

  // no settings mode: the hold of the encoder draws no arc and opens nothing, by hand and from the console
  bool arc = false;
  encSet(0, 1);
  for (int i = 0; i < 100; i++) { r.pass(); arc = arc || holdArcShown(screenOf(r.m)); }
  encSet(1, 1);
  r.wait(500);
  CHECK(!arc && !inSettingsMode(r.m));
  Serial.out.clear();
  Serial.in = "g long\n";
  r.pass();
  SAYS_LINE(said(), "ERR nothing changed: rest, profile Clean\n");
  CHECK(!inSettingsMode(r.m) && inForce(r.m).utility != 0);

  // and it is there again with a coffee
  turnActive(r.m, 1); turnActive(r.m, 1); r.wait(5000);
  CHECK(inForce(r.m).utility == 0);
  encSet(0, 1);
  for (int i = 0; i < 100; i++) { r.pass(); arc = arc || holdArcShown(screenOf(r.m)); }
  encSet(1, 1);
  r.wait(500);
  CHECK(arc && inSettingsMode(r.m));
  toggleSettings(r.m);
  r.wait(100);
  r.chooseClean();

  Serial.out.clear();
  Serial.in = "g start\n";
  r.pass();
  SAYS_LINE(said(), "OK Clean, 90 s left\n");
  r.wait(2000);
  Serial.out.clear();
  Serial.in = "g start\n";
  r.pass();
  SAYS_LINE(said(), "ERR busy: Clean, 88 s left\n");

  printf("settings and console: ok\n");
}

// The select button through its pin: the flush as ever, but whatever the push it stays a flush
static void flushOnly() {
  Machine r;
  r.chooseClean();
  r.basket = FORGOTTEN;   // (the water runs)
  auto flushing = [&]() { return PUMPON && r.m.snapshot().state == EXTRACTION_FLUSHING; };
  auto select = [&](unsigned long ms) { pins[PIN_SELECT_BUTTON] = 0; r.wait(ms); pins[PIN_SELECT_BUTTON] = 1; r.wait(100); };

  // to its end
  const unsigned long start = t;
  select(100);
  CHECK(flushing());
  r.toItsEnd();
  CHECK(labs((long)(t - start) - inForce(r.m).flush * 1000L) < 200 && !r.m.snapshot().noWaterError);

  // a second push, later: it stops
  r.wait(1000);
  select(100); r.wait(DOUBLE_PUSH_MS);
  CHECK(flushing());
  select(100);
  CHECK(!PUMPON && !r.runs());

  // a double push: the second one leaves it alone, a third one stops it, soon or late
  for (unsigned long later : {0UL, 1000UL}) {
    r.wait(1000);
    select(100); select(100);
    CHECK(flushing());
    r.wait(later);
    CHECK(flushing());
    select(100);
    CHECK(!PUMPON && !r.runs());
  }

  // a long push: a flush, to its end; released, the next push stops it
  r.wait(1000);
  select(LONG_PUSH_MS + 500);
  CHECK(flushing());
  select(100);
  CHECK(!PUMPON && !r.runs());

  // the console: refused at rest and over a flush, which goes on
  r.wait(1000);
  Serial.out.clear(); Serial.in = "g warm\n"; r.pass();
  SAYS_LINE(said(), "ERR no warm up with a cleaning program\n");
  CHECK(!PUMPON && !r.runs());
  Serial.in = "g flush\n"; r.pass(); r.wait(500);
  Serial.out.clear(); Serial.in = "g warm\n"; r.pass();
  SAYS_LINE(said(), "ERR no warm up with a cleaning program\n");
  CHECK(flushing());
  r.toItsEnd();

  // the basket was left in place: the flush stops well before the overpressure lock
  r.basket = BLIND;
  r.wait(1000);
  const unsigned long pushed = t;
  float highest = 0.0f;
  pins[PIN_SELECT_BUTTON] = 0; r.wait(100); pins[PIN_SELECT_BUTTON] = 1;
  CHECK(flushing());
  while (r.runs()) { r.pass(); highest = max(highest, r.bar); }
  CHECK(t - pushed < 2000 && highest < UTILITY_PRESSURE_BAR + 2.0f && !PUMPON && !r.m.snapshot().pressureLocked && !r.m.snapshot().noWaterError);
  r.basket = FORGOTTEN;
  r.wait(1000);

  // the coffee is back: so is the warm up
  turnActive(r.m, 1); turnActive(r.m, 1); r.wait(5000);
  select(LONG_PUSH_MS + 500);
  CHECK(PUMPON && r.m.snapshot().state == EXTRACTION_WARMING);
  printf("flush only: ok\n");
}

// ----- The steps in place of the volume (decided by the user 2026-12-28) -----

// What the volume field holds: the step, how many there are, its tag. Whatever the scale says.
static bool stepsOnScreen(Machine &r, int step, PhaseTag tag) {
  ScreenController &screen = screenOf(r.m);
  return volumeTagShown(screen) == tag && volumeFieldShown(screen, volumeShown(screen)) == step && !weightShown(screen);
}
static bool noStep(const MachineSnapshot &s) { return s.step == 0 && s.stepCount == 0 && !s.stepPumps; }
static bool restOnScreen(Machine &r) { return noStep(r.m.snapshot()) && stepsOnScreen(r, 0, PHASE_TAG_STEPS) && durationShown(screenOf(r.m)) == 90; }

// The calls that drew the volume field, and those that drew the steps with their tag
static int drawn(const char *what, bool wholeOnly = false) {
  int count = 0;
  for (const std::string &call : calls) count += call.compare(0, strlen(what), what) == 0 && (!wholeOnly || call.substr(call.size() - 3) == ",1)");
  return count;
}

static void steps(bool scale) {
  Machine r;
  r.weights = scale;
  CHECK(noStep(r.m.snapshot()));
  r.wait(3000);
  CHECK(weightShown(screenOf(r.m)) == scale);
  r.chooseClean();
  CHECK(restOnScreen(r));

  // Each phase of the profile, which says itself how many there are
  const ShotProfile &clean = profileAt((uint8_t)inForce(r.m).utility);
  int count = 0;
  for (int i = 0; i < clean.phaseCount; i++) count += clean.phases[i].pumpRuns();
  CHECK(count == CYCLES);
  calls.clear();
  r.push();
  r.pass();
  const unsigned long start = t;
  int step = 0;
  for (int phase = 0; phase < clean.phaseCount; phase++) {
    const bool pumps = clean.phases[phase].pumpRuns();
    step += pumps;
    for (unsigned long at : {300UL, 5000UL, 9700UL}) {   // (from its start to its end)
      while (t - start < phase * 10000UL + at) r.pass();
      const MachineSnapshot &s = r.m.snapshot();
      CHECK(s.step == step && s.stepCount == count && s.stepPumps == pumps && s.stepPumps == PUMPON);
      CHECK(stepsOnScreen(r, step, pumps ? PHASE_TAG_STEPS_PUMP : PHASE_TAG_STEPS_WAIT));
    }
  }
  r.toItsEnd();
  r.wait(100);
  CHECK(restOnScreen(r));

  // Once per phase and once at each end, nothing of a volume, of a weight, nor again while the seconds and the scale go on
  CHECK(drawn("vol(") == 0 && drawn("steps(") == drawn("steps(", true) && drawn("steps(") <= clean.phaseCount + 2);
  CHECK(has("steps(3,5,14,1)") && has("steps(3,5,15,1)") && has("steps(0,5,13,1)"));
  CHECK(PHASE_TAG_STEPS == 13 && PHASE_TAG_STEPS_PUMP == 14 && PHASE_TAG_STEPS_WAIT == 15);

  // A flush shows its water in whole ml with its tag, never the weight; then the steps are back
  r.basket = FORGOTTEN;
  pushSelect(r.m, PUSH_SHORT);
  r.wait(2000);
  CHECK(r.m.snapshot().state == EXTRACTION_FLUSHING && noStep(r.m.snapshot()));
  CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_FLUSH && volumeShown(screenOf(r.m)) == (r.m.snapshot().flushTenths + 5) / 10);
  CHECK(volumeShown(screenOf(r.m)) > 0 && drawn("vol(") == 0 && drawn("dur(") == 0);
  r.toItsEnd();
  r.wait(100);
  CHECK(restOnScreen(r));
  r.basket = BLIND;

  // The coffee is back: its volume or the weight, and no step in the snapshot while it runs
  turnActive(r.m, 1); turnActive(r.m, 1); r.wait(5000);
  CHECK(inForce(r.m).utility == 0 && volumeTagShown(screenOf(r.m)) == (scale ? PHASE_TAG_WEIGHT : PHASE_TAG_NONE));
  r.basket = FORGOTTEN;
  r.push(); r.wait(2000);
  CHECK(r.runs() && noStep(r.m.snapshot()));
  printf("steps%s: ok\n", scale ? " with the scale" : "");
}

// Every other end goes back to "0/5" and 90 s at once. No water: the programme is stopped, not paused; the drop blinks until a push
static void stepsAfterAnEnd() {
  for (int phase = 0; phase < 2; phase++) {   // the button, in a pressure and in a pause
    Machine r;
    r.chooseClean();
    r.push();
    r.wait(20000 + phase * 10000 + 5000);   // (the third phase, then the fourth: the second pressure and its pause)
    CHECK(stepsOnScreen(r, 2, phase ? PHASE_TAG_STEPS_WAIT : PHASE_TAG_STEPS_PUMP));
    r.push();
    r.wait(100);
    CHECK(!r.runs() && restOnScreen(r));
    r.push();
    r.wait(100);
    CHECK(stepsOnScreen(r, 1, PHASE_TAG_STEPS_PUMP));
  }
  {
    Machine r;
    r.chooseClean();
    r.push();
    r.wait(25000);
    r.water = false;
    r.toItsEnd();
    r.wait(100);
    CHECK(r.m.snapshot().noWaterError && !r.runs() && restOnScreen(r) && dropBlinking(screenOf(r.m)));
    r.water = true;
    r.push();   // clears the error only
    r.wait(100);
    CHECK(!r.m.snapshot().noWaterError && !r.runs() && restOnScreen(r) && !dropBlinking(screenOf(r.m)));
    r.push();
    r.wait(100);
    CHECK(stepsOnScreen(r, 1, PHASE_TAG_STEPS_PUMP));
  }
  {   // the basket forgotten
    Machine r;
    r.chooseClean();
    r.basket = FORGOTTEN;
    r.push();
    r.pass();
    r.toItsEnd();
    r.wait(100);
    CHECK(r.m.snapshot().basketMissing && restOnScreen(r));
  }
  {   // the standby gives the coffee back
    Machine r;
    r.chooseClean();
    mutableInForce(r.m).standbyMinutes = 1;
    r.wait(62000);
    wake(r.m);
    r.wait(100);
    CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_NONE && volumeShown(screenOf(r.m)) == inForce(r.m).volume);
  }
  printf("steps after an end: ok\n");
}

int main() {
  SPI.hook = answer;   // a probe that reads: no coffee starts without it
  arcOfEachPhase();
  steps(false);
  steps(true);
  stepsAfterAnEnd();
  inTheMenu();
  cycles();
  nothingKept();
  stopped();
  safeties();
  coffeeComesBack();
  settingsAndConsole();
  flushOnly();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
