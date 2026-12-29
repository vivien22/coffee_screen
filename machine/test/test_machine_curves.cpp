// The whole machine with the journal of the ESP32 (core/storage/JournalXiao.h over stubs/FakeFlash.h): the curve of a coffee is written once the pump is
// stopped, never before; a coffee that starts before that starts at once; the coffee recalled is drawn as it was at its end, and the command j has it.
#include "MachineRig.h"
#include "FakeFlash.h"
#include "src/core/storage/FlashXiao.cpp"   // (included: a new board empties its copy)

struct Rig {
  CoffeeMachine m;
  int writesWithPump = 0, waitedWithPump = 0;   // the passes with the pump on that wrote in the flash, and those with a curve that waited

  Rig() {
    fake = FakeFlash();
    loaded = false;
    { SettingsStore st; st.load(); SAVE(st, preinfusion, 0); SAVE(st, preinfusionWait, 0); SAVE(st, volume, 40); }
    curvePool() = CurvePool();
    journalTellLines();
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(20000);
  }
  void pass() {
    static int beat = 0;
    const float bar = PUMPON ? 5.0f + 3.0f * sinf(t * 0.001f) : 0.0f;
    const float ratio = PRESSURE_ZERO_RATIO + bar * PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR;
    stubPressureCount = ++beat % 2;
    stubPressureWindows[0].count = PRESSURE_WINDOW_SAMPLES;
    stubPressureWindows[0].sum = (uint32_t)(ratio * 16384.0f * PRESSURE_WINDOW_SAMPLES);
    flowOf(m).rate = PUMPON ? 300 : 0;
    if (PUMPON) flowOf(m).in += 0.04f;
    t += 10;
    const int before = fake.operations();
    const bool pumped = PUMPON;
    m.update();
    if (pumped && PUMPON && fake.operations() != before) writesWithPump++;
    waitedWithPump += PUMPON && journalOf(m).curvePending();
  }
  void wait(int ms) { for (int i = 0; i < ms / 10; i++) pass(); }
  // From the button to the end of the last drops
  void coffee() {
    pressStart(m);
    CHECK(PUMPON);   // at once, whatever waits to be written
    if (stubDate) stubDate += 40;   // (its date is the one of the push)
    const uint32_t from = t;
    while ((PUMPON || m.snapshot().settlePending || extractionOf(m).isActive()) && t - from < 130000) pass();
  }
};
static std::vector<uint8_t> tenthsOf(const PressureCurve &curve) { return curve.tenths ? std::vector<uint8_t>(curve.tenths, curve.tenths + curve.count) : std::vector<uint8_t>(); }

static uint32_t dateOf(const char *file) {
  uint32_t date = 1;
  if (fake.files[file].size() > 24) memcpy(&date, &fake.files[file][20], 4);
  return date;
}

extern int stubRestarts;

static bool lineInFile(uint8_t sequence) {
  JournalEntry line;
  const Bytes &file = fake.files["/journal.bin"];
  const Bytes zone(file.begin() + (file.size() > sizeof(FileHeader) ? sizeof(FileHeader) : 0), file.end());
  for (size_t at = 1; at + sizeof(line) <= zone.size(); at += sizeof(line)) {
    memcpy(&line, &zone[at], sizeof(line));
    if (line.reason > END_NONE && line.reason <= END_BUTTONS && line.sequence == sequence) return true;
  }
  return false;
}
static int lines() {
  JournalEntry line;
  int count = 0;
  while (count < JOURNAL_COUNT && Journal().read((uint8_t)count, line)) count++;
  return count;
}

// The web server uses LittleFS (hw/platform/xiao_s3/FileLock.h) through three coffees that follow each other: every push starts the pump in its pass, the loop does
// not touch the files, and the three lines and curves are written after them, once
static void coffeesWhileTheFilesAreInUse() {
  Rig r;
  CHECK(fileLock().tryTake());
  fake.withoutTurn = 0;
  for (int i = 0; i < 3; i++) {
    r.coffee();
    if (i == 1) r.wait(3000);   // (one of them has a moment of rest, not enough of a turn)
  }
  r.wait(5000);
  CHECK(fake.files.empty() && lines() == 3 && journalOf(r.m).curvePending() && r.writesWithPump == 0);
  // a restart asked by the network waits for what the journal still has to write
  stubRestarts = 0;
  controlOf(r.m).askRestart();
  fileLock().give();
  for (int i = 0; i < 6000 && stubRestarts == 0; i++) r.pass();
  CHECK(stubRestarts == 1 && !journalOf(r.m).curvePending() && fake.withoutTurn == 0 && !fileLock().taken());
  loaded = false;   // the board has restarted
  curvePool() = CurvePool();
  journalTellLines();
  static uint8_t samples[CURVE_BYTES];
  uint16_t count;
  CHECK(lines() == 3 && !flashLate());
  for (uint8_t i = 0; i < 3; i++) CHECK(lineInFile(i) && Journal().readCurve(i, samples, count) && count > 30);
}

