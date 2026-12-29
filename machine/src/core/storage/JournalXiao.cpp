// JournalXiao.cpp: see JournalXiao.h. NOT TRIED ON A BOARD YET.

#include "Journal.h"   // (with the option JOURNAL_IN_FILES: platformio.ini, test/run.sh)
#include <atomic>
#include <stdio.h>
#include <string.h>
#include "../../hw/platform/ConsoleOut.h"
#include "../../hw/platform/Perf.h"
#include "../../hw/platform/xiao_s3/FlashMedium.h"
#include "Flash.h"
#include "FlashZonesXiao.h"

static const JournalNames *names_ = nullptr;
void journalUseNames(const JournalNames *names) { names_ = names; }
const char *journalKeptName(const JournalEntry &entry) { return names_ != nullptr ? names_->nameOf(entry) : nullptr; }

// ------------------------------------------------------------
// The lines

static const int NEXT_SLOT_ADDRESS = LINES_ADDRESS;
static_assert(1 + JOURNAL_COUNT * sizeof(JournalEntry) <= LINES_ZONE_SIZE, "the lines are in one zone");

static int slotAddress(uint8_t slot) { return NEXT_SLOT_ADDRESS + 1 + slot * (int)sizeof(JournalEntry); }

static uint8_t nextSlot() {
  const uint8_t slot = flashRead(NEXT_SLOT_ADDRESS);
  return slot < JOURNAL_COUNT ? slot : 0;   // (blank: a new board)
}
static uint8_t slotOfAge(uint8_t age) { return (uint8_t)((nextSlot() + 2 * JOURNAL_COUNT - 1 - age) % JOURNAL_COUNT); }

static bool readSlot(uint8_t slot, JournalEntry &line) {
  flashGet(slotAddress(slot), &line, sizeof(line));
  return line.reason > END_NONE && line.reason <= END_BUTTONS;   // (blank: 0xFF)
}

bool Journal::read(uint8_t age, JournalEntry &entry) const { return age < JOURNAL_COUNT && readSlot(slotOfAge(age), entry); }

bool Journal::lineOf(uint8_t sequence, JournalEntry &line) const {
  JournalEntry newest;
  return read(0, newest) && read((uint8_t)(newest.sequence - sequence), line) && line.sequence == sequence;
}

// What the other tasks see of the lines, one word per slot each: never the copy of the flash, which the loop writes
static std::atomic<uint16_t> toldSequence[JOURNAL_COUNT];   // the number + 1, 0 = no line
static std::atomic<uint32_t> toldMark[JOURNAL_COUNT];

static void tellSlot(uint8_t slot) {
  JournalEntry line;
  const bool there = readSlot(slot, line);
  toldSequence[slot].store(0);   // (between the two: the old number never goes with the new mark)
  toldMark[slot].store(there ? curveMark(line) : 0);
  toldSequence[slot].store(there ? line.sequence + 1 : 0);
}
static bool told = false;
void journalTellLines() {
  told = true;
  for (uint8_t slot = 0; slot < JOURNAL_COUNT; slot++) {
    tellSlot(slot);
  }
}

// Before the main loop itself goes by what is told (the link has done it at the start, when there is one)
static void tellOnce() {
  if (!told) {
    journalTellLines();
  }
}

// The line and the next slot are in the same zone: one write, all of it or nothing
Journal::Added Journal::add(JournalEntry entry) const {
  tellOnce();
  JournalEntry last;
  entry.sequence = read(0, last) ? (uint8_t)(last.sequence + 1) : 0;
  const uint8_t slot = nextSlot();
  const uint8_t next = (uint8_t)((slot + 1) % JOURNAL_COUNT);
  const FlashRange ranges[] = {{slotAddress(slot), &entry, (uint16_t)sizeof(entry)}, {NEXT_SLOT_ADDRESS, &next, 1}};
  const bool written = flashWrite(ranges, 2).written;
  if (written) {
    tellSlot(slot);
  }
  return {entry.sequence, written};
}

void Journal::setLastCal(uint8_t cal) const {
  JournalEntry last;
  if (read(0, last)) {
    flashWrite(slotAddress(slotOfAge(0)) + (int)offsetof(JournalEntry, cal), &cal, 1);
  }
}

// ------------------------------------------------------------
// A curve to its file

static const char *const TEMP_FILE = "/curve.tmp";   // (one left by a power cut is written over by the next curve)

// What fits in the block number `block` of a file: LittleFS keeps some addresses at the start of each one but the first. A piece that ends with its block is
// ONE block to erase; another size would have the next piece copy the block again.
static size_t blockRoom(uint8_t block) {
  size_t room = 4096;
  if (block > 0) {
    room -= 4;
    for (uint8_t bit = block; (bit & 1) == 0; bit >>= 1) {
      room -= 4;
    }
  }
  return room;
}

CurveName curveFileName(uint8_t slot) {
  CurveName name;
  snprintf(name.text, sizeof(name.text), "/curve_%u.bin", (unsigned)slot);
  return name;
}

void Journal::beginCurve(uint8_t sequence, CurveInRam *curve, uint16_t, uint8_t flags) {
  JournalEntry line;
  if (curve != nullptr && read(0, line) && line.sequence == sequence) {
    curve->makeFile(sequence, curveMark(line), flags);
    curvePool().waits(curve);
  }
}

// A file read by the main loop, one at a time. nullptr: no memory, and then there is no curve either
static uint8_t *loopBuffer() {
  static uint8_t *buffer = nullptr;
  if (buffer == nullptr) {
    buffer = static_cast<uint8_t *>(ps_malloc(CURVE_FILE_MAX));
  }
  return buffer;
}

