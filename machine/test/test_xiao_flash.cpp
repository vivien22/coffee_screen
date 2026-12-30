// The storage of the ESP32-S3 (core/storage/FlashXiao.cpp): the 8 KB kept in zones, in NVS and in LittleFS, with the lines of the journal and the settings of the
// firmware above it (the curves have their own test, test_xiao_curves.cpp; here they are written among the rest). The flash is not there: FakeFlash holds the values and the files, refuses a write, and loses its power in the middle
// of any of its operations. What the real NVS and LittleFS do is assumed here, not proven: the board has to.
#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <math.h>
#include <string>
#include <vector>
#include "src/core/storage/FlashXiao.cpp"   // (included: a restart empties its copy, see restart())
#include "src/core/storage/BootLog.h"
#include "src/core/storage/Journal.h"
#include "src/core/storage/SettingsStore.h"
#include "src/core/storage/StorageScheduler.h"
#include "FakeFlash.h"
#include "TestSupport.h"


// ------------------------------------------------------------
// Helpers

// The RAM is lost, the flash is read again
static void restart() {
  fake.cutAfter(-1);
  fake.refusal = NONE;
  memset(copy, 0x55, sizeof(copy));
  loaded = false;
  curvePool() = CurvePool();
  flashRead(0);
  journalTellLines();
}

static void newBoard() {
  fake = FakeFlash();
  restart();
}

static Bytes zoneBytes(const FlashZone &zone) {
  Bytes bytes(zone.end - zone.address);
  flashGet(zone.address, bytes.data(), (uint16_t)bytes.size());
  return bytes;
}
static std::vector<Bytes> allZones() {
  std::vector<Bytes> zones;
  for (const FlashZone &zone : FLASH_ZONES) {
    zones.push_back(zoneBytes(zone));
  }
  return zones;
}
static bool blank(const Bytes &bytes) { return std::count(bytes.begin(), bytes.end(), 0xFF) == (long)bytes.size(); }

static int zoneAt(int address) {
  int index = 0;
  while (FLASH_ZONES[index].end <= address) {
    index++;
  }
  return index;
}

static const SettingsStore store;

static bool saveFlush(int16_t seconds) {
  Settings settings = store.load();
  settings.flush = seconds;
  return store.save(settings);
}

static bool learn(float seconds) {
  LearnedUpdate update = {};
  update.stopDelay = update.scaleStopDelay = true;
  update.stopDelaySeconds = update.scaleStopDelaySeconds = seconds;
  return store.saveLearned(0, update);
}

static Journal::Added addLine(const Journal &journal) {
  JournalEntry line = {};
  line.reason = END_TARGET;
  line.duration = 30;
  line.inTenths = 1234;
  return journal.add(line);
}

// A curve of 1 s, whose pressure is made from the number of the coffee
static float barOf(uint8_t sequence) { return 1.0f + (sequence % 80) * 0.1f; }
static void beginCurve(Journal &journal, uint8_t sequence) {
  CurveInRam *curve = curvePool().toRecord(0);
  const float bar = barOf(sequence);
  for (int tick = 0; tick < 20; tick++) {
    curve->add({tick * 0.1f, 0.0f, nullptr, &bar, 100, nullptr, nullptr, 0});
  }
  journal.beginCurve(sequence, curve, 2, CURVE_FLAG_PRESSURE | CURVE_FLAG_PUMP);
}

// The curve of this coffee is read back; false: it is not there. A wrong one is a failure.
static bool curveRead(uint8_t sequence) {
  static uint8_t back[CURVE_BYTES];
  uint16_t count = 0;
  uint8_t flags = 0;
  if (!Journal().readCurve(sequence, back, count, &flags)) {
    return false;
  }
  CHECK(count == 2 && back[curveSeriesStart(count, flags, SERIES_PRESSURE)] == (uint8_t)(barOf(sequence) * 10.0f + 0.5f));
  return true;
}

// All that an extraction writes, `after` called after each block operation
static void extraction(const std::function<void()> &after = [] {}) {
  Journal journal;
  const uint8_t sequence = addLine(journal).sequence;
  after();
  learn(0.5f + (sequence % 8) * 0.1f);
  after();
  beginCurve(journal, sequence);
  while (journal.stepCurve() == Journal::CURVE_MORE) {
    after();
  }
  after();
}

