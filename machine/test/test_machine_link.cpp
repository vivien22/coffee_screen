// The machine that holds the scale itself (the ESP32): CoffeeMachine with a MachineLink instead of the lines "w", "a" and TARE of the console. The same
// coffee as with those lines, a tare asked before anything else, a scale that dies or never comes, when the link may write in the flash, the console
// lines that come by the network, and the restart it asks.
#include "MachineRig.h"
#include "src/console/LateLine.h"
#include "src/link/LineMailbox.h"
#include "src/link/MachineWord.h"
#include "src/hw/platform/Contacts.h"   // (stubMachineOff)

// The outside of the board, as the main loop sees it: what a real one says at once, without waiting
struct FakeLink : MachineLink {
  int begins = 0, tares = 0, samples = 0, ends = 0, drops = 0, journals = 0;
  int blocksAtTare = -1; bool pumpAtTare = false;
  bool batteryNew = false; uint8_t battery = 0;
  bool weightNew = false; float weight = 0.0f;
  LineMailbox lines;
  MachineNow last = {};
  bool restart = false;
  bool quiet = false; int closedLate = 0;   // the pump on, or a sample taken, with the flash still allowed

  void begin() override { begins++; }
  bool takeBattery(uint8_t &percent) override { if (!batteryNew) return false; batteryNew = false; percent = battery; return true; }
  bool takeWeight(float &grams) override { if (!weightNew) return false; weightNew = false; grams = weight; return true; }
  void machineIs(const MachineNow &now) override { last = now; quiet = now.flashQuiet; if (PUMPON && quiet) closedLate++; }
  int read(bool lineMayStart) override { return lines.read(lineMayStart); }
  bool restartAsked() const override { return restart; }
  void tareScale(bool) override { tares++; blocksAtTare = EEPROM.blockOps; pumpAtTare = PUMPON; }
  void sample(const LiveSample &) override { samples++; if (quiet) closedLate++; }
  bool boilerStep(const BoilerStep &) override { return false; }
  void samplesOver(bool kept, uint8_t, bool) override { (kept ? ends : drops)++; }
  void journalChanged() override { journals++; }
};

struct Rig {
  FakeLink link;
  CoffeeMachine m;
  bool byConsole;      // the same scale by the lines of the console, for the comparison
  bool scale = true;   // it sends its weights
  float cup = 0.0f;

  explicit Rig(bool byConsole = false) : m(byConsole ? nullptr : &link), byConsole(byConsole) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    { SettingsStore st; st.load(); SAVE(st, preinfusion, 0); SAVE(st, preinfusionWait, 0); SAVE(st, volume, 20); }
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    Serial.in.clear(); Serial.out.clear(); Serial.room = 1 << 20;
    stubMachineOff = false;
    t = 1000;
    m.begin();
    wait(15000);
  }
  void pass() {
    t += 10;
    if (scale && t % 100 == 0) {
      if (byConsole) { char s[24]; snprintf(s, sizeof s, "w %.1f\n", cup); Serial.in += s; }
      else { link.weight = roundf(cup * 10.0f) / 10.0f; link.weightNew = true; }
    }
    flowOf(m).rate = PUMPON ? 300 : 0;
    if (PUMPON) { flowOf(m).in += 0.05f; cup += 0.04f; }
    m.update();
  }
  void wait(int ms) { for (int i = 0; i < ms / 10; i++) pass(); }
  void start() { cup = 0.0f; wait(300); pressStart(m); }
  int tenthsToTheStop() { const unsigned long from = t; while (PUMPON && t - from < 60000) pass(); return (int)((t - from) / 100); }
};

// The weight stops the coffee, at the same moment as with the console, and the console says nothing of it
static void theSameCoffee() {
  Rig console(true);
  console.start();
  const int byConsole = console.tenthsToTheStop();
  Rig r;
  CHECK(r.link.begins == 1 && r.m.snapshot().scaleReady);
  Serial.out.clear();
  r.start();
  CHECK(PUMPON);
  const int byLink = r.tenthsToTheStop();
  CHECK(r.m.snapshot().weighed && r.m.snapshot().endedOnTarget && byLink == byConsole && byLink < 100);
  r.wait(10000);
  CHECK(r.link.samples > 5 && r.link.ends == 1 && r.link.drops == 0 && r.link.journals >= 1);
  CHECK(Serial.out.empty());
  printf("same coffee: %d.%d s by the console, %d.%d s by the link: ok\n", byConsole / 10, byConsole % 10, byLink / 10, byLink % 10);
}