// The whole file is under its temporary name: it takes its place, once it is read back as it should be
bool Journal::keepFile(const CurveInRam &curve) const {
  CurveName name;
  uint32_t mark;
  uint8_t *back = loopBuffer();
  return back != nullptr && flashMedium().readFile(TEMP_FILE, back, CURVE_FILE_MAX) == curve.size() && memcmp(back, curve.bytes(), curve.size()) == 0 &&
         curveOfLine(curve.sequence(), name, mark) && flashMedium().renameFile(TEMP_FILE, name.text);
}

Journal::CurveStep Journal::stepCurve() {
  if (flashLate()) {   // the line first: a curve without its line would only take the place of an older one
    return flashWriteLate() == FLASH_REFUSED ? CURVE_REFUSED : CURVE_MORE;
  }
  uint32_t turn;
  const CurveInRam *curve = curvePool().toWrite(turn);
  if (curve == nullptr) {
    return CURVE_WRITTEN;
  }
  if (turn != turn_) {
    turn_ = turn;
    written_ = 0;
    pieces_ = 0;
    tries_ = 0;
  }

  const FileTry files;
  if (!files.mine()) {
    return CURVE_MORE;   // (not a try: the flash refused nothing)
  }
  PerfScope scope(PERF_FLASH);
  if (written_ < curve->size()) {
    const size_t size = min(curve->size() - written_, blockRoom(pieces_));
    const uint8_t *piece = curve->bytes() + written_;
    if (written_ == 0 ? flashMedium().writeFile(TEMP_FILE, piece, size) : flashMedium().appendFile(TEMP_FILE, piece, size)) {
      written_ += size;
      pieces_++;
      return CURVE_MORE;
    }
  } else if (keepFile(*curve)) {
    curvePool().written(curve);
    return CURVE_WRITTEN;
  }

  flashMedium().removeFile(TEMP_FILE);
  written_ = 0;
  pieces_ = 0;
  if (++tries_ >= CURVE_TRIES) {
    char line[72];
    snprintf(line, sizeof(line), "ERR JOURNAL the curve of #%u is not kept: the flash refuses it", (unsigned)curve->sequence());
    consoleStart(true);
    consolePrintln((const char *)line);
    curvePool().written(curve);
  }
  return CURVE_REFUSED;
}

// ------------------------------------------------------------
// Read back

bool curveOfLine(uint8_t sequence, CurveName &name, uint32_t &mark) {
  for (uint8_t slot = 0; slot < JOURNAL_COUNT; slot++) {
    if (toldSequence[slot].load() == sequence + 1) {
      name = curveFileName(slot);
      mark = toldMark[slot].load();
      return true;
    }
  }
  return false;
}

size_t readCurveOfLine(uint8_t sequence, uint8_t *bytes) {
  static const uint8_t TRIES = 3;
  for (uint8_t tries = 0; tries < TRIES; tries++) {
    CurveName name;
    uint32_t mark;
    CurveFileReader reader;
    if (!curveOfLine(sequence, name, mark)) {
      return 0;
    }
    const size_t size = flashMedium().readFile(name.text, bytes, CURVE_FILE_MAX);
    if (size == 0) {
      return 0;
    }
    if (size <= CURVE_FILE_MAX && reader.open(bytes, size)) {
      return reader.sequence() == sequence && reader.mark() == mark ? size : 0;
    }
  }
  return 0;
}

bool Journal::readCurve(uint8_t sequence, uint8_t *samples, uint16_t &count, uint8_t *flags) const {
  tellOnce();
  uint8_t *bytes = loopBuffer();
  const size_t size = bytes != nullptr ? readCurveOfLine(sequence, bytes) : 0;
  CurveFileReader reader;
  if (size == 0 || !reader.open(bytes, size)) {
    return false;
  }
  uint8_t held;
  reader.toSamples(samples, count, held);
  if (flags != nullptr) {
    *flags = held;
  }
  return count > 0;
}

uint8_t Journal::listCoffees(uint8_t minSeconds, uint8_t *sequences) const {
  uint8_t coffees = 0;
  JournalEntry line;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    if (read(age, line) && line.pressure && line.duration >= minSeconds && wentToItsEnd(line)) {
      sequences[coffees++] = line.sequence;
    }
  }
  return coffees;
}

bool Journal::readCoffee(uint8_t sequence, JournalEntry &line, uint8_t *tenths, uint8_t *setpoints, uint16_t &count, uint8_t *pumps,
                         uint8_t *curveFlags) const {
  static uint8_t samples[CURVE_BYTES];
  uint8_t flags;
  if (!lineOf(sequence, line) || !readCurve(sequence, samples, count, &flags) || count < 2 || !(flags & CURVE_FLAG_PRESSURE)) {
    return false;
  }
  if (curveFlags != nullptr) {
    *curveFlags = flags;
  }
  bool some = false;   // (without any pressure over 0 the transducer gave nothing: FlowRecorder::pressures())
  for (uint16_t i = 0; i < count; i++) {
    tenths[i] = samples[curveSeriesStart(count, flags, SERIES_PRESSURE) + i];
    setpoints[i] = flags & CURVE_FLAG_SETPOINT ? samples[curveSeriesStart(count, flags, SERIES_SETPOINT) + i] : 0;
    if (pumps != nullptr) {
      pumps[i] = flags & CURVE_FLAG_PUMP ? samples[curveSeriesStart(count, flags, SERIES_PUMP) + i] : 0;
    }
    some = some || tenths[i] > 0;
  }
  return some;
}

uint8_t Journal::curveCount() const {
  static uint8_t samples[CURVE_BYTES];
  uint8_t curves = 0;
  JournalEntry line;
  uint16_t count;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    curves += read(age, line) && readCurve(line.sequence, samples, count);
  }
  return curves;
}