// A machine in use: every zone holds something
static void usedBoard() {
  newBoard();
  saveFlush(7);
  bootLogRecord(1, 0);
  bootLogWrite();
  for (int i = 0; i < 10; i++) {
    extraction();
  }
}

// ------------------------------------------------------------
// The tests

static void zonesOfTheTable() {
  for (const FlashZone &zone : FLASH_ZONES) {
    if (zone.place == NOWHERE) {
      continue;
    }
    CHECK(zone.place == IN_NVS ? strlen(zone.name) <= 15 && zone.name[0] != '/' : zone.name[0] == '/');
    CHECK(strcmp(zone.name, TEMP_FILE) != 0);
    CHECK(std::count_if(std::begin(FLASH_ZONES), std::end(FLASH_ZONES), [&](const FlashZone &other) { return !strcmp(zone.name, other.name); }) == 1);
  }
  CHECK(crc32((const uint8_t *)"123456789", 9) == 0xCBF43926UL);   // the check value of CRC-32
}

static void blankBoard() {
  newBoard();
  CHECK(flashLength() == 8192);
  for (const Bytes &zone : allZones()) {
    CHECK(blank(zone));
  }
  JournalEntry line;
  CHECK(!Journal().read(0, line) && Journal().curveCount() == 0);
  CHECK(fake.written.empty());                 // reading writes nothing
  CHECK(store.load().flush == DEFAULT_FLUSH_SECONDS);  // the defaults, which are written
  restart();
  fake.written.clear();
  CHECK(store.load().flush == DEFAULT_FLUSH_SECONDS && fake.written.empty());
}

// The journal and the settings through a restart, as on the R4
static void keptThroughARestart() {
  newBoard();
  Settings settings = store.load();
  settings.flush = 9;
  settings.temperature = 91;
  settings.loss = 42.5f;
  settings.standbyMinutes = 17;
  CHECK(store.save(settings) && store.saveRemote(settings) && store.savePressureZero(0.101f) && store.saveOpvPressure(10.5f));
  CHECK(learn(1.25f) && store.saveFirstDrop(0, 6.5f, 12.0f));
  restart();
  settings = store.load();
  CHECK(settings.flush == 9 && settings.temperature == 91 && settings.loss == 42.5f && settings.standbyMinutes == 17);
  CHECK(store.loadPressureZero() == 0.101f && store.loadOpvPressure() == 10.5f);
  CHECK(fabsf(store.loadProfileStopDelay(0) - 1.25f) < 0.001f && fabsf(store.loadScaleStopDelay() - 1.25f) < 0.001f);

  // more lines than the ring holds, a restart after each: the numbers go on, the newest is first
  for (int coffee = 0; coffee < JOURNAL_COUNT + 15; coffee++) {
    extraction();
    restart();
    JournalEntry line;
    CHECK(Journal().read(0, line) && line.sequence == coffee && line.inTenths == 1234 && curveRead((uint8_t)coffee));
  }
  JournalEntry oldest;
  CHECK(Journal().read(JOURNAL_COUNT - 1, oldest) && oldest.sequence == 15);
  CHECK(Journal().curveCount() == JOURNAL_COUNT && curveRead(oldest.sequence) && !curveRead(14));   // every line has its curve
  Journal().setLastCal(38);
  restart();
  CHECK(Journal().read(0, oldest) && oldest.cal == 38 && store.load().flush == 9);
}

// What flashWrite() answers: a zone is one operation, and none when nothing changes
static void operationsCounted() {
  usedBoard();
  uint8_t here[2] = {1, 2}, there[2] = {3, 4};
  const FlashRange oneZone[] = {{LINES_ADDRESS, here, 1}, {LINES_ADDRESS + 40, there, 2}};
  FlashResult result = flashWrite(oneZone, 2);
  CHECK(result.operations == 1 && result.written);
  fake.written.clear();
  result = flashWrite(oneZone, 2);
  CHECK(result.operations == 0 && result.written && fake.written.empty());

  // a range over the limit of two zones, each has its part
  uint8_t across[4] = {0x11, 0x22, 0x33, 0x44};
  result = flashWrite(LINES_ADDRESS - 2, across, 4);
  CHECK(result.operations == 2 && result.written && fake.written == (std::vector<std::string>{"learned", "/journal.bin"}));
  restart();
  uint8_t back[4];
  flashGet(LINES_ADDRESS - 2, back, 4);
  CHECK(memcmp(back, across, 4) == 0 && flashRead(LINES_ADDRESS + 41) == 4);

  // what only the Nano R4 has: nothing is there, a write is refused and stays out of the zone after it
  fake.written.clear();
  result = flashWrite(SETTINGS_ADDRESS - 2, across, 4);
  CHECK(result.operations == 1 && !result.written && fake.written == std::vector<std::string>{"settings"} && flashRead(SETTINGS_ADDRESS - 1) == 0xFF);
  CHECK(!flashWrite(CURVE_HEAD_ADDRESS, across, 1).written && flashRead(CURVE_HEAD_ADDRESS) == 0xFF);
}

