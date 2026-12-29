// The curves of the ESP32 (core/storage/CurveFile.h, CurvePool.h, JournalXiao.h, core/control/CurveRecorderXiao.h) over a flash that is not there
// (stubs/FakeFlash.h): what is read back is to the unit what the recorder of the Nano R4 gives the screen, whatever the coffee; the files that are damaged,
// replaced, refused or cut; the coffees that start before the curve of the one before is written.
//   test_xiao_curves <folder>    also writes some files there, and what they hold, for web/test_curve_file.js
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>
#include "src/core/storage/FlashXiao.cpp"   // (included: a restart empties its copy)
#include "src/core/control/CurveRecorder.h"
#include "FakeFlash.h"
#include "TestSupport.h"

static const uint8_t ALL = CURVE_FLAG_WEIGHED | CURVE_FLAG_PRESSURE | CURVE_FLAG_PUMP | CURVE_FLAG_SETPOINT | CURVE_FLAG_HEAT;

static void restart() {
  fake.cutAfter(-1);
  fake.refusal = NONE;
  memset(copy, 0x55, sizeof(copy));
  loaded = false;
  curvePool() = CurvePool();
  journalTellLines();
}
static void newBoard() {
  fake = FakeFlash();
  restart();
}

static uint32_t seed = 1;
static uint32_t dice(uint32_t sides) {
  seed = seed * 1103515245UL + 12345UL;
  return (seed >> 8) % sides;
}

// ------------------------------------------------------------
// A coffee measured pass by pass, with everything that a measure can be: a value that is missing, on the limit of a rounding, out of the range

struct Machine {
  float in = 0, out = 0, grams = 0, bar = 0, setpoint = 0, celsius = 92;
  bool weighs = true, reads = true;
  uint8_t pump = 100, heat = 0;

  void pass(uint32_t ms) {
    in += ms * 0.004f * (dice(100) / 60.0f);
    out += ms * 0.002f * (dice(100) / 60.0f);
    grams += ms * 0.002f * ((int)dice(100) - 30) / 60.0f;
    bar = dice(4) ? max(0.0f, bar + ((int)dice(200) - 95) * 0.004f) : (float)dice(240) * 0.05f;   // (x.x5: the limit)
    setpoint = dice(8) ? setpoint : dice(3) * 4.55f;
    celsius = dice(4) ? celsius + ((int)dice(20) - 10) * 0.013f : 85.0f + dice(60) * 0.25f;
    if (!dice(300)) { weighs = !weighs; }
    if (!dice(300)) { reads = !reads; }
    if (!dice(2000)) { grams += (int)dice(80) - 40; }   // the cup is moved
    pump = (uint8_t)dice(101);
    heat = (uint8_t)dice(101);
  }
  template <class Recorder> void give(Recorder &to, uint32_t now) const {
    to.update(now, in, out, weighs ? &grams : nullptr, reads ? &bar : nullptr, pump, setpoint > 0 ? &setpoint : nullptr, reads ? &celsius : nullptr, heat);
  }
};

static bool same(const uint8_t *a, const uint8_t *b, size_t size) { return (a == nullptr) == (b == nullptr) && (a == nullptr || memcmp(a, b, size) == 0); }

static JournalEntry lineOf(uint16_t seconds) {
  JournalEntry line = {};
  line.reason = END_TARGET;
  line.pressure = 1;
  line.duration = (uint8_t)std::min<int>(seconds, 255);
  line.inTenths = (uint16_t)dice(5000);
  return line;
}

static CurveRecorder recorder;
static FlowRecorder onTheR4;

static uint8_t keep(Journal &journal, uint32_t ms, uint8_t flags) {
  const uint8_t sequence = journal.add(lineOf(ms / 1000)).sequence;
  recorder.appendExtras(flags);
  journal.beginCurve(sequence, recorder.samples(), recorder.count(), flags);
  return sequence;
}
static bool writeAll(Journal &journal) {
  for (int calls = 0; journal.curvePending() && calls < 100; calls++) {
    journal.stepCurve();
  }
  return !journal.curvePending();
}
// A coffee of this many ms with nothing to compare, recorded in 50 ms passes
static void record(uint32_t ms) {
  static uint32_t clock = 5000;
  const float bar = 9.0f;
  recorder.begin(clock);
  for (uint32_t at = 50; at <= ms; at += 50) {
    recorder.update(clock + at, at * 0.002f, at * 0.001f, nullptr, &bar, 80);
  }
  recorder.stop();
  clock += ms;
}
static uint8_t coffee(Journal &journal, uint32_t ms = 1000) {
  record(ms);
  return keep(journal, ms, CURVE_FLAG_PRESSURE | CURVE_FLAG_PUMP);
}