// A cup on the scale: the tare is asked in the push, before the writes and the pump, and the pump waits for nothing
static void tareInTheStart() {
  Rig r;
  r.cup = 150.0f; r.wait(300);
  setDraft(r.m, &Settings::volume, 25);   // (a block to write)
  EEPROM.blockOps = 0;
  const unsigned long pushedAt = t;
  pressStart(r.m);
  CHECK(PUMPON && t == pushedAt && r.link.tares == 1 && r.link.blocksAtTare == 0 && !r.link.pumpAtTare && EEPROM.blockOps > 0);
  // the scale never answers it: the coffee is weighed from the 150 g
  const int tenths = r.tenthsToTheStop();
  CHECK(r.m.snapshot().weighed && r.m.snapshot().endedOnTarget && tenths < 100);
  // a light cup: no tare
  Rig light;
  light.start();
  CHECK(PUMPON && light.link.tares == 0);
  printf("tare: ok\n");
}

// No scale, or one that dies in the middle: the coffee goes on by the flow sensors
static void withoutTheScale() {
  Rig r;
  r.scale = false; r.wait(2000);
  CHECK(!r.m.snapshot().scaleReady);
  pressStart(r.m);
  CHECK(PUMPON && r.link.tares == 0);
  r.wait(3000);
  CHECK(PUMPON && !r.m.snapshot().weighed);

  Rig dies(true), linkDies;
  for (Rig *one : {&dies, &linkDies}) {
    probeAt(93.0);
    one->start(); one->wait(2000);
    CHECK(PUMPON && one->m.snapshot().weighed);
    one->scale = false; one->wait(3000);
    CHECK(PUMPON);
    pressStart(one->m); one->wait(100);
    CHECK(!PUMPON);
  }
  CHECK(dies.m.snapshot().weighed == linkDies.m.snapshot().weighed && dies.m.snapshot().volumeTenths == linkDies.m.snapshot().volumeTenths);
  printf("without the scale: ok\n");
}

static void battery() {
  Rig r;
  const uint8_t before = r.m.snapshot().scaleBatteryLines;
  r.link.battery = 64; r.link.batteryNew = true;
  r.pass();
  CHECK(r.m.snapshot().scaleBatteryKnown && r.m.snapshot().scaleBattery == 64 && r.m.snapshot().scaleBatteryLines == (uint8_t)(before + 1));
  printf("battery: ok\n");
}

// The link may write in the flash at rest only: never in a pass that ends with the pump on, whatever started it
static void whenItMayWrite() {
  for (const char *line : {"g start", "g flush", "g warm"}) {
    Rig r;
    CHECK(r.link.quiet);
    Serial.in = std::string(line) + "\n";
    r.pass();
    CHECK(PUMPON && !r.link.quiet);
    r.wait(1000);
    CHECK(!r.link.quiet && r.link.closedLate == 0);
    Serial.in = "g stop\n";
    r.wait(500);
    CHECK(!PUMPON && r.link.quiet);
    stubMachineOff = true;   // switched off: the network goes on, and may write
    r.wait(1000);
    CHECK(r.link.quiet && !PUMPON);
    stubMachineOff = false;
  }
  printf("flash: ok\n");
}

