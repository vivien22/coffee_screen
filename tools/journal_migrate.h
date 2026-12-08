// The migration of the journal from the 16 byte entries (before 2026-12-08) to the 19 byte ones (settings/Journal.h). The entries grew,
// so the curves, which follow them, move too: everything is read into RAM first, then written again. The curves keep their format; the
// oldest one may be lost (their area is 150 bytes smaller). Used once by tools/journal_migrate.cpp; tested by test/test_journal_migrate.
// Include settings/Journal.h and settings/Flash.h before this header.
#pragma once
#include <EEPROM.h>
#include <string.h>

// The old layout, as it was
struct __attribute__((packed)) OldJournalEntry {
  uint8_t reason : 3, weighed : 1, phase : 4;
  uint8_t target, preinfusion;
  uint8_t wait : 4, profile : 3, pressure : 1;
  uint8_t duration;
  uint16_t inTenths, outTenths;
  uint8_t loss, cup, delay100, tempStart, tempEnd, sequence, cal;
};
static const int OLD_CURVE_ADDRESS = 825;
static const int MIGRATE_NEXT_SLOT_ADDRESS = 24;
// Written once the journal is in the new layout, so that a second run does nothing (a free byte before the zero of the transducer)
static const int MIGRATE_MARK_ADDRESS = 8176;
static const uint8_t MIGRATE_MARK = 19;

struct MigratedCurve {
  uint8_t sequence, count, flags;
  uint16_t offset;   // of its data in the buffer
};

static inline uint8_t migrateCrc8(uint8_t crc, uint8_t byte) {
  crc ^= byte;
  for (uint8_t bit = 0; bit < 8; bit++) {
    crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x07) : (uint8_t)(crc << 1);
  }
  return crc;
}

// The old chain of curves, newest first, with the rules of Journal.cpp (contiguous, one wrap, older numbers, checksum). A record whose
// checksum is wrong is left out.
static inline uint16_t migrateReadCurves(MigratedCurve *curves, uint16_t most, uint8_t *data) {
  int address = EEPROM.read(CURVE_HEAD_ADDRESS) | (EEPROM.read(CURVE_HEAD_ADDRESS + 1) << 8);
  int newer = -1, newestEnd = 0;
  bool wrapped = false;
  uint8_t newestSequence = 0, lastDistance = 0;
  uint16_t found = 0, used = 0;

  while (found < most && address >= OLD_CURVE_ADDRESS && address + CURVE_HEADER_SIZE <= CURVE_AREA_END) {
    const uint8_t sequence = EEPROM.read(address), count = EEPROM.read(address + 1), flags = EEPROM.read(address + 2);
    if (count == 0 || count > CURVE_SAMPLES || (flags & ~(CURVE_FLAG_WEIGHED | CURVE_FLAG_PRESSURE | CURVE_FLAG_PUMP)) != 0) {
      break;
    }
    const uint16_t bytes = curveDataBytes(count, flags & CURVE_FLAG_WEIGHED, flags & CURVE_FLAG_PRESSURE, flags & CURVE_FLAG_PUMP);
    const int end = address + CURVE_HEADER_SIZE + bytes;
    if (end > CURVE_AREA_END) {
      break;
    }
    if (newer < 0) {
      newestSequence = sequence;
      newestEnd = end;
    } else {
      if (end != newer) {
        if (newer != OLD_CURVE_ADDRESS || address <= newer || wrapped) {
          break;
        }
        wrapped = true;
      }
      const uint8_t distance = (uint8_t)(newestSequence - sequence);
      if ((wrapped && address < newestEnd) || distance <= lastDistance) {
        break;
      }
      lastDistance = distance;
    }

    uint8_t crc = 0;
    for (uint8_t i = 0; i < CURVE_HEADER_SIZE - 1; i++) {
      crc = migrateCrc8(crc, EEPROM.read(address + i));
    }
    for (uint16_t i = 0; i < bytes; i++) {
      data[used + i] = EEPROM.read(address + CURVE_HEADER_SIZE + i);
      crc = migrateCrc8(crc, data[used + i]);
    }
    if (crc == EEPROM.read(address + CURVE_HEADER_SIZE - 1)) {
      curves[found++] = {sequence, count, flags, used};
      used = (uint16_t)(used + bytes);
    } else if (newer < 0) {
      break;   // a damaged newest record loses the chain, as in the machine
    }

    newer = address;
    address = EEPROM.read(address + 3) | (EEPROM.read(address + 4) << 8);
  }
  return found;
}