static std::string nameOf(uint8_t sequence) {
  CurveName name;
  uint32_t mark;
  return curveOfLine(sequence, name, mark) ? name.text : "";
}
static bool readable(uint8_t sequence) {
  static uint8_t samples[CURVE_BYTES];
  uint16_t count;
  return Journal().readCurve(sequence, samples, count);
}

// ------------------------------------------------------------

// The same passes to both recorders: the screen gets the same points at every pass, and the file gives back the same samples
static void theScreenSeesTheSame(const char *folder) {
  newBoard();
  const uint32_t LENGTHS[] = {30, 400, 499, 500, 1049, 7777, 31234, 90000, 90400, 126000, 140000};
  const uint8_t FLAGS[] = {ALL, ALL & ~CURVE_FLAG_WEIGHED, ALL, CURVE_FLAG_PUMP, ALL & ~CURVE_FLAG_PRESSURE};
  std::ofstream list;
  if (folder) {
    list.open(std::string(folder) + "/list.txt");   // a line per series: coffee, series, period, divisor, then its values ("-": none)
  }

  for (size_t i = 0; i < sizeof(LENGTHS) / sizeof(LENGTHS[0]); i++) {
    const uint32_t length = LENGTHS[i];
    const uint8_t flags = FLAGS[i % 5];
    const uint32_t start = 0xFFFFF000UL + i;   // (the clock wraps around)
    Machine machine;
    stubDate = i > 0 ? 1798531200UL + i : 0;   // (web/test_curve_file.js expects these)
    recorder.begin(start);
    onTheR4.begin(start);
    bool alike = true;
    for (uint32_t at = 0; at < length;) {
      const uint32_t step = std::min<uint32_t>(length - at, dice(200) ? 2 + dice(24) : 1300);   // (a late pass now and then)
      at += step;
      machine.pass(step);
      if (!dice(900)) {   // the extraction pauses
        recorder.skip(700);
        onTheR4.skip(700);
      }
      machine.give(recorder, start + at);
      machine.give(onTheR4, start + at);
      alike = alike && recorder.count() == onTheR4.count() && same(recorder.pressures(), onTheR4.pressures(), onTheR4.count()) &&
              same(recorder.setpoints(), onTheR4.setpoints(), onTheR4.count());
    }
    CHECK(alike);
    recorder.stop();

    Journal journal;
    const uint8_t sequence = keep(journal, length, flags);
    onTheR4.appendExtras(flags);
    const size_t size = recorder.samples()->size();
    CHECK(writeAll(journal) && fake.files[nameOf(sequence)].size() == size && size <= CURVE_FILE_MAX);
    restart();

    static uint8_t samples[CURVE_BYTES], tenths[CURVE_SAMPLES], setpoints[CURVE_SAMPLES];
    uint16_t count = 0;
    uint8_t held = 0;
    CHECK(Journal().readCurve(sequence, samples, count, &held) == (onTheR4.count() > 0));
    if (onTheR4.count() > 0) {
      CHECK(count == onTheR4.count() && held == flags && memcmp(samples, onTheR4.samples(), curveDataBytes(count, flags)) == 0);
    }
    JournalEntry line;
    const bool shown = Journal().readCoffee(sequence, line, tenths, setpoints, count);
    CHECK(shown == (onTheR4.count() >= 2 && onTheR4.pressures() != nullptr));
    if (shown) {
      CHECK(line.sequence == sequence && memcmp(tenths, onTheR4.pressures(), count) == 0);
      CHECK(onTheR4.setpoints() ? memcmp(setpoints, onTheR4.setpoints(), count) == 0 : !*std::max_element(setpoints, setpoints + count));
    }
    if (length == 90000 || length == 140000) {
      printf("  %u s: %u bytes\n", (unsigned)(length / 1000), (unsigned)size);
    }

    if (folder) {
      const Bytes &file = fake.files[nameOf(sequence)];
      std::ofstream((std::string(folder) + "/" + std::to_string(sequence) + ".bin").c_str(), std::ios::binary).write((const char *)file.data(), file.size());
      CurveFileReader reader;
      CHECK(reader.open(file.data(), file.size()));
      for (const CurveFileKind &kind : CURVE_KINDS) {
        if (kind.flag != 0 && !(flags & kind.flag)) continue;
        list << (int)sequence << " " << (int)kind.id << " " << kind.period << " " << kind.divisor;
        for (uint32_t ms = kind.period; ms <= recorder.samples()->ticks() * CURVE_TICK_MS; ms += kind.period) {
          int32_t value;
          uint16_t divisor;
          list << " " << (reader.value(kind.id, ms, value, divisor) ? std::to_string(value) : std::string("-"));
        }
        list << "\n";
      }
    }
  }
  stubDate = 0;
}