// A line of the network is a line of the console: same answer, same refusals; never in the middle of one typed on the USB port
static void linesOfTheNetwork() {
  Rig r;
  const auto ask = [&](const char *line) { Serial.out.clear(); CHECK(r.link.lines.post(line)); r.pass(); return said(); };
  CHECK(ask("s temp 94").find("OK temp 94") != std::string::npos && inForce(r.m).temperature == 94);
  char heat[32];
  MachineWord word;   // what the web server answers to h without asking the console: the same text
  word.set(r.link.last); word.heat(heat, sizeof(heat));
  CHECK(ask("h") == std::string(heat) + "\n" && atoi(heat + 5) > 50);
  CHECK(ask("v").find("VERSION ") == 0);
  CHECK(ask("g start").find("OK") == 0 && PUMPON);
  CHECK(ask("s temp 95").find("ERR") == 0 && inForce(r.m).temperature == 94);   // refused while a coffee runs
  CHECK(ask("g stop").find("OK") == 0 && !PUMPON);
  r.wait(8000);
  // given up by its sender: nothing starts later
  CHECK(r.link.lines.post("g start") && r.link.lines.cancel());
  r.wait(500);
  CHECK(!PUMPON);
  // one half typed on the USB port: it goes first, whole
  Serial.in = "s te"; r.pass();
  Serial.out.clear();
  CHECK(r.link.lines.post("h"));
  r.wait(1000);
  CHECK(said().empty() && !r.link.lines.taken());
  Serial.in = "mp 92\n"; r.wait(50);
  CHECK(inForce(r.m).temperature == 92 && said().find("OK temp 92") == 0 && said().find("HEAT") != std::string::npos);
  // ...or never ends: dropped after 5 s
  Serial.in = "s temp 9"; r.pass();
  CHECK(r.link.lines.post("h"));
  r.wait(4900);
  CHECK(!r.link.lines.taken());
  r.wait(200);
  CHECK(r.link.lines.taken() && inForce(r.m).temperature == 92);
  Serial.in = "5\nh\n"; Serial.out.clear(); r.wait(50);   // (its tail is not a value)
  CHECK(inForce(r.m).temperature == 92 && said().find("HEAT") == 0);
  // switched off: the network still answers, and starts nothing
  stubMachineOff = true; r.wait(1000);
  CHECK(r.link.last.machineOff);
  for (const char *line : {"g start", "g flush", "g steam 1"}) { CHECK(ask(line).find("ERR") == 0); r.wait(300); CHECK(!PUMPON && !HEATERON); }
  CHECK(ask("h").find("HEAT ") == 0);
  stubMachineOff = false;
  printf("lines: ok\n");
}

