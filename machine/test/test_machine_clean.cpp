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
    pressureWindows(m, bar, 1);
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
  CHECK(has("dur(90,1,0,1)"));   // 90 s in large digits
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
  float highest = 0.0f, arc = -1.0f;
  bool arcBack = false;
  for (int step = 0; step < 2 * CYCLES - 1; step++) {
    while (t - start < step * 10000UL + 5000UL) {
      r.pass();
      highest = max(highest, r.m.snapshot().bar);
      arcBack = arcBack || r.m.snapshot().phaseProgress < arc;
      arc = r.m.snapshot().phaseProgress;
    }
    const bool pressurise = step % 2 == 0;
    CHECK(r.runs() && pins[PIN_VALVE_RELAY] == pressurise && (extractionOf(r.m).pumpLevel() > 0 || !PUMPON));
    if (!pressurise) CHECK(!PUMPON);
    CHECK(pumpRegulated(r.m) == pressurise && extractionOf(r.m).phaseIndex() == step);
    // the time left and the arc are those of the whole programme
    CHECK(abs((int)r.m.snapshot().phaseSecondsLeft - (85 - 10 * step)) <= 1);
    CHECK(fabsf(r.m.snapshot().phaseProgress - (step * 10 + 5) / 90.0f) < 0.01f);
  }
  r.toItsEnd();
  CHECK(!arcBack && highest > UTILITY_PRESSURE_BAR && highest < 10.0f);
  CHECK(labs((long)(t - start) - 90000L) < 100 && !PUMPON && pins[PIN_VALVE_RELAY] == 0);
  CHECK(extractionOf(r.m).endReason() == END_TIMER && !r.m.snapshot().noWaterError && !r.m.snapshot().basketMissing);

  // No result: the time of the programme is back at once, ready for the clear water, and no graph was drawn
  r.wait(100);
  CHECK(!resultShown(r.m) && (has("dur(90,1,0,0)") || has("dur(90,1,0,1)")));
  for (const std::string &call : calls) CHECK(call.compare(0, 5, "graph") != 0 && call.compare(0, 4, "live") != 0);
  printf("cycles: ok\n");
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

// The settings are those of the coffee: the settings mode has only what is common, the console lists the coffee and says that the utility is chosen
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

  std::string names;
  toggleSettings(r.m);
  for (int i = 0; i < 4; i++) { names += std::string(editor(r.m).activeName()) + " "; navigate(r.m, 1); }
  CHECK(names == "warm flush temp warm ");
  toggleSettings(r.m);
  r.wait(100);

  Serial.out.clear();
  Serial.in = "g start\n";
  r.pass();
  SAYS_LINE(said(), "OK Clean, 90 s left\n");
  r.wait(2000);
  Serial.out.clear();
  Serial.in = "g start\n";
  r.pass();
  SAYS_LINE(said(), "ERR busy: Clean, 88 s left\n");

  // the flush and the warm up are as ever once it is over
  r.push();
  r.pass();
  pushSelect(r.m, PUSH_SHORT);
  r.pass();
  CHECK(r.m.snapshot().state == EXTRACTION_FLUSHING);
  r.toItsEnd();
  CHECK(!r.m.snapshot().noWaterError);
  printf("settings and console: ok\n");
}

int main() {
  inTheMenu();
  cycles();
  nothingKept();
  stopped();
  safeties();
  coffeeComesBack();
  settingsAndConsole();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