// ------------------------------------------------------------
// Files made by hand: another period, another unit, a series nobody knows

static void put(Bytes &to, uint32_t value, int bytes) {
  for (int i = 0; i < bytes; i++) {
    to.push_back((uint8_t)(value >> (8 * i)));
  }
}
struct Series { uint8_t id, type; uint16_t divisor, period, none; std::vector<int> values; };
static Bytes signedFile(Bytes file) {
  const uint32_t crc = crc32(file.data() + 8, file.size() - 8);
  memcpy(&file[4], &crc, 4);
  return file;
}
static Bytes makeFile(uint8_t version, const std::vector<Series> &series) {
  Bytes file = {'C', 'R', 'V', '1', 0, 0, 0, 0, 0, 0, 0, 0, version, 7, (uint8_t)series.size(), 0, 1, 2, 3, 4, 0, 0, 0, 0};
  for (const Series &s : series) {
    put(file, s.id, 1); put(file, s.type, 1); put(file, s.divisor, 2); put(file, s.period, 2); put(file, s.values.size(), 2); put(file, s.none, 2);
  }
  for (const Series &s : series) {
    for (int value : s.values) put(file, (uint16_t)value, s.type & 0x0F);
  }
  const uint32_t size = file.size();
  memcpy(&file[8], &size, 4);
  return signedFile(file);
}

static void otherPeriods() {
  const std::vector<int> grams = {0, -3, 0x8000, 25};
  const Bytes file = makeFile(1, {{FILE_IN, TYPE_U16, 1000, 250, 0xFFFF, {100, 1050, 1949, 0xFFFF, 0xFFFF, 1950, 5, 2150}}, {99, TYPE_U8, 1, 50, 0, {1, 2, 3}},
                                  {FILE_OUT, TYPE_U8, 1, 1000, 0xFF, {4, 5}}, {FILE_PRESSURE, TYPE_U8, 10, 500, 0xFF, {90, 0xFF, 12, 11}},
                                  {FILE_WEIGHT, TYPE_S16, 1, 500, 0x8000, grams}});
  CurveFileReader reader;
  CHECK(reader.open(file.data(), file.size()) && reader.sequence() == 7 && reader.mark() == 0x04030201);
  static uint8_t samples[CURVE_BYTES];
  uint16_t count;
  uint8_t flags;
  reader.toSamples(samples, count, flags);
  CHECK(count == 4 && flags == (CURVE_FLAG_PRESSURE | CURVE_FLAG_WEIGHED));
  const int expected[] = {/* in, out */ 11, 0, 0, 40, 9, 0, 2, 10, /* pressure */ 90, 0, 12, 11, /* weight */ 0, 256 - 30, 0, 127};
  for (int i = 0; i < 16; i++) CHECK(samples[i] == expected[i]);

  // the layout, byte by byte, of a file of the machine
  stubDate = dateOrNone(0x6B344180);
  recorder.begin(0);
  stubDate = dateOrNone(12);   // (the clock before the network gives the date: 12 s after 1970)
  CHECK(stubDate == 0);
  const float bar = 1.234f, zero = 0.0f;
  for (uint32_t at = 50; at <= 200; at += 50) recorder.update(at, 1.0f, 2.0f, &zero, &bar, 42);
  recorder.samples()->makeFile(9, 0xA1B2C3D4, CURVE_FLAG_PRESSURE);
  const CurveInRam &made = *recorder.samples();
  const Bytes by = {9, 3, 0, 0xD4, 0xC3, 0xB2, 0xA1, 0x80, 0x41, 0x34, 0x6B, FILE_PRESSURE, 0x02, 100, 0, 50, 0, 4, 0, 0xFF, 0xFF, FILE_IN, 0x02, 40, 0, 100, 0, 2, 0, 0xFF, 0xFF,
                    FILE_OUT, 0x02, 40, 0, 100, 0, 2, 0, 0xFF, 0xFF, 123, 0, 123, 0, 123, 0, 123, 0, 40, 0, 40, 0, 80, 0, 80, 0};
  CHECK(made.size() == 13 + by.size() && memcmp(made.bytes() + 13, by.data(), by.size()) == 0 && made.bytes()[12] == 1);
}