// The power is lost at each operation of the flash during `action`, from the board `start`. After the restart each zone is as it was before or after one of
// the writes of the action (`action` calls what it is given after each one), never a mix; then the machine goes on.
typedef std::function<void(const std::function<void()> &)> Action;
static int cutEverywhere(const char *name, const FakeFlash &start, const Action &action) {
  fake = start;
  restart();
  std::vector<std::vector<Bytes>> states(1, allZones());
  fake.cutAfter(-1);
  action([&] { states.push_back(allZones()); });
  const int operations = fake.operations();
  int withTempFile = 0;

  for (int cut = 0; cut < operations; cut++) {
    fake = start;
    restart();
    fake.cutAfter(cut);
    bool lost = false;
    try {
      action([] {});
    } catch (const PowerCut &) {
      lost = true;
    }
    CHECK(lost);
    withTempFile += fake.files.count(TEMP_FILE);

    // the power is lost once more while what is left of the write is cleaned
    for (int again = 0; again < 2; again++) {
      const FakeFlash left = fake;
      fake.cutAfter(again);
      loaded = false;
      try {
        flashRead(0);
      } catch (const PowerCut &) {
      }
      if (again == 0) {
        fake = left;
      }
    }

    restart();
    CHECK(!fake.files.count(TEMP_FILE));
    const std::vector<Bytes> now = allZones();
    for (size_t zone = 0; zone < now.size(); zone++) {
      bool known = false;
      for (const std::vector<Bytes> &state : states) {
        known = known || state[zone] == now[zone];
      }
      if (!known) {
        printf("FAIL %s, cut at %d of %d: the zone %s is a mix\n", name, cut, operations, FLASH_ZONES[zone].name);
        fails++;
      }
    }

    // the machine goes on: a whole coffee, and the settings, through another restart
    bootLogWrite();   // (what waited in RAM: a real restart loses it)
    CHECK(saveFlush(3));
    extraction();
    restart();
    JournalEntry line;
    CHECK(store.load().flush == 3 && Journal().read(0, line) && curveRead(line.sequence));
  }
  printf("  %s: %d cuts, %d with a file half written or not renamed\n", name, operations, withTempFile);
  return withTempFile;
}

static void powerCuts() {
  usedBoard();
  FakeFlash used = fake;
  newBoard();
  store.load();
  const FakeFlash fresh = fake;
  const int settingsZone = zoneAt(SETTINGS_ADDRESS), learnedZone = zoneAt(LEARNED_ADDRESS);

  for (int variant = 0; variant < 2; variant++) {
    used.setIsStored = variant == 1;

    // the settings and the loss, which is with what was learned: two zones in one save
    cutEverywhere("settings", used, [](const std::function<void()> &after) {
      Settings settings = store.load();
      settings.flush = 8;
      settings.loss = 77.0f;
      store.save(settings);
      after();
    });
    cutEverywhere("learned", used, [](const std::function<void()> &after) { learn(1.7f); after(); });
    cutEverywhere("start", used, [](const std::function<void()> &after) { bootLogRecord(3, 8); bootLogWrite(); after(); });
  }
  CHECK(cutEverywhere("line of the journal", used, [](const std::function<void()> &after) { addLine(Journal()); after(); }) > 0);
  CHECK(cutEverywhere("extraction", used, [](const std::function<void()> &after) { extraction(after); }) > 0);
  cutEverywhere("first extraction", fresh, [](const std::function<void()> &after) { extraction(after); });

  // the curve and the line leave the settings and the learned values as they are, whenever the power is lost; the newest coffees are kept
  fake = used;
  restart();
  const Bytes settingsBefore = zoneBytes(FLASH_ZONES[settingsZone]), learnedBefore = zoneBytes(FLASH_ZONES[learnedZone]);
  for (int cut = 0, lost = 1; lost; cut++) {
    fake = used;
    restart();
    fake.cutAfter(cut);
    lost = 0;
    try {
      Journal journal;
      beginCurve(journal, addLine(journal).sequence);
      while (journal.stepCurve() == Journal::CURVE_MORE) {
      }
    } catch (const PowerCut &) {
      lost = 1;
    }
    restart();
    CHECK(zoneBytes(FLASH_ZONES[settingsZone]) == settingsBefore && zoneBytes(FLASH_ZONES[learnedZone]) == learnedBefore);
    CHECK(store.load().flush == 7 && curveRead(9) && curveRead(8) && curveRead(7));
    CHECK(lost || curveRead(10));
  }
}

