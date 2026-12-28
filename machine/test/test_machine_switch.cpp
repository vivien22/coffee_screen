// The ON/OFF switch of the machine on a board that stays powered (the ESP32): MachineSwitch alone, then the whole machine: what stops, what stays
// refused while it is off, what is written before the restart, a start with the switch open.
#include "MachineRig.h"
#include "src/core/control/MachineSwitch.h"
#include "src/hw/platform/Contacts.h"

extern int stubRestarts;
#define VALVEON (pins[PIN_VALVE_RELAY] == 1)

static void bounces() {
  MachineSwitch s;
  s.begin(false);
  uint32_t now = 0xFFFFFFC0u;   // (millis() wraps in the middle)
  for (int i = 0; i < 50; i++) { now += 10; CHECK(!s.update(i % 5 != 0, now)); }   // never held long enough
  CHECK(!s.update(false, now));
  CHECK(!s.update(true, now) && !s.update(true, now + MACHINE_SWITCH_HOLD_MS - 1) && s.update(true, now + MACHINE_SWITCH_HOLD_MS));
  now += 1000;
  CHECK(s.update(false, now) && s.update(false, now + MACHINE_SWITCH_HOLD_MS - 1) && !s.update(false, now + MACHINE_SWITCH_HOLD_MS));
  s.begin(true);
  CHECK(s.off());
  printf("bounces: ok\n");
}

struct Rig {
  CoffeeMachine m;

  int mostWrites = 0;   // block operations of one pass, the machine off

  explicit Rig(bool off = false) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    SAVE(store, preinfusion, 0);
    SAVE(store, preinfusionWait, 0);
    SAVE(store, volume, 40);
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(40.0);
    Serial.in.clear();
    Serial.room = 1 << 20;
    stubMachineOff = off;
    stubRestarts = 0;
    EEPROM.refuses = false;
    t = 1000;
    m.begin();
    wait(500);
  }
  void pass() {
    const bool runs = PUMPON;
    if (runs) flowOf(m).in += 0.05f;
    flowOf(m).rate = runs ? 300 : 0;
    const int before = EEPROM.blockOps;
    step(m, 10);
    if (m.snapshot().machineOff && EEPROM.blockOps - before > mostWrites) mostWrites = EEPROM.blockOps - before;
  }
  void pressurePass(float bar) { const int before = EEPROM.blockOps; pressureWindows(m, bar, 1); CHECK(EEPROM.blockOps - before <= 1); }
  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 10; i++) pass(); }
  std::string now(const std::string &line) {
    Serial.out.clear();
    Serial.in = line + "\n";
    pass();
    const std::string text = said();
    Serial.out.clear();
    return text;
  }
  int level() { return backlightOf(screenOf(m)).level(); }
  void turnOff() { stubMachineOff = true; wait(MACHINE_SWITCH_HOLD_MS + 20); }
  void turnOn() { stubMachineOff = false; wait(MACHINE_SWITCH_HOLD_MS + 20); }
  // The machine switched on again, until the pass of the restart. Returns how long it took, from the switch
  unsigned long restart() {
    stubMachineOff = false;
    const unsigned long from = t;
    while (stubRestarts == 0 && t - from < 30000) pass();
    CHECK(stubRestarts == 1 && !PUMPON && !HEATERON && mostWrites <= 1);
    return t - from;
  }
  bool heats() { bool on = false; for (int i = 0; i < 1000; i++) { pass(); on = on || HEATERON; } return on; }
  bool isOff() { const MachineSnapshot &s = m.snapshot(); return !PUMPON && !VALVEON && !HEATERON && s.machineOff && s.standby && s.screenOff && !s.steaming && !s.cooldown && !s.active; }
};

// Whatever runs stops, nothing starts again, and nothing heats
static void everythingStops() {
  for (const char *line : {"g start", "g flush", "g warm", "g steam 1", "o 1", ""}) {
    Rig r;
    CHECK(r.heats());
    if (*line) r.now(line);
    r.wait(2000);
    r.turnOff();
    CHECK(r.isOff());
    r.wait(10000);
    for (const char *again : {"g start", "g flush", "g warm", "g push", "g long", "g turn 2", "g steam 1", "c opv"}) {
      const std::string text = r.now(again);
      CHECK(text.find("ERR") == 0 || text.find("CAL") == 0);
      r.wait(100);
      CHECK(r.isOff());
    }
    CHECK(r.now("g stop").find("OK nothing to stop: switched off") == 0);
    CHECK(r.now("o 1").find("VALVE refused") == 0);
    // by hand
    for (int pin : {PIN_START_BUTTON, PIN_SELECT_BUTTON, PIN_STEAM_SWITCH}) {
      pins[pin] = 0; r.wait(300);
      CHECK(r.isOff());
      pins[pin] = 1; r.wait(300);
      CHECK(r.isOff());
    }
    CHECK(!r.heats() && r.isOff());
    CHECK(stubRestarts == 0);
    CHECK(r.restart() < 1000);
  }
  printf("everything stops: ok\n");
}