// In use for an instant, at any moment: the line that waits is written before the pump when it can be, and a reading that finds the files in use is done later
static void filesInUseNowAndThen() {
  Rig r;
  r.coffee();
  CHECK(!lineInFile(0));
  fileLock().tryTake();
  r.coffee();                // the line of the first one could not be written before this pump
  CHECK(lines() == 1 && !lineInFile(0));
  fileLock().give();
  r.coffee();                // (normal again: both lines go before the pump)
  CHECK(lineInFile(0) && lineInFile(1) && lines() == 2);
  r.wait(12000);
  CHECK(lineInFile(2) && !journalOf(r.m).curvePending());

  // the journal asked by the page, and a coffee recalled, while the files are in use: neither has lost anything
  for (int s = 0; s < 60 && resultShown(r.m); s++) r.wait(1000);
  fileLock().tryTake();
  Serial.out.clear();
  Serial.in = "j\n";
  for (int step = 0; step < 4; step++) {
    encSet(step == 2 || step == 3, step == 0 || step == 3);
    r.wait(20);
  }
  r.wait(2000);
  CHECK(r.m.snapshot().pastCoffee.open && !r.m.snapshot().pastCoffee.ready && Serial.out.find("END") == std::string::npos);
  fileLock().give();
  r.wait(3000);
  CHECK(r.m.snapshot().pastCoffee.ready && r.m.snapshot().pastCoffee.number == 2);
  for (const char *curve : {"CURVE #0 ", "CURVE #1 ", "CURVE #2 "}) CHECK(Serial.out.find(curve) != std::string::npos);
}

int main() {
  SPI.hook = answer;   // the probe
  t = 1000;
  Rig r;
  r.coffee();
  const std::vector<uint8_t> first = tenthsOf(r.m.snapshot().pressureCurve);
  CHECK(first.size() > 30 && !fake.files.count("/curve_0.bin"));

  stubDate = 1798531200UL;   // the network comes: this coffee has a date, the first one has none
  // the next one, at once: the curve of the first is written after it, with its own
  r.coffee();
  const std::vector<uint8_t> second = tenthsOf(r.m.snapshot().pressureCurve);
  CHECK(second != first && r.writesWithPump == 0 && r.waitedWithPump > 1000);
  r.wait(12000);
  CHECK(fake.files.count("/curve_0.bin") && fake.files.count("/curve_1.bin") && !fake.files.count("/curve.tmp") && !journalOf(r.m).curvePending());

  CHECK(dateOf("/curve_0.bin") == 0 && dateOf("/curve_1.bin") == 1798531200UL);

  // recalled by the encoder from the screen at rest: the same points as at its end
  for (int s = 0; s < 60 && resultShown(r.m); s++) r.wait(1000);
  CHECK(!resultShown(r.m));
  const std::vector<uint8_t> *shown[] = {&second, &first};
  for (int back = 0; back < 2; back++) {
    for (int step = 0; step < 4; step++) {   // one detent, by the pins of the encoder
      encSet(step == 2 || step == 3, step == 0 || step == 3);
      r.wait(20);
    }
    r.wait(400);
    const PastCoffee &past = r.m.snapshot().pastCoffee;
    CHECK(past.open && past.ready && past.number == 1 - back && tenthsOf(past.curve) == *shown[back]);
  }

  Serial.out.clear();
  Serial.in = "j\n";
  r.wait(3000);
  CHECK(Serial.out.find("CURVE #1 500 ms " + std::to_string(second.size()) + " |") != std::string::npos);
  CHECK(Serial.out.find("CURVE #0 500 ms " + std::to_string(first.size()) + " |") != std::string::npos && Serial.out.find("\nEND\n") != std::string::npos);

  coffeesWhileTheFilesAreInUse();
  filesInUseNowAndThen();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