// A write refused, in each way, in each medium: said, the copy stays as the zone was, and the same write asked again is done
static void refusedThenAgain() {
  struct Case { int address; Refusal refusal; };
  const Case CASES[] = {{SETTINGS_ADDRESS + 1, WRITE_REFUSED}, {SETTINGS_ADDRESS + 1, STORED_BUT_REFUSED}, {LINES_ADDRESS + 5, WRITE_REFUSED},
                        {LINES_ADDRESS + 5, FILE_CUT_SHORT}, {LINES_ADDRESS + 5, RENAME_REFUSED}};
  for (const Case &c : CASES) {
    usedBoard();
    const std::vector<Bytes> before = allZones();
    const uint8_t old = flashRead(c.address), wanted = (uint8_t)~old;

    fake.refusal = c.refusal;
    FlashResult result = flashWrite(c.address, &wanted, 1);
    CHECK(fake.refusal == NONE && !result.written && result.operations == 0 && allZones() == before && !fake.files.count(TEMP_FILE));

    result = flashWrite(c.address, &wanted, 1);
    CHECK(result.written && result.operations == 1 && flashRead(c.address) == wanted);
    restart();
    CHECK(flashRead(c.address) == wanted);

    // refused, then given up: the old bytes are asked for. They may not be those of the flash any more: they are stored again
    fake.refusal = c.refusal;
    CHECK(!flashWrite(c.address, &old, 1).written);
    CHECK(flashWrite(c.address, &wanted, 1).written);
    restart();
    CHECK(flashRead(c.address) == wanted);
  }
}

// Two zones in one save: the one refused is said and asked again, the other is written
static void refusedOverTwoZones() {
  usedBoard();
  Settings settings = store.load();
  settings.flush = 8;
  settings.loss = 77.0f;
  fake.written.clear();
  fake.refusal = WRITE_REFUSED;   // the first one: what was learned
  CHECK(!store.save(settings) && fake.written == std::vector<std::string>{"settings"});
  CHECK(store.load().flush == 8 && store.load().loss != 77.0f);
  restart();
  CHECK(store.load().flush == 8 && store.load().loss != 77.0f);

  fake.written.clear();
  CHECK(store.save(settings) && fake.written == std::vector<std::string>{"learned"});   // only what is missing
  restart();
  CHECK(store.load().flush == 8 && store.load().loss == 77.0f);

  // a range over the limit of a file and of a value, the file refused
  const uint8_t across[2] = {0x12, 0x34};
  const uint8_t before = flashRead(LINES_ADDRESS);
  fake.refusal = RENAME_REFUSED;
  FlashResult result = flashWrite(LINES_ADDRESS - 1, across, 2);
  CHECK(!result.written && result.operations == 1 && flashRead(LINES_ADDRESS) == before && flashRead(LINES_ADDRESS - 1) == 0x12);
  result = flashWrite(LINES_ADDRESS - 1, across, 2);
  CHECK(result.written && result.operations == 1 && flashRead(LINES_ADDRESS) == 0x34);
}