// The steaming mode forgotten, or left, would run the pump for its cooldown
static void steamingHasNoCooldown() {
  Rig r;
  r.now("g steam 1");
  r.wait(500);
  CHECK(r.m.snapshot().steaming);
  probeAt(140.0);
  r.wait(1000);
  r.turnOff();
  pins[PIN_STEAM_SWITCH] = 1;
  mutableInForce(r.m).steamTimeoutMinutes = 1;
  for (int i = 0; i < 7000; i++) { r.pass(); CHECK(!PUMPON); }
  CHECK(r.isOff());
  // ...and a cooldown that runs is stopped
  Rig c;
  c.now("g steam 1"); c.wait(500); probeAt(140.0); c.wait(1000); c.now("g steam 0"); c.wait(300);
  CHECK(c.m.snapshot().cooldown);
  c.turnOff();
  CHECK(c.isOff());
  printf("steaming: ok\n");
}

// A coffee cut by the switch, which comes back at once: its last drops are waited for, then its line and the settings are written
static void writtenBeforeTheRestart() {
  Rig r;
  r.now("g start");
  r.wait(5000);
  mutableInForce(r.m).flush = 9;
  controlOf(r.m).settingsValidated(inForce(r.m));
  r.turnOff();
  CHECK(r.m.snapshot().settlePending);
  r.turnOn();
  CHECK(stubRestarts == 0);
  r.restart();
  CHECK(!r.m.snapshot().settlePending);
  Journal journal; JournalEntry e;
  CHECK(journal.read(0, e) && e.reason == END_USER);
  CHECK(SettingsStore().load().flush == 9);

  // off again before the restart: it stays off
  Rig a;
  a.now("g start"); a.wait(5000); a.turnOff(); a.turnOn(); a.turnOff(); a.wait(20000);
  CHECK(stubRestarts == 0 && a.isOff());
  printf("written before the restart: ok\n");
}

// A value being set when the machine is switched off is validated, as by every exit of the settings mode, and written though it is switched on
// again long before SETTINGS_SAVE_DELAY_MS
static void editInProgress() {
  for (bool editing : {true, false}) {
    Rig r;
    r.now("g long");
    r.wait(300);
    r.now("g flush");   // (the select button: the edit of the volume starts)
    r.wait(300);
    r.now("g turn 2");
    r.wait(100);
    if (!editing) r.now("g flush");   // validated, in the navigation
    CHECK(uiOf(r.m).state().settingsMode && uiOf(r.m).state().editing == editing);
    const int asked = settings(r.m).volume;
    CHECK(asked != 40 && SettingsStore().load().volume == 40 && (inForce(r.m).volume == asked) == !editing);
    r.turnOff();
    CHECK(r.isOff() && !uiOf(r.m).state().settingsMode && inForce(r.m).volume == asked);
    CHECK(SettingsStore().load().volume == 40);
    CHECK(r.restart() < 1000);
    CHECK(SettingsStore().load().volume == asked);
  }
  printf("edit in progress: ok\n");
}

// The control refuses by itself what the interface no longer asks with the machine off
static void refusedByTheControl() {
  Rig r;
  r.turnOff();
  MachineControl &control = controlOf(r.m);
  const std::function<void()> asks[] = {
    [&] { control.startPushed(); }, [&] { control.selectPushed(false); }, [&] { control.selectPushed(true); },
    [&] { control.steamSwitched(true); }, [&] { control.wake(); }, [&] { control.openValve(true); }
  };
  for (const auto &ask : asks) {
    ask();
    CHECK(!PUMPON && !VALVEON && !extractionOf(r.m).isActive());
    for (int i = 0; i < 100; i++) { r.pass(); CHECK(r.isOff()); }
  }
  printf("refused by the control: ok\n");
}

