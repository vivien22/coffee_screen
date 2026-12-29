// Journal.cpp: the ring of the last extractions in the EEPROM (see Journal.h).

#include "Journal.h"
#include "Flash.h"

static const JournalNames *names_ = nullptr;
void journalUseNames(const JournalNames *names) { names_ = names; }
const char *journalKeptName(const JournalEntry &entry) { return names_ != nullptr ? names_->nameOf(entry) : nullptr; }

static const int ENTRY_SIZE = (int)sizeof(JournalEntry);

static int slotAddress(uint8_t slot) {
  return JOURNAL_ADDRESS + 1 + slot * ENTRY_SIZE;
}

// The slot that comes next; a blank or out of range value means 0
static uint8_t nextSlot() {
  const uint8_t slot = flashRead(JOURNAL_ADDRESS);
  return (slot < JOURNAL_COUNT) ? slot : 0;
}

bool Journal::read(uint8_t age, JournalEntry &entry) const {
  if (age >= JOURNAL_COUNT) {
    return false;
  }
  const uint8_t slot = (uint8_t)((nextSlot() + 2 * JOURNAL_COUNT - 1 - age) % JOURNAL_COUNT);
  flashGet(slotAddress(slot), entry);

  return entry.reason > END_NONE && entry.reason <= END_OVERPRESSURE;   // a blank slot is all 0xFF
}

// The entry and the position of the ring are in the same block of the data flash: ONE block operation (the next slot after the entry
// in the same operation: a power cut during it can lose the block, which no order of the bytes changes)
Journal::Added Journal::add(JournalEntry entry) const {
  JournalEntry last;
  entry.sequence = read(0, last) ? (uint8_t)(last.sequence + 1) : 0;
  const uint8_t slot = nextSlot();
  const uint8_t next = (uint8_t)((slot + 1) % JOURNAL_COUNT);
  const FlashRange ranges[] = {{slotAddress(slot), &entry, (uint16_t)ENTRY_SIZE}, {JOURNAL_ADDRESS, &next, 1}};
  const bool written = flashWrite(ranges, 2).written;
  return {entry.sequence, written};
}

void Journal::setLastCal(uint8_t cal) const {
  JournalEntry last;
  if (read(0, last)) {
    const uint8_t slot = (uint8_t)((nextSlot() + JOURNAL_COUNT - 1) % JOURNAL_COUNT);
    flashWrite(slotAddress(slot) + (int)offsetof(JournalEntry, cal), &cal, 1);
  }
}

// ------------------------------------------------------------
// The curves

// The chain of curves is where the data flash is long enough for it (the test EEPROM and the R4 are; a smaller one has no curves)
static bool curvesFit() {
  return flashLength() >= CURVE_AREA_END;
}