// The scheduler asks for the settings again by itself
static void ownersAskAgain() {
  usedBoard();
  struct NoJournal : JournalWrites {
    bool writePending() const override { return false; }
    bool write() override { return true; }
    bool curvePending() const override { return false; }
    bool stepCurve() override { return true; }
    bool takeChanged() override { return false; }
    void tellSamplesOver(bool) override {}
  } noJournal;
  struct NothingLearned : LearnedWrites {
    bool writePending() const override { return false; }
    bool writeNext() override { return true; }
  } nothingLearned;
  struct NoEvents : MachineEvents {
    void tareScale(bool) override {}
    void sample(const LiveSample &) override {}
    bool boilerStep(const BoilerStep &) override { return false; }
    void samplesOver(bool, uint8_t, bool) override {}
    void journalChanged() override {}
  } noEvents;
  SettingsStore settingsStore;
  Settings settings = settingsStore.load();
  StorageScheduler scheduler(settingsStore, settings, noJournal, nothingLearned, noEvents);
  settings.flush = 6;
  t = 100000;
  scheduler.saveSettings();
  t += SETTINGS_SAVE_DELAY_MS;
  fake.refusal = WRITE_REFUSED;
  scheduler.run(t, true);
  CHECK(settingsStore.load().flush == 7);
  scheduler.run(t + FLASH_RETRY_MS - 1, true);
  CHECK(settingsStore.load().flush == 7);
  scheduler.run(t + FLASH_RETRY_MS, true);
  restart();
  CHECK(settingsStore.load().flush == 6);
}

// Only the zone `damaged` is blank, the others are as they were
static bool onlyBlank(int damaged, const std::vector<Bytes> &before) {
  restart();
  const std::vector<Bytes> now = allZones();
  bool good = blank(now[damaged]);
  for (int zone = 0; zone < (int)now.size(); zone++) {
    good = good && (zone == damaged || now[zone] == before[zone]);
  }
  return good;
}

static void damagedZones() {
  usedBoard();
  const FakeFlash used = fake;
  const std::vector<Bytes> before = allZones();

  for (int zone = 0; zone < FLASH_ZONE_COUNT; zone++) {
    if (FLASH_ZONES[zone].place == NOWHERE) {
      continue;
    }
    const std::string name = FLASH_ZONES[zone].name;
    const bool value = FLASH_ZONES[zone].place == IN_NVS;
    Bytes &stored = value ? fake.values[name] : fake.files[name];
    const Bytes good = stored;
    CHECK(!good.empty());

    // gone, too short, too long (what NVS gives for a map with zones of another size)
    stored = Bytes();
    CHECK(onlyBlank(zone, before));
    stored = Bytes(good.begin(), good.end() - 1);
    CHECK(onlyBlank(zone, before));
    stored = good;
    stored.push_back(0);
    CHECK(onlyBlank(zone, before));

    if (!value) {
      // one bit of any byte, the header included (NVS checks its values itself)
      int missed = 0;
      for (size_t i = 0; i < good.size(); i += (i < 40 ? 1 : 37)) {
        stored = good;
        stored[i] ^= (uint8_t)(1 << (i % 8));
        missed += !onlyBlank(zone, before);
      }
      CHECK(missed == 0);

      // a good file of a zone of another size
      ZoneFile other;
      const int size = sizeOf(FLASH_ZONES[zone]) - 16;
      memset(other.bytes, 0x42, sizeof(other.bytes));
      other.header = {FILE_MAGIC, (uint32_t)size, crc32(other.bytes, size)};
      stored = Bytes((uint8_t *)&other, (uint8_t *)&other + sizeof(FileHeader) + size);
      CHECK(onlyBlank(zone, before));
    }

    // the zone is written again as on a new board
    const uint8_t byte = 0x5A;
    CHECK(flashWrite(FLASH_ZONES[zone].address, &byte, 1).written);
    restart();
    CHECK(flashRead(FLASH_ZONES[zone].address) == byte);
    fake = used;
  }
}

// A medium that cannot be made ready: the machine starts and works, says that nothing is written, and what is stored is there the day it is back
static void mediumDown() {
  usedBoard();
  const std::vector<Bytes> before = allZones();

  fake.valuesMount = false;
  restart();
  CHECK(store.load().flush == DEFAULT_FLUSH_SECONDS && !saveFlush(5) && !learn(1.0f));
  JournalEntry line;
  CHECK(Journal().read(0, line) && line.sequence == 9 && curveRead(9));
  fake.valuesMount = true;
  restart();
  CHECK(allZones() == before);

  fake.filesMount = false;
  restart();
  CHECK(store.load().flush == 7 && saveFlush(7) && !Journal().read(0, line) && Journal().curveCount() == 0);
  Journal journal;
  CHECK(!addLine(journal).written);
  fake.filesMount = true;
  restart();
  CHECK(allZones() == before);

  fake.valuesMount = fake.filesMount = false;
  restart();
  CHECK(store.load().flush == DEFAULT_FLUSH_SECONDS && !Journal().read(0, line));
}