// What runs in other ways than a coffee stops too, and nothing goes on once the switch is back
static void otherRuns() {
  // a calibration of the pressure
  Rig c;
  for (int i = 0; i < 20; i++) c.pressurePass(0.0f);
  c.now("c opv 3 save");
  CHECK(PUMPON && calibrationOf(c.m).active());
  for (int i = 0; i < 25; i++) c.pressurePass(5.0f);
  CHECK(PUMPON);
  stubMachineOff = true;
  for (int i = 0; i < 10; i++) c.pressurePass(5.0f);
  CHECK(c.isOff() && !calibrationOf(c.m).active());
  c.wait(20000);
  CHECK(c.isOff() && c.restart() < 1000);

  // a coffee that waits for water
  Rig p;
  p.now("g start");
  p.wait(2000);
  for (int i = 0; i < 1000 && !extractionOf(p.m).paused(); i++) { flowOf(p.m).rate = 0; step(p.m, 10); }
  CHECK(extractionOf(p.m).paused());
  p.turnOff();
  CHECK(p.isOff() && !extractionOf(p.m).paused() && !extractionOf(p.m).isActive());
  p.wait(20000);
  CHECK(p.isOff() && p.restart() < 1000);
  Journal journal; JournalEntry e;
  CHECK(journal.read(0, e));

  // "Clean", in a cycle and between two; the coffee profile is back after it
  for (int passes : {100, 600}) {
    Rig u;
    for (int i = 0; i < 20; i++) u.pressurePass(0.0f);
    turnActive(u.m, 1);
    while (!settings(u.m).utility) turnActive(u.m, 1);
    for (int i = 0; i < 250; i++) u.pressurePass(0.0f);
    u.now("g start");
    CHECK(u.m.snapshot().active && u.m.snapshot().utility);
    float bar = 0.0f;
    for (int i = 0; i < passes; i++) {
      if (PUMPON) { flowOf(u.m).in += bar < 9.0f ? 0.06f : 0.0f; bar = bar < 9.0f ? bar + 0.15f : bar; } else bar = 0.0f;
      flowOf(u.m).rate = PUMPON && bar < 9.0f ? 180 : 0;
      u.pressurePass(bar);
    }
    CHECK(u.m.snapshot().active);
    stubMachineOff = true;
    for (int i = 0; i < 10; i++) u.pressurePass(0.0f);
    CHECK(u.isOff() && !settings(u.m).utility);
    u.wait(20000);
    CHECK(u.isOff() && u.restart() < 1000);
  }
  printf("other runs: ok\n");
}

// The expander lost with the switch open: the position of the switch is only the last one read, the console says what is wrong
static void offAndLost() {
  Rig r;
  for (int i = 0; i < 20; i++) r.pressurePass(0.0f);
  r.turnOff();
  CHECK(r.now("g start") == "ERR the machine is switched off\n" && r.now("c opv") == "ERR the machine is switched off\n");
  stubContactsLost = true;
  r.pass();
  CHECK(r.now("g start") == "ERR the buttons do not answer\n" && r.now("c opv") == "ERR the buttons do not answer\n");
  CHECK(r.now("g stop") == "OK nothing to stop: the buttons do not answer\n");
  CHECK(r.isOff());
  stubContactsLost = false;
  printf("off and lost: ok\n");
}

// Each thing that can wait, alone then all together, is in the flash when the board restarts, one block operation per pass. The flash refuses
// everything until the switch is back, so that nothing is written before.
static void nothingIsLost() {
  enum { SETTINGS = 1, LINE = 2, LEARNED = 4, SCALE_DELAY = 8, OPV = 16, BOOT = 32, ALL = 63 };
  for (int what : {0, (int)SETTINGS, (int)LINE, (int)LEARNED, (int)SCALE_DELAY, (int)OPV, (int)BOOT, (int)ALL}) {
    Rig r;
    if (!(what & BOOT)) CHECK(bootLogWrite());
    r.turnOff();
    EEPROM.refuses = true;
    if (what & LINE) {
      journalOf(r.m).start(t, 90);
      for (int i = 0; i < 1000; i++) journalOf(r.m).record(t + i * 10, true, i * 0.05f, i * 0.04f, nullptr, nullptr, 50, nullptr, nullptr, 0);
      JournalEntry line = {};
      line.reason = END_TARGET;
      line.cupTenths = 123;
      journalOf(r.m).capture(line);
    }
    if (what & LEARNED) { cupOf(r.m).setStopDelaySeconds(0.77f); setStopDelayPending(r.m); }
    if (what & SCALE_DELAY) { cupOf(r.m).setScaleStopDelaySeconds(1.11f); setScaleStopDelayPending(r.m); }
    stubMachineOff = false;
    r.wait(MACHINE_SWITCH_HOLD_MS);   // (the drain begins in the next pass)
    CHECK(!r.m.snapshot().active && stubRestarts == 0);
    // these last: the settings would only wait, and a pressure of the OPV that is refused is not asked again
    if (what & SETTINGS) { mutableInForce(r.m).flush = 9; storageOf(r.m).saveSettings(); }
    if (what & OPV) storageOf(r.m).saveOpvPressure(8.75f);
    EEPROM.refuses = false;
    const SettingsStore store;
    CHECK(!(what & SETTINGS) || SettingsStore().load().flush != 9);
    CHECK(journalOf(r.m).writePending() == !!(what & LINE) && learningOf(r.m).writePending() == !!(what & (LEARNED | SCALE_DELAY)));
    CHECK(bootLogPending() == !!(what & BOOT) && store.loadOpvPressure() != 8.75f);
    const int ops = EEPROM.blockOps;

    CHECK(r.restart() < MACHINE_RESTART_WAIT_MS);

    CHECK((EEPROM.blockOps > ops) == (what != 0));
    CHECK(!(what & SETTINGS) || SettingsStore().load().flush == 9);
    if (what & LINE) {
      Journal journal; JournalEntry e;
      uint8_t samples[CURVE_BYTES];
      uint16_t count = 0;
      CHECK(journal.read(0, e) && e.cupTenths == 123 && journal.readCurve(e.sequence, samples, count) && count > 5);
    }
    CHECK(!(what & LEARNED) || store.loadProfileStopDelay(settings(r.m).profile) == 0.77f);
    CHECK(!(what & SCALE_DELAY) || store.loadScaleStopDelay() == 1.11f);
    CHECK(!(what & OPV) || store.loadOpvPressure() == 8.75f);
    CHECK(!bootLogPending());
  }
  printf("nothing is lost: ok\n");
}

