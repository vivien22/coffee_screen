// The storage of the ESP32-S3 (core/storage/FlashXiao.cpp): the 8 KB kept in zones, in NVS and in LittleFS, with the journal and the settings of the
// firmware above it. The flash is not there: FakeFlash holds the values and the files, refuses a write, and loses its power in the middle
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
#include "CurveFlags.h"
#include "TestSupport.h"

typedef std::vector<uint8_t> Bytes;
struct PowerCut {};

// How the next write is refused
enum Refusal {
  NONE,
  WRITE_REFUSED,       // the medium says no, nothing is stored
  STORED_BUT_REFUSED,  // the medium says no, although the bytes are there (NVS: set, then a commit that fails)
  FILE_CUT_SHORT,      // LittleFS says yes, and the end of the file is missing: the close tells no error
  RENAME_REFUSED
};

class FakeFlash : public FlashMedium {
  public:
    std::map<std::string, Bytes> values, files;
    bool valuesMount = true, filesMount = true;
    Refusal refusal = NONE;                 // of the next write, once
    bool setIsStored = false;               // NVS between the set and the commit: the new value may be there already, or not
    std::vector<std::string> written;       // the names, in the order of the writes (a file: the one renamed)

    // The power is lost at the operation number `cutAt` (from 0) after this call; -1: never
    void cutAfter(int operations) { cutAt_ = operations; operations_ = 0; }
    int operations() const { return operations_; }

    void begin() override { valuesReady_ = valuesMount; filesReady_ = filesMount; }

    size_t readValue(const char *name, void *data, size_t size) override { return valuesReady_ ? read(values, name, data, size) : 0; }
    size_t readFile(const char *name, void *data, size_t size) override { return filesReady_ ? read(files, name, data, size) : 0; }

    bool writeValue(const char *name, const void *data, size_t size) override {
      if (!valuesReady_ || take(WRITE_REFUSED)) {
        return false;
      }
      const Bytes bytes((const uint8_t *)data, (const uint8_t *)data + size);
      operation();   // nothing written yet
      if (setIsStored) {
        values[name] = bytes;
      }
      operation();   // set, not committed
      values[name] = bytes;
      operation();   // committed, the caller does not know it
      if (take(STORED_BUT_REFUSED)) {
        return false;
      }
      written.push_back(name);
      return true;
    }

    bool writeFile(const char *name, const void *data, size_t size) override {
      if (!filesReady_ || take(WRITE_REFUSED)) {
        return false;
      }
      const uint8_t *bytes = (const uint8_t *)data;
      operation();
      files[name] = Bytes();   // opened: whatever it held is gone
      operation();
      files[name] = Bytes(bytes, bytes + size / 2);
      operation();
      files[name] = Bytes(bytes, bytes + size - 1);
      operation();
      if (take(FILE_CUT_SHORT)) {
        return true;
      }
      files[name] = Bytes(bytes, bytes + size);   // closed
      operation();
      return true;
    }

    bool renameFile(const char *from, const char *to) override {
      if (!filesReady_ || !files.count(from) || take(RENAME_REFUSED)) {
        return false;
      }
      operation();
      files[to] = files[from];
      files.erase(from);
      operation();
      written.push_back(to);
      return true;
    }

    void removeFile(const char *name) override {
      if (filesReady_ && files.count(name)) {
        operation();
        files.erase(name);
        operation();
      }
    }

  private:
    static size_t read(const std::map<std::string, Bytes> &from, const char *name, void *data, size_t size) {
      const auto found = from.find(name);
      if (found == from.end()) {
        return 0;
      }
      memcpy(data, found->second.data(), size < found->second.size() ? size : found->second.size());
      return found->second.size();
    }

    bool take(Refusal kind) {
      const bool now = refusal == kind;
      if (now) {
        refusal = NONE;
      }
      return now;
    }

    void operation() {
      if (operations_++ == cutAt_) {
        throw PowerCut();
      }
    }

    bool valuesReady_ = false, filesReady_ = false;
    int cutAt_ = -1, operations_ = 0;
};
static FakeFlash fake;
FlashMedium &flashMedium() { return fake; }

// ------------------------------------------------------------
// Helpers