// Every step of the rounding of the Nano R4, a hair before it, on it and after it
static void onTheLimits() {
  static uint8_t back[CURVE_BYTES];
  const auto same = [&](float in, float bar, float celsius) {
    recorder.begin(0);
    onTheR4.begin(0);
    recorder.update(500, in, in, nullptr, &bar, 0, nullptr, &celsius);
    onTheR4.update(500, in, in, nullptr, &bar, 0, nullptr, &celsius);
    const uint8_t flags = CURVE_FLAG_PRESSURE | CURVE_FLAG_HEAT;
    recorder.samples()->makeFile(1, 0, flags);
    onTheR4.appendExtras(flags);
    CurveFileReader reader;
    uint16_t count;
    uint8_t held;
    if (!reader.open(recorder.samples()->bytes(), recorder.samples()->size())) return false;
    reader.toSamples(back, count, held);
    return count == 1 && memcmp(back, onTheR4.samples(), curveDataBytes(1, flags)) == 0;
  };
  int wrong = 0;
  for (int step = 0; step < 260; step++) {
    const float in = step * 0.1f + 0.05f, bar = step * 0.1f + 0.05f, celsius = 15.0f + step * 0.5f + 0.25f;
    for (float way : {-INFINITY, INFINITY}) {
      wrong += !same(in, bar, celsius) + !same(nextafterf(in, way), nextafterf(bar, way), nextafterf(celsius, way));
    }
  }
  CHECK(wrong == 0);
  CHECK(same(-1.0f, -0.3f, -20.0f) && same(3000.0f, 90.0f, 400.0f));
}

static void badFiles() {
  newBoard();
  Journal journal;
  const uint8_t older = coffee(journal), here = coffee(journal, 3000);
  CHECK(writeAll(journal) && readable(older) && readable(here));
  Bytes &stored = fake.files[nameOf(here)];
  const Bytes good = stored;
  int missed = 0;
  for (size_t i = 0; i < good.size(); i++) {
    stored = good;
    stored[i] ^= (uint8_t)(1 << (i % 8));
    missed += readable(here);
    stored = Bytes(good.begin(), good.begin() + i);
    missed += readable(here);
  }
  CHECK(missed == 0);
  stored = good;
  stored.push_back(0);
  CHECK(!readable(here));
  stored = Bytes(CURVE_FILE_MAX + 100, 0x43);
  CHECK(!readable(here));

  // a right checksum does not make it readable: another version, a table or series past the end, no unit
  stored = good;
  CHECK(readable(here) && (stored = signedFile(good), readable(here)));
  const struct { size_t at; uint8_t value; } CHANGES[] = {{12, 2}, {14, 200}, {14, 1}, {CURVE_FILE_HEADER + 6, 0xFF}, {CURVE_FILE_HEADER + 1, 0x04}, {CURVE_FILE_HEADER + 1, 0},
                                                         {CURVE_FILE_HEADER + 2, 0}, {CURVE_FILE_HEADER + 4, 0}, {13, 77}, {16, (uint8_t)~good[16]}};
  for (const auto &change : CHANGES) {
    stored = good;
    stored[change.at] = change.value;
    stored = signedFile(stored);
    if (readable(here)) { printf("FAIL the file with the byte %d changed is read\n", (int)change.at); fails++; }
  }
  CHECK(readable(older));   // each loses itself only
  stored.clear();
  CHECK(!readable(here) && Journal().curveCount() == 1);
  uint8_t coffees[JOURNAL_COUNT];
  uint8_t tenths[CURVE_SAMPLES], setpoints[CURVE_SAMPLES];
  uint16_t count;
  JournalEntry line;
  CHECK(Journal().listCoffees(1, coffees) == 2 && coffees[0] == here && !Journal().readCoffee(here, line, tenths, setpoints, count));
}