// CRC-8 (polynomial 0x07), one byte at a time: the checksum of a record covers its header (but itself) and its data
static uint8_t crc8(uint8_t crc, uint8_t byte) {
  crc ^= byte;
  for (uint8_t bit = 0; bit < 8; bit++) {
    crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

// The header of a record as it is in the flash
struct CurveHeader {
  uint8_t sequence;
  uint8_t count;
  uint8_t flags;       // CURVE_FLAG_...
  uint16_t previous;   // the address of the record written before it, CURVE_NONE for none
  uint8_t checksum;
};

static uint16_t recordSize(uint8_t count, uint8_t flags) {
  return (uint16_t)(CURVE_HEADER_SIZE + curveDataBytes(count, flags));
}

// Reads the header at this address; false if it cannot be one (outside the area, blank, unknown flags, too long)
static bool readHeader(int address, CurveHeader &header) {
  if (address < CURVE_ADDRESS || address + CURVE_HEADER_SIZE > CURVE_AREA_END) {
    return false;
  }
  header.sequence = flashRead(address);
  header.count = flashRead(address + 1);
  header.flags = flashRead(address + 2);
  header.previous = (uint16_t)(flashRead(address + 3) | (flashRead(address + 4) << 8));
  header.checksum = flashRead(address + 5);
  if (header.count == 0 || header.count > CURVE_SAMPLES || (header.flags & ~CURVE_FLAGS_KNOWN) != 0) {
    return false;
  }
  return address + recordSize(header.count, header.flags) <= CURVE_AREA_END;
}

// The checksum of the record at this address (its header is read), from the flash; its data copied to samples when given
static uint8_t recordChecksum(int address, const CurveHeader &header, uint8_t *samples) {
  uint8_t crc = 0;
  for (uint8_t i = 0; i < CURVE_HEADER_SIZE - 1; i++) {
    crc = crc8(crc, flashRead(address + i));
  }
  const uint16_t bytes = curveDataBytes(header.count, header.flags);
  for (uint16_t i = 0; i < bytes; i++) {
    const uint8_t byte = flashRead(address + CURVE_HEADER_SIZE + i);
    if (samples != nullptr) {
      samples[i] = byte;
    }
    crc = crc8(crc, byte);
  }
  return crc;
}

static bool recordValid(int address, CurveHeader &header) {
  return readHeader(address, header) && recordChecksum(address, header, nullptr) == header.checksum;
}

static uint16_t readHead() {
  return (uint16_t)(flashRead(CURVE_HEAD_ADDRESS) | (flashRead(CURVE_HEAD_ADDRESS + 1) << 8));
}

// Walks the chain from the newest record back. For each record whose header is believable, calls visit(address, header); stops when
// visit returns true (found) or at the first record that cannot belong (see below). The checksum is checked by visit (only on the
// record looked for: the walk itself reads only headers).
//
// A record is part of the chain only if:
//   - it ends exactly where the newer one starts (they are written one after the other), or the newer one is the first of the area and
//     it is further on (the wrap: written before the newer one went back to the start);
//   - after the wrap, it starts at or after the end of the newest record (what is before was overwritten by the newer ones);
//   - its sequence is older than that of the newer one (the distance to the newest grows: a newer record that overwrote this place, or
//     an old one of before 256 extractions, does not match).
//
// The newest record is read whole first (its checksum), unless wholeNewest is false: for a visit that looks for one record and checks it
// against its line, and does not wait for the bytes of another one.
template <typename Visit>
static void walkCurves(Visit visit, bool wholeNewest = true) {
  if (!curvesFit()) {
    return;
  }
  int address = readHead();
  CurveHeader header;
  if (!(wholeNewest ? recordValid(address, header) : readHeader(address, header))) {
    return;   // no curve yet, erased, or the newest was damaged: the whole chain is lost (accepted by the user)
  }
  const uint8_t newestSequence = header.sequence;
  const int newestEnd = address + recordSize(header.count, header.flags);
  bool wrapped = false;
  uint8_t lastDistance = 0;

  for (uint16_t steps = 0; steps < 256; steps++) {
    if (visit(address, header)) {
      return;
    }

    const int previous = header.previous;
    CurveHeader older;
    if (previous == CURVE_NONE || !readHeader(previous, older)) {
      return;
    }
    const int olderEnd = previous + recordSize(older.count, older.flags);
    if (olderEnd != address) {
      if (address != CURVE_ADDRESS || previous <= address || wrapped) {
        return;
      }
      wrapped = true;
    }
    if (wrapped && previous < newestEnd) {
      return;
    }
    const uint8_t distance = (uint8_t)(newestSequence - older.sequence);
    if (distance <= lastDistance) {
      return;
    }
    lastDistance = distance;
    address = previous;
    header = older;
  }
}

void Journal::beginCurve(uint8_t sequence, const uint8_t *samples, uint16_t count, uint8_t flags) {
  stage_ = STAGE_NONE;
  if (!curvesFit() || count == 0 || count > CURVE_SAMPLES) {
    return;
  }
  const uint16_t size = recordSize((uint8_t)count, flags);

  // Right after the newest record, which becomes the previous one; at the start of the area if there is none or no room left
  int previous = CURVE_NONE;
  int address = CURVE_ADDRESS;
  const int head = readHead();
  CurveHeader newest;
  if (recordValid(head, newest)) {
    previous = head;
    address = head + recordSize(newest.count, newest.flags);
    if (address + size > CURVE_AREA_END) {
      address = CURVE_ADDRESS;
    }
  }

  address_ = address;
  samples_ = samples;
  bytes_ = curveDataBytes(count, flags);
  header_[0] = sequence;
  header_[1] = (uint8_t)count;
  header_[2] = flags;
  header_[3] = (uint8_t)(previous & 0xFF);
  header_[4] = (uint8_t)((previous >> 8) & 0xFF);
  uint8_t crc = 0;
  for (uint8_t i = 0; i < CURVE_HEADER_SIZE - 1; i++) {
    crc = crc8(crc, header_[i]);
  }
  for (uint16_t i = 0; i < bytes_; i++) {
    crc = crc8(crc, samples[i]);
  }
  header_[5] = crc;
  head_[0] = (uint8_t)(address & 0xFF);
  head_[1] = (uint8_t)(address >> 8);

  // The record may span two or three blocks of the flash: the blocks after the one of its header first, then the block of the header, then
  // the head (in the same operation when it is in that block). The head moves only once the record is whole: a power cut before leaves the
  // chain as it was (or cuts it where the new record overwrote an old one).
  const int end = address_ + CURVE_HEADER_SIZE + (int)bytes_;
  boundary_ = (address_ / FLASH_BLOCK_BYTES + 1) * FLASH_BLOCK_BYTES;
  nextPart_ = boundary_;
  stage_ = (end > boundary_) ? STAGE_NEXT_BLOCKS : STAGE_FIRST_BLOCK;
}

// The bytes of the record (header, then data) that are at the addresses from..to-1, all in one block, and the head when asked (it must
// be in the same block): ONE block operation
bool Journal::writePart(int from, int to, bool withHead) const {
  FlashRange ranges[3];
  uint8_t used = 0;

  const int headerEnd = address_ + CURVE_HEADER_SIZE;
  const int headerFrom = from > address_ ? from : address_;
  const int headerTo = to < headerEnd ? to : headerEnd;
  if (headerFrom < headerTo) {
    ranges[used++] = {headerFrom, header_ + (headerFrom - address_), (uint16_t)(headerTo - headerFrom)};
  }

  const int dataEnd = headerEnd + (int)bytes_;
  const int dataFrom = from > headerEnd ? from : headerEnd;
  const int dataTo = to < dataEnd ? to : dataEnd;
  if (dataFrom < dataTo) {
    ranges[used++] = {dataFrom, samples_ + (dataFrom - headerEnd), (uint16_t)(dataTo - dataFrom)};
  }

  if (withHead) {
    ranges[used++] = {CURVE_HEAD_ADDRESS, head_, 2};
  }

  return flashWrite(ranges, used).written;
}

Journal::CurveStep Journal::stepCurve() {
  const int end = address_ + CURVE_HEADER_SIZE + (int)bytes_;
  const bool headInHeaderBlock = address_ / FLASH_BLOCK_BYTES == CURVE_HEAD_ADDRESS / FLASH_BLOCK_BYTES;
  switch (stage_) {
    // (a part that could not be written stays the next one: the stage does not move)
    case STAGE_NEXT_BLOCKS: {
      const int partEnd = nextPart_ + FLASH_BLOCK_BYTES;   // never past the block: a part that spans two would be two operations
      if (!writePart(nextPart_, end < partEnd ? end : partEnd, false)) {
        return CURVE_REFUSED;
      }
      nextPart_ = partEnd;
      stage_ = (nextPart_ < end) ? STAGE_NEXT_BLOCKS : STAGE_FIRST_BLOCK;
      return CURVE_MORE;
    }
    case STAGE_FIRST_BLOCK:
      if (!writePart(address_, end < boundary_ ? end : boundary_, headInHeaderBlock)) {
        return CURVE_REFUSED;
      }
      stage_ = headInHeaderBlock ? STAGE_NONE : STAGE_HEAD;
      return headInHeaderBlock ? CURVE_WRITTEN : CURVE_MORE;
    case STAGE_HEAD:
      if (!flashWrite(CURVE_HEAD_ADDRESS, head_, 2).written) {
        return CURVE_REFUSED;
      }
      stage_ = STAGE_NONE;
      return CURVE_WRITTEN;
    default:
      return CURVE_WRITTEN;
  }
}

bool Journal::readCurve(uint8_t sequence, uint8_t *samples, uint16_t &count, uint8_t *flags) const {
  bool found = false;
  walkCurves([&](int address, const CurveHeader &header) {
    if (header.sequence != sequence) {
      return false;
    }
    if (recordChecksum(address, header, samples) == header.checksum) {
      count = header.count;
      if (flags != nullptr) *flags = header.flags;
      found = true;
    }
    return true;   // the sequence is unique in the chain: a damaged one is not found further back
  });
  return found;
}

// Is the record with this header a coffee that can be shown: one with a pressure, whose line is still there and says it lasted minSeconds
// or more? A curve can outlive its line (the ring of the lines is short), and a line can have no curve: the two are matched by the
// sequence. newest: the sequence of the newest line.
static bool coffeeLine(const Journal &journal, uint8_t newest, const CurveHeader &header, uint8_t minSeconds, JournalEntry &line) {
  const uint8_t age = (uint8_t)(newest - header.sequence);
  return (header.flags & CURVE_FLAG_PRESSURE) && header.count >= 2 && journal.read(age, line) && line.sequence == header.sequence && line.duration >= minSeconds;
}

// A series of the record at this address, all 0 when it holds none. False when nothing is over 0: for the pressures, the transducer gave
// nothing (FlowRecorder::pressures()).
static bool readSeries(int address, const CurveHeader &header, CurveSeries series, uint8_t *values) {
  const bool held = header.flags & CURVE_SERIES_FLAG[series];
  const int from = address + CURVE_HEADER_SIZE + curveSeriesStart(header.count, header.flags, series);
  bool some = false;
  for (uint8_t i = 0; i < header.count; i++) {
    values[i] = held ? flashRead(from + i) : 0;
    some = some || values[i] > 0;
  }
  return some;
}

uint8_t Journal::listCoffees(uint8_t minSeconds, uint8_t *sequences) const {
  JournalEntry newest;
  uint8_t coffees = 0;
  if (!read(0, newest)) {
    return 0;
  }
  walkCurves([&](int, const CurveHeader &header) {
    JournalEntry line;
    if (coffeeLine(*this, newest.sequence, header, minSeconds, line) && wentToItsEnd(line)) {
      sequences[coffees++] = header.sequence;
    }
    return coffees >= JOURNAL_COUNT;   // (never more: each has its line)
  });
  return coffees;
}

bool Journal::readCoffee(uint8_t sequence, JournalEntry &line, uint8_t *tenths, uint8_t *setpoints, uint16_t &count, uint8_t *pumps,
                         uint8_t *flags) const {
  JournalEntry newest;
  if (!read(0, newest)) {
    return false;
  }
  int address = 0;
  CurveHeader header;
  bool found = false;
  walkCurves([&](int at, const CurveHeader &older) {
    if (older.sequence != sequence) {
      return false;
    }
    address = at;
    header = older;
    found = true;
    return true;
  }, false);
  if (!found || !coffeeLine(*this, newest.sequence, header, 0, line) || recordChecksum(address, header, nullptr) != header.checksum) {
    return false;
  }
  count = header.count;
  readSeries(address, header, SERIES_SETPOINT, setpoints);
  if (pumps != nullptr) {
    readSeries(address, header, SERIES_PUMP, pumps);
  }
  if (flags != nullptr) {
    *flags = header.flags;
  }
  return readSeries(address, header, SERIES_PRESSURE, tenths);
}

uint8_t Journal::curveCount() const {
  uint8_t curves = 0;
  walkCurves([&](int address, const CurveHeader &header) {
    // a record of the chain counts only if it is whole (its checksum)
    if (recordChecksum(address, header, nullptr) == header.checksum) {
      curves++;
    }
    return false;
  });
  return curves;
}