// The RAM is lost, the flash is read again
static void restart() {
  fake.cutAfter(-1);
  fake.refusal = NONE;
  memset(copy, 0x55, sizeof(copy));
  loaded = false;
  flashRead(0);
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

// A curve of a length and of bytes made from its number: from the longest one (up to three blocks) to two thirds of it, so that
// the ring goes to its end
static uint8_t samples[CURVE_BYTES];
static uint16_t samplesOf(uint8_t sequence) { return (uint16_t)(CURVE_SAMPLES - (sequence % 4) * 20); }
static void makeSamples(uint8_t sequence) {
  for (uint16_t i = 0; i < CURVE_BYTES; i++) {
    samples[i] = (uint8_t)(sequence * 31 + i * 13 + i / 256);
  }
}

static Journal::Added addLine(const Journal &journal) {
  JournalEntry line = {};
  line.reason = END_TARGET;
  line.duration = 30;
  line.inTenths = 1234;
  return journal.add(line);
}

static void beginCurve(Journal &journal, uint8_t sequence) {
  makeSamples(sequence);
  journal.beginCurve(sequence, samples, samplesOf(sequence), curveFlags(true, true, true, true, true));
}

// The curve of this coffee is read back whole; false: it is not there. A wrong one is a failure.
static bool curveRead(uint8_t sequence) {
  static uint8_t back[CURVE_BYTES];
  uint16_t count = 0;
  if (!Journal().readCurve(sequence, back, count)) {
    return false;
  }
  makeSamples(sequence);
  CHECK(count == samplesOf(sequence) && memcmp(back, samples, 8 * count) == 0);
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

// A machine in use: every zone holds something, the ring of the curves has turned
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
  CHECK(Journal().curveCount() >= 4 && !curveRead(oldest.sequence));   // the ring of the curves is shorter
  Journal().setLastCal(38);
  restart();
  CHECK(Journal().read(0, oldest) && oldest.cal == 38 && store.load().flush == 9);
}

// What flashWrite() answers: a zone is one operation, and none when nothing changes
static void operationsCounted() {
  usedBoard();
  uint8_t here[2] = {1, 2}, there[2] = {3, 4};
  const FlashRange oneZone[] = {{JOURNAL_ADDRESS, here, 1}, {JOURNAL_ADDRESS + 40, there, 2}};
  FlashResult result = flashWrite(oneZone, 2);
  CHECK(result.operations == 1 && result.written);
  fake.written.clear();
  result = flashWrite(oneZone, 2);
  CHECK(result.operations == 0 && result.written && fake.written.empty());

  // a range over the limit of two zones, each has its part
  uint8_t across[4] = {0x11, 0x22, 0x33, 0x44};
  result = flashWrite(SETTINGS_ADDRESS - 2, across, 4);
  CHECK(result.operations == 2 && result.written && fake.written == (std::vector<std::string>{"/curves_7.bin", "settings"}));
  restart();
  uint8_t back[4];
  flashGet(SETTINGS_ADDRESS - 2, back, 4);
  CHECK(memcmp(back, across, 4) == 0 && flashRead(JOURNAL_ADDRESS) == 1 && flashRead(JOURNAL_ADDRESS + 41) == 4);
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
      journal.flushCurve();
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
  const Case CASES[] = {{SETTINGS_ADDRESS + 1, WRITE_REFUSED}, {SETTINGS_ADDRESS + 1, STORED_BUT_REFUSED}, {JOURNAL_ADDRESS + 5, WRITE_REFUSED},
                        {JOURNAL_ADDRESS + 5, FILE_CUT_SHORT}, {JOURNAL_ADDRESS + 5, RENAME_REFUSED}, {4000, RENAME_REFUSED}};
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
  const uint8_t before = flashRead(SETTINGS_ADDRESS - 1);
  fake.refusal = RENAME_REFUSED;
  FlashResult result = flashWrite(SETTINGS_ADDRESS - 1, across, 2);
  CHECK(!result.written && result.operations == 1 && flashRead(SETTINGS_ADDRESS - 1) == before && flashRead(SETTINGS_ADDRESS) == 0x34);
  result = flashWrite(SETTINGS_ADDRESS - 1, across, 2);
  CHECK(result.written && result.operations == 1 && flashRead(SETTINGS_ADDRESS - 1) == 0x12);
}

// A curve refused in the middle goes on from the same part; the scheduler asks for the settings again by itself
static void ownersAskAgain() {
  usedBoard();
  Journal journal;
  const uint8_t sequence = addLine(journal).sequence;
  beginCurve(journal, sequence);
  int refused = 0;
  for (int call = 0; journal.curvePending() && call < 20; call++) {
    fake.refusal = call % 2 ? NONE : RENAME_REFUSED;
    refused += journal.stepCurve() == Journal::CURVE_REFUSED;
  }
  CHECK(refused >= 3 && !journal.curvePending());
  restart();
  CHECK(curveRead(sequence));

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
  beginCurve(journal, 0);
  CHECK(journal.stepCurve() == Journal::CURVE_REFUSED);
  journal.flushCurve();   // it ends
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
  std::map<std::string, int> count;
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
        count[name]++;
      }
    }
    fake.written.clear();
    learn(0.5f + (coffee % 9) * 0.1f);
    CHECK(fake.written == std::vector<std::string>{"learned"});
  }
  CHECK(count.size() == 8);   // the journal (the address of the newest curve) and the seven blocks of the curves
  for (const FlashZone &zone : FLASH_ZONES) {   // (by their addresses: whatever the table calls them)
    if (count.count(zone.name)) {
      CHECK(zone.end <= SETTINGS_ADDRESS && (zone.end <= LEARNED_ADDRESS || zone.address >= LEARNED_ADDRESS + LEARNED_ZONE_SIZE));
      CHECK(zone.address > BOOT_LOG_ADDRESS);
    }
  }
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
  damagedZones();
  mediumDown();
  curvesKeepAway();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