extern int stubRestarts;
// A restart asked by the link: at rest only, everything written, and put off by whatever is done meanwhile
static void restart() {
  stubRestarts = 0;
  Rig r;
  r.start(); r.wait(500);
  r.link.restart = true;
  r.wait(3000);
  CHECK(PUMPON && stubRestarts == 0);
  r.tenthsToTheStop();
  r.wait(RESTART_IDLE_MS - 1000);
  CHECK(stubRestarts == 0);
  setDraft(r.m, &Settings::volume, 27); saveDraft(r.m);
  pressStart(r.m);   // a second coffee
  r.wait(2000);
  CHECK(PUMPON && stubRestarts == 0);
  pressStart(r.m);
  for (int i = 0; i < 6000 && stubRestarts == 0; i++) r.pass();
  CHECK(stubRestarts == 1 && !PUMPON);
  CHECK(!journalOf(r.m).writePending() && !journalOf(r.m).curvePending());
  { SettingsStore st; CHECK(st.load().volume == 27); }

  for (const char *line : {"g steam 1", "o 1"}) {   // the steam, the valve held by hand
    stubRestarts = 0;
    Rig s;
    Serial.in = std::string(line) + "\n"; s.wait(1000);
    s.link.restart = true;
    s.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts == 0);
  }
  // a flash that refuses its writes: they are asked again for a while, then the board restarts all the same
  stubRestarts = 0;
  Rig broken;
  broken.wait(RESTART_IDLE_MS);
  EEPROM.refuses = true;
  journalOf(broken.m).setLastCal(20); setStopDelayPending(broken.m);
  broken.link.restart = true;
  broken.wait(MACHINE_RESTART_WAIT_MS - 500);
  CHECK(stubRestarts == 0);
  broken.wait(1000);
  CHECK(stubRestarts > 0);
  EEPROM.refuses = false;
  // a fault that only a restart clears: it is not for the network to clear it
  {
    stubRestarts = 0;
    Rig over;
    pressureWindows(over.m, 12.3f, PRESSURE_MAX_WINDOWS + 1);
    CHECK(over.m.snapshot().pressureLocked);
    over.link.restart = true;
    over.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts == 0 && over.m.snapshot().pressureLocked);
  }
  // the probe, lost for a moment: the boiler would heat again; an extraction that ended without water: the drop that blinks must be seen
  {
    stubRestarts = 0;
    Rig cold;
    const uint16_t good = rtdRegister;
    rtdRegister |= 1; cold.wait(1000); rtdRegister = good; cold.wait(1000);
    CHECK(!probeOf(cold.m).isValid() && !cold.m.snapshot().pressureLocked);
    cold.link.restart = true;
    cold.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts == 0);
    Rig dry;
    extractionOf(dry.m).setNoWaterError();
    dry.link.restart = true;
    dry.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts == 0);
    pressStart(dry.m);   // seen
    dry.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts > 0);
  }
  // a transducer that never was good since the start: the restart hides nothing of it, and a new firmware may be the one that reads it
  {
    stubRestarts = 0;
    Rig blind;
    pressureWindows(blind.m, -1.5f, PRESSURE_FAULT_WINDOWS);   // (a ratio of 0)
    CHECK(blind.m.snapshot().pressureLost);
    blind.link.restart = true;
    blind.wait(2 * RESTART_IDLE_MS);
    CHECK(stubRestarts > 0);
  }
  // nobody for weeks: the time since the last action, signed, is negative from 24.8 days on. And the first action counts again
  for (int days : {20, 26, 45, 52}) {
    stubRestarts = 0;
    Rig left;
    t += days * 86400000UL;
    left.pass();
    CHECK(controlOf(left.m).profilesFree(t));
    modesOf(left.m).noteActivity(t);
    CHECK(!controlOf(left.m).profilesFree(t));
    left.wait(RESTART_IDLE_MS + 5000);
    t += days * 86400000UL;
    left.link.restart = true;
    left.wait(1000);
    CHECK(stubRestarts > 0);
  }
  // switched off
  stubRestarts = 0;
  Rig off;
  stubMachineOff = true; off.wait(1000);
  off.link.restart = true;
  off.wait(RESTART_IDLE_MS + 1000);
  CHECK(stubRestarts >= 1);
  stubMachineOff = false;
  printf("restart: ok\n");
}

// Every line that makes the real console start the pump or open the valve is one that the web server does not give late (console/LateLine.h)
static void lateLines() {
  int starts = 0;
  for (const char *line : {"g start", "G start", "g stop", "g flush", "g warm", "g defaults", "g push", "g long", "g turn 1", "g turn -1", "g steam 1", "g steam 0", "g",
                           "o 1", "o1", "O open", "o 0", "o0", "o close", "O  C", "c opv", "c flow", "C filter", "c zero", "c stop", "c", "j", "p", "v", "d", "l", "b", "e",
                           "h", "s", "s volume 30", "s flush 5", "w 12.5", "a 80", "t 1", "t g start", "to 1", "jg start", "hhg flush", "jo 1", "vc flow", "xg start", "start", "s g start", "w g start",
                           "a o 1", "g stop ", " g start", " g stop"}) {
    Rig r;
    pressureWindows(r.m, 0.0f, 5);
    Serial.in = std::string(line) + "\n";
    bool started = false;
    for (int i = 0; i < 300; i++) { r.pass(); started = started || PUMPON || pins[PIN_VALVE_RELAY] == 1; }
    if (started) { starts++; if (!lateLineMayStart(line)) printf("  %s\n", line); CHECK(lateLineMayStart(line)); }
  }
  CHECK(starts >= 10);
  // the pump after the steam: the cooldown
  CHECK(lateLineMayStart("g steam 0"));
  for (const char *line : {"g stop", "G stop", "c stop", "o 0", "o close", "s", "s volume 30", "j", "h", "v", "p", "w 12", "a 80", "t 1", "t g start"}) CHECK(!lateLineMayStart(line));
  printf("late lines: ok (%d start something)\n", starts);
}

int main() {
  SPI.hook = answer;   // the probe
  linesOfTheNetwork();
  lateLines();
  restart();
  theSameCoffee();
  tareInTheStart();
  withoutTheScale();
  battery();
  whenItMayWrite();
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
