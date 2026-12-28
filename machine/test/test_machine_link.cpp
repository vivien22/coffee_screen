// The machine that holds the scale itself (the ESP32): CoffeeMachine with a MachineLink instead of the lines "w", "a" and TARE of the console. The same
// coffee as with those lines, a tare asked before anything else, a scale that dies or never comes, and when the link may write in the flash.
#include "MachineRig.h"
#include "src/hw/platform/Contacts.h"   // (stubMachineOff)

// The outside of the board, as the main loop sees it: what a real one says at once, without waiting
struct FakeLink : MachineLink {
  int begins = 0, tares = 0, samples = 0, ends = 0, drops = 0, journals = 0;
  int blocksAtTare = -1; bool pumpAtTare = false;
  bool batteryNew = false; uint8_t battery = 0;
  bool weightNew = false; float weight = 0.0f;
  bool quiet = false; int closedLate = 0;   // the pump on, or a sample taken, with the flash still allowed

  void begin() override { begins++; }
  bool takeBattery(uint8_t &percent) override { if (!batteryNew) return false; batteryNew = false; percent = battery; return true; }
  bool takeWeight(float &grams) override { if (!weightNew) return false; weightNew = false; grams = weight; return true; }
  void machineIs(bool flashQuiet) override { quiet = flashQuiet; if (PUMPON && flashQuiet) closedLate++; }
  void tareScale(bool) override { tares++; blocksAtTare = EEPROM.blockOps; pumpAtTare = PUMPON; }
  void sample(const LiveSample &) override { samples++; if (quiet) closedLate++; }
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

int main() {
  theSameCoffee();
  tareInTheStart();
  withoutTheScale();
  battery();
  whenItMayWrite();
  printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
  return fails != 0;
}