// Returns false (nothing written) if it was already done.
static inline bool migrateJournal(uint16_t &entries, uint16_t &curveCount) {
  entries = 0;
  curveCount = 0;
  if (EEPROM.read(MIGRATE_MARK_ADDRESS) == MIGRATE_MARK) {
    return false;
  }

  // ----- Read everything -----
  static JournalEntry converted[JOURNAL_COUNT];
  static MigratedCurve curves[JOURNAL_COUNT * 2];
  static uint8_t data[CURVE_AREA_END - OLD_CURVE_ADDRESS];

  uint8_t next = EEPROM.read(MIGRATE_NEXT_SLOT_ADDRESS);
  next = next < JOURNAL_COUNT ? next : 0;
  for (uint8_t i = 0; i < JOURNAL_COUNT; i++) {   // from the oldest slot of the ring to the newest
    OldJournalEntry old;
    EEPROM.get(MIGRATE_NEXT_SLOT_ADDRESS + 1 + ((next + i) % JOURNAL_COUNT) * (int)sizeof(OldJournalEntry), old);
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&old);
    bool blank = true;
    for (uint8_t b = 0; b < sizeof(old); b++) {
      blank = blank && bytes[b] == 0xFF;
    }
    if (blank || old.reason == END_NONE) {
      continue;
    }
    JournalEntry &e = converted[entries++];
    memset(&e, 0, sizeof(e));
    e.sequence = old.sequence;
    e.reason = old.reason;
    e.phase = old.phase;
    e.profile = old.profile;
    e.weighed = old.weighed;
    e.pressure = old.pressure;
    e.target = old.target;
    e.preinfusion = old.preinfusion;
    e.wait = old.wait;
    e.duration = old.duration;
    e.inTenths = old.inTenths;
    e.outTenths = old.outTenths;
    e.loss = old.loss;
    e.cup = old.cup;
    e.cal = old.cal;
    e.delay100 = old.delay100;
    e.tempStart = old.tempStart;
    e.tempEnd = old.tempEnd;
  }
  curveCount = migrateReadCurves(curves, JOURNAL_COUNT * 2, data);

  // ----- Write everything again -----
  static uint8_t blank[FLASH_BLOCK_BYTES];
  memset(blank, 0xFF, sizeof(blank));
  flashWrite(CURVE_HEAD_ADDRESS, blank, 2);
  for (int address = MIGRATE_NEXT_SLOT_ADDRESS; address < CURVE_AREA_END; ) {
    const int toBlockEnd = FLASH_BLOCK_BYTES - address % FLASH_BLOCK_BYTES;
    const int size = toBlockEnd < CURVE_AREA_END - address ? toBlockEnd : CURVE_AREA_END - address;
    flashWrite(address, blank, (uint16_t)size);
    address += size;
  }

  const uint8_t slot = (uint8_t)(entries % JOURNAL_COUNT);
  const FlashRange ranges[] = {{MIGRATE_NEXT_SLOT_ADDRESS + 1, converted, (uint16_t)(entries * sizeof(JournalEntry))},
                               {MIGRATE_NEXT_SLOT_ADDRESS, &slot, 1}};
  flashWrite(ranges, 2);

  Journal journal;
  for (int i = (int)curveCount - 1; i >= 0; i--) {   // the oldest first
    const MigratedCurve &c = curves[i];
    journal.beginCurve(c.sequence, data + c.offset, c.count, c.flags & CURVE_FLAG_WEIGHED, c.flags & CURVE_FLAG_PRESSURE,
                       c.flags & CURVE_FLAG_PUMP);
    journal.flushCurve();
  }
  curveCount = journal.curveCount();

  flashWrite(MIGRATE_MARK_ADDRESS, &MIGRATE_MARK, 1);
  return true;
}