// A flash that takes nothing does not keep the machine dark; switched off again meanwhile, it stays off and the writes go on
static void flashThatFails() {
  Rig r;
  r.turnOff();
  EEPROM.refuses = true;
  mutableInForce(r.m).flush = 9;
  storageOf(r.m).saveSettings();
  const unsigned long took = r.restart();
  CHECK(took >= MACHINE_RESTART_WAIT_MS && took <= MACHINE_RESTART_WAIT_MS + MACHINE_SWITCH_HOLD_MS + 50);
  CHECK(SettingsStore().load().flush != 9);

  Rig a;
  a.turnOff();
  EEPROM.refuses = true;
  mutableInForce(a.m).flush = 9;
  storageOf(a.m).saveSettings();
  a.turnOn();
  a.wait(MACHINE_RESTART_WAIT_MS - 1000);
  a.turnOff();
  a.wait(MACHINE_RESTART_WAIT_MS);
  CHECK(stubRestarts == 0 && a.isOff());
  CHECK(a.restart() >= MACHINE_RESTART_WAIT_MS);   // (counted again from the start)

  Rig b;
  b.turnOff();
  EEPROM.refuses = true;
  mutableInForce(b.m).flush = 9;
  storageOf(b.m).saveSettings();
  b.turnOn();
  b.turnOff();
  EEPROM.refuses = false;
  CHECK(SettingsStore().load().flush != 9);
  b.wait(MACHINE_RESTART_WAIT_MS + 5000);
  CHECK(stubRestarts == 0 && b.isOff() && b.mostWrites == 1 && SettingsStore().load().flush == 9);
  printf("flash that fails: ok\n");
}

// The expander lost is not a switch that moves; a short spike neither
static void notAnOff() {
  Rig r;
  r.now("g start"); r.wait(2000);
  stubMachineOff = true; r.wait(MACHINE_SWITCH_HOLD_MS - 20); stubMachineOff = false; r.wait(500);
  CHECK(PUMPON && !r.m.snapshot().machineOff && stubRestarts == 0);
  stubContactsLost = true; r.wait(1000); stubContactsLost = false; r.wait(1000);
  CHECK(!r.m.snapshot().machineOff && stubRestarts == 0);
  printf("not an off: ok\n");
}

// The mains comes with the switch open: nothing is lit
static void startsOff() {
  calls.clear();
  Rig r(true);
  CHECK(std::find(calls.begin(), calls.end(), "welcome(0,0,0,0)") == calls.end());
  CHECK(r.isOff());
  CHECK(r.level() == 0);
  CHECK(!r.heats() && r.isOff() && r.level() == 0);
  r.restart();
  Rig on;
  CHECK(std::find(calls.begin(), calls.end(), "welcome(0,0,0,0)") != calls.end());
  on.wait(2000);
  CHECK(!on.m.snapshot().machineOff && on.level() == 255);
  on.turnOff(); on.wait(3000);
  CHECK(on.level() == 0);
  printf("starts off: ok\n");
}

int main() {
  SPI.hook = answer;
  bounces(); everythingStops(); steamingHasNoCooldown(); writtenBeforeTheRestart(); editInProgress(); refusedByTheControl(); otherRuns(); offAndLost(); nothingIsLost(); flashThatFails(); notAnOff(); startsOff();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