// What the owner asks of the ESP32: many extractions, no write of a curve or of a line in the zone of the settings or of the learned values
static void curvesKeepAway() {
  usedBoard();
  for (int coffee = 0; coffee < 200; coffee++) {
    Journal journal;
    fake.written.clear();
    const uint8_t sequence = addLine(journal).sequence;
    CHECK(fake.written == std::vector<std::string>{"/journal.bin"});
    beginCurve(journal, sequence);
    bool more = true;
    while (more) {
      fake.written.clear();
      more = journal.stepCurve() == Journal::CURVE_MORE;
      CHECK(fake.written.size() <= 1);   // one operation per pass
      for (const std::string &name : fake.written) {
        CHECK(name == curveFileName((uint8_t)((coffee + 10) % JOURNAL_COUNT)).text);
      }
    }
    fake.written.clear();
    learn(0.5f + (coffee % 9) * 0.1f);
    CHECK(fake.written == std::vector<std::string>{"learned"});
  }
  CHECK(fake.files.size() == JOURNAL_COUNT + 1u);   // a file per line, and the lines
}

// The web server uses LittleFS when the loop writes a line (FileLock.h): the line is in RAM at once, its file comes later, once
static void lateLines() {
  usedBoard();
  const FlashZone &lines = FLASH_ZONES[zoneAt(LINES_ADDRESS)];
  const Bytes before = zoneBytes(lines);
  fake.written.clear();
  CHECK(fileLock().tryTake() && !flashLate());
  JournalEntry line;
  for (int i = 0; i < 3; i++) {
    CHECK(addLine(Journal()).written && flashLate() && Journal().read(0, line) && line.sequence == 10 + i);
  }
  Journal().setLastCal(33);
  CHECK(flashWriteLate() == FLASH_BUSY && flashLate() && fake.written.empty() && Journal().curvePending() && saveFlush(9));   // NVS is another place
  CHECK(fake.written == std::vector<std::string>{"settings"});
  const Bytes wanted = zoneBytes(lines);
  fileLock().give();

  // the medium refuses: still late, nothing lost
  for (Refusal refusal : {WRITE_REFUSED, FILE_CUT_SHORT, RENAME_REFUSED}) {
    fake.refusal = refusal;
    CHECK(flashWriteLate() == FLASH_REFUSED && flashLate() && zoneBytes(lines) == wanted);
  }
  fake.written.clear();
  CHECK(flashWriteLate() == FLASH_STORED && !flashLate() && fake.written == std::vector<std::string>{"/journal.bin"});   // three lines and a weight, one file
  CHECK(flashWriteLate() == FLASH_STORED && fake.written.size() == 1 && !fileLock().taken());
  restart();
  CHECK(zoneBytes(lines) == wanted && Journal().read(0, line) && line.sequence == 12 && line.cal == 33);

  // the weight alone, after everything was written: it waits too, although no line nor curve does. A coffee that starts writes it before the pump
  CHECK(!Journal().curvePending() && fileLock().tryTake());
  Journal().setLastCal(34);
  CHECK(flashLate() && Journal().curvePending());
  fileLock().give();
  Journal().flushCurve();
  CHECK(!flashLate() && !Journal().curvePending());
  restart();
  CHECK(Journal().read(0, line) && line.cal == 34);

  // the next line takes the late ones with it; one that is refused leaves them late, and asked again it keeps its number
  fileLock().tryTake();
  addLine(Journal());
  fileLock().give();
  fake.refusal = WRITE_REFUSED;
  CHECK(!addLine(Journal()).written && flashLate());
  const Journal::Added again = addLine(Journal());
  CHECK(again.written && again.sequence == 14 && !flashLate());

  // a power cut before the file: the journal is as before those lines, whole
  fileLock().tryTake();
  addLine(Journal());
  fileLock().give();
  restart();
  CHECK(!flashLate() && Journal().read(0, line) && line.sequence == 14 && zoneBytes(lines) != before);
}

int main() {
  setvbuf(stdout, nullptr, _IONBF, 0);
  zonesOfTheTable();
  blankBoard();
  keptThroughARestart();
  operationsCounted();
  powerCuts();
  refusedThenAgain();
  refusedOverTwoZones();
  ownersAskAgain();
  lateLines();
  damagedZones();
  mediumDown();
  curvesKeepAway();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