// ------------------------------------------------------------

static void fiftyCurves() {
  newBoard();
  Journal journal;
  for (int i = 0; i < 310; i++) {   // (the numbers wrap at 256)
    const uint8_t sequence = coffee(journal, 1000 + (i % 7) * 500);
    CHECK(sequence == (uint8_t)i && writeAll(journal));
    if (i % 50 == 30) restart();
    if (i % 60 == 59 || i > 300) {
      CHECK(Journal().curveCount() == JOURNAL_COUNT && !readable((uint8_t)(i - JOURNAL_COUNT)) && fake.files.size() == JOURNAL_COUNT + 1u);
      uint16_t count;
      static uint8_t samples[CURVE_BYTES];
      for (int age = 0; age < JOURNAL_COUNT; age += 7) {
        CHECK(Journal().readCurve((uint8_t)(i - age), samples, count) && count == 2 + (i - age) % 7);
      }
    }
  }

  // the longest ones, and room for nothing else: the size that link/FileRoom.h counts on
  for (int i = 0; i < JOURNAL_COUNT; i++) {
    record(CURVE_FILE_MS + 3000);
    keep(journal, 120000, ALL);
    CHECK(writeAll(journal));
  }
  size_t all = 0;
  for (const auto &file : fake.files) all += file.first == "/journal.bin" ? 0 : file.second.size();
  CHECK(all == JOURNAL_COUNT * CURVE_FILE_MAX);
}

// The power is lost at each operation of the flash while a coffee takes the place of an old one: its line is there or not, its curve too, never the curve of
// another coffee, and the others are all there
static void powerCuts() {
  newBoard();
  Journal used;
  for (int i = 0; i < 53; i++) {
    coffee(used, 500);
    writeAll(used);
  }
  const FakeFlash before = fake;
  int without = 0, cuts = 0;
  for (bool lost = true; lost; cuts++) {
    fake = before;
    restart();
    Journal journal;
    fake.cutAfter(cuts);
    lost = false;
    try {
      coffee(journal, 60000);   // two pieces and more
      while (journal.curvePending()) journal.stepCurve();
    } catch (const PowerCut &) {
      lost = true;
    }
    restart();
    JournalEntry newest;
    CHECK(Journal().read(0, newest) && (newest.sequence == 52 || newest.sequence == 53));
    const bool there = readable(newest.sequence);
    without += !there;
    CHECK(there || (lost && newest.sequence == 53));
    for (uint8_t age = 1; age < JOURNAL_COUNT; age += 6) CHECK(readable((uint8_t)(newest.sequence - age)));
    CHECK(Journal().read(JOURNAL_COUNT - 1, newest) && readable(newest.sequence));

    // the machine goes on: what the cut left is in nobody's way
    Journal after;
    const uint8_t next = coffee(after);
    CHECK(writeAll(after) && readable(next) && !fake.files.count("/curve.tmp"));
  }
  CHECK(cuts > 15 && without > 8);
}

// A coffee starts before the curve of the one before is written: nothing is written for it, and nothing is lost up to the places of the pool
static void startsBeforeTheWrite() {
  newBoard();
  Journal journal;
  const uint8_t first = coffee(journal, 40000);
  journal.stepCurve();   // one piece is written, then the button is pushed
  fake.written.clear();
  fake.cutAfter(-1);
  journal.flushCurve();
  record(40000);
  CHECK(fake.operations() == 0 && journal.curvePending());
  const uint8_t second = keep(journal, 40000, CURVE_FLAG_PRESSURE);
  CHECK(writeAll(journal) && readable(first) && readable(second));

  // the coffees never leave a pass of rest: the last ones are kept, and the one being recorded always
  uint8_t numbers[5];
  for (uint8_t &number : numbers) {
    number = coffee(journal, 2000);
  }
  CHECK(writeAll(journal) && !readable(numbers[0]) && !readable(numbers[1]) && readable(numbers[2]) && readable(numbers[3]) && readable(numbers[4]));

  // the place of a curve half written is taken: the file begins again with the next one
  const uint8_t lost = coffee(journal, 60000);
  journal.stepCurve();
  for (uint8_t i = 0; i < 3; i++) numbers[i] = coffee(journal, 60000);
  CHECK(writeAll(journal) && !readable(lost) && readable(numbers[0]) && readable(numbers[1]) && readable(numbers[2]));

  // an extraction that is not kept ("Manual"), or a line that could not be written, leaves no curve and takes none
  record(3000);
  CHECK(!journal.curvePending() && readable(numbers[2]));
}

static void piecesOfOneBlock() {
  newBoard();
  Journal journal;
  record(CURVE_FILE_MS);
  keep(journal, 120000, ALL);
  const size_t ENDS[] = {4096, 4096 + 4092, 4096 + 4092 + 4088, 4096 + 4092 + 4088 + 4092};
  int calls = 0;
  for (; journal.curvePending() && calls < 20; calls++) {
    const size_t before = fake.files["/curve.tmp"].size();
    const Journal::CurveStep step = journal.stepCurve();
    if (calls < 4) CHECK(step == Journal::CURVE_MORE && fake.files["/curve.tmp"].size() == ENDS[calls]);
    CHECK(before == 0 || fake.files["/curve.tmp"].size() - before <= 4096 || step == Journal::CURVE_WRITTEN);
  }
  CHECK(calls == 6);
}

static void refused() {
  newBoard();
  Journal journal;
  const uint8_t old = coffee(journal);
  writeAll(journal);
  for (Refusal refusal : {WRITE_REFUSED, FILE_CUT_SHORT, RENAME_REFUSED}) {
    const uint8_t sequence = coffee(journal, 60000);
    fake.refusal = refusal;
    int saidNo = 0;
    for (int calls = 0; journal.curvePending() && calls < 30; calls++) saidNo += journal.stepCurve() == Journal::CURVE_REFUSED;
    CHECK(saidNo == 1 && readable(sequence) && readable(old) && !fake.files.count("/curve.tmp"));
  }

  // a flash that takes no curve at all: it is given up, said, and the next one is written once there is room again
  Serial.out = "";
  const uint8_t given = coffee(journal, 60000), next = coffee(journal);
  fake.room = 100;
  for (int i = 0; i < Journal::CURVE_TRIES; i++) CHECK(journal.stepCurve() == Journal::CURVE_REFUSED);
  fake.room = (size_t)-1;
  CHECK(Serial.out.find("ERR JOURNAL the curve of #" + std::to_string(given)) != std::string::npos);
  CHECK(writeAll(journal) && !readable(given) && readable(next));

  // no memory: the journal has its lines, and no curve
  curvePool() = CurvePool();
  stubNoPsram = true;
  const uint8_t bare = coffee(journal);
  JournalEntry line;
  CHECK(!journal.curvePending() && journal.read(0, line) && line.sequence == bare && !readable(bare) && recorder.count() == 2);
  stubNoPsram = false;
}

// The web server reads a file (core 0) while the loop writes over it
static void replacedWhileRead() {
  static uint8_t bytes[CURVE_FILE_MAX];
  newBoard();
  Journal journal;
  for (int i = 0; i < JOURNAL_COUNT; i++) {
    coffee(journal);
    writeAll(journal);
  }
  // the coffee read is gone meanwhile: nothing, rather than a mix or another coffee
  fake.duringRead = [&] { coffee(journal, 2000); writeAll(journal); };
  CHECK(readCurveOfLine(0, bytes) == 0 && !fake.duringRead && readable(50));
  // another one is written during the reading: this one is read again
  fake.duringRead = [&] { coffee(journal, 2000); writeAll(journal); };
  const size_t size = readCurveOfLine(20, bytes);
  CHECK(size == fake.files[nameOf(20)].size() && memcmp(bytes, fake.files[nameOf(20)].data(), size) == 0);
  // the line is new and its curve is not written: the file still there is the one of the coffee before it
  const uint8_t waiting = coffee(journal, 2000);
  CHECK(!nameOf(waiting).empty() && readCurveOfLine(waiting, bytes) == 0 && readCurveOfLine((uint8_t)(waiting - JOURNAL_COUNT), bytes) == 0);
}

// The journal begins again at 0 (its lines were lost): the files left do not pass for the curves of the new coffees
static void filesOfAnotherJournal() {
  newBoard();
  Journal journal;
  coffee(journal);
  writeAll(journal);
  fake.files.erase("/journal.bin");
  restart();
  Journal again;
  const uint8_t sequence = coffee(again, 2000);
  CHECK(sequence == 0 && fake.files.count("/curve_0.bin") && !readable(0));
  CHECK(writeAll(again) && readable(0));
  again.setLastCal(38);   // the weight entered afterwards changes the line, not whose curve it is
  JournalEntry line;
  CHECK(readable(0) && again.read(0, line) && line.cal == 38);
  restart();
  CHECK(readable(0));

  // every reason of an end is a line
  line = lineOf(20);
  line.reason = END_BUTTONS;
  CHECK(again.add(line).sequence == 1 && again.read(0, line) && line.reason == END_BUTTONS);
}

// The web server takes and gives back LittleFS at any moment between two calls: whatever the order, no curve comes before its line, and in the end the journal
// has every line once, in its order, with its own curve
static void theFilesAreShared() {
  for (int round = 0; round < 200; round++) {
    newBoard();
    Journal journal;
    const auto network = [] {
      if (fileLock().taken()) { if (!dice(3)) fileLock().give(); }
      else if (dice(2)) fileLock().tryTake();
    };
    const int coffees = 1 + dice(6);
    std::vector<uint32_t> lengths;
    for (int i = 0; i < coffees; i++) {
      lengths.push_back(1000 + 500 * dice(80));
      network();
      CHECK(coffee(journal, lengths.back()) == i && journal.curvePending());
      if (i % 3 == 2) { fileLock().give(); CHECK(writeAll(journal)); }   // (the CurvePool has three places)
      for (int step = dice(12); step > 0; step--) {
        network();
        const bool theirs = fileLock().taken(), late = flashLate();
        const int before = fake.operations();
        CHECK(journal.stepCurve() != Journal::CURVE_REFUSED);
        CHECK(fileLock().taken() == theirs && (!theirs || fake.operations() == before));   // not given back for them, nor used in their turn
        if (late && theirs) CHECK(flashLate());
        if (flashLate()) journal.flushCurve();   // as a coffee that starts
      }
      if (flashLate()) CHECK(!fake.files.count("/curve_" + std::to_string(i) + ".bin"));
    }
    fileLock().give();
    CHECK(writeAll(journal) && !flashLate());
    restart();
    JournalEntry line;
    for (int i = 0; i < coffees; i++) {
      CHECK(Journal().read((uint8_t)(coffees - 1 - i), line) && line.sequence == i && line.duration == lengths[i] / 1000 && readable((uint8_t)i));
    }
    CHECK(!Journal().read((uint8_t)coffees, line) && !fake.files.count("/curve.tmp"));
  }
}

int main(int argc, char **argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  theScreenSeesTheSame(argc > 1 ? argv[1] : nullptr);
  otherPeriods();
  onTheLimits();
  badFiles();
  fiftyCurves();
  powerCuts();
  startsBeforeTheWrite();
  piecesOfOneBlock();
  refused();
  replacedWhileRead();
  filesOfAnotherJournal();
  theFilesAreShared();
  printf("  a curve: %u bytes at most, %u s\n", (unsigned)CURVE_FILE_MAX, (unsigned)(CURVE_FILE_MS / 1000));
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
