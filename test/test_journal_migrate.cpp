// tools/journal_migrate.h: a journal of the 16 byte layout (entries, curves from 825) comes out whole in the layout of Journal.h.
#include <cstdio>
#include <cstring>
#include "EEPROM.h"
#include "src/settings/Journal.h"
#include "src/settings/Flash.h"
#include "../tools/journal_migrate.h"
#include "TestSupport.h"

int main() {
  CHECK(sizeof(OldJournalEntry) == 16);
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  EEPROM.mem[0] = 0xA8;   // a setting: not touched

  // 60 extractions in the old ring of 50 (the 10 oldest overwritten), each with a curve of 40 samples, written as the old firmware did
  int address = OLD_CURVE_ADDRESS, previous = 0xFFFF;
  for (int i = 0; i < 60; i++) {
    OldJournalEntry old;
    memset(&old, 0, sizeof(old));
    old.reason = (i % 7) + 1; old.phase = 3; old.weighed = i & 1; old.profile = 4; old.pressure = 1; old.target = 40;
    old.preinfusion = 51; old.wait = 9; old.duration = 30; old.inTenths = (uint16_t)(1000 + i); old.outTenths = 200;
    old.loss = 50; old.cup = 40; old.delay100 = 37; old.tempStart = 93; old.tempEnd = 91; old.sequence = (uint8_t)i; old.cal = 42;
    EEPROM.put(25 + (i % 50) * 16, old);
    EEPROM.mem[24] = (uint8_t)((i + 1) % 50);

    uint8_t record[6 + 80] = {(uint8_t)i, 40, 0, (uint8_t)(previous & 0xFF), (uint8_t)(previous >> 8), 0};
    for (int b = 0; b < 80; b++) record[6 + b] = (uint8_t)(i + b);
    uint8_t crc = 0;
    for (int b = 0; b < 5; b++) crc = migrateCrc8(crc, record[b]);
    for (int b = 0; b < 80; b++) crc = migrateCrc8(crc, record[6 + b]);
    record[5] = crc;
    memcpy(EEPROM.mem + address, record, sizeof(record));
    previous = address;
    address += sizeof(record);
  }
  EEPROM.mem[CURVE_HEAD_ADDRESS] = (uint8_t)(previous & 0xFF);
  EEPROM.mem[CURVE_HEAD_ADDRESS + 1] = (uint8_t)(previous >> 8);

  uint16_t entries, curves;
  CHECK(migrateJournal(entries, curves));
  CHECK(entries == 50 && curves == 60);

  Journal j;
  JournalEntry e;
  for (int age = 0; age < 50; age++) {
    const int i = 59 - age;
    CHECK(j.read((uint8_t)age, e) && e.sequence == i && e.reason == (i % 7) + 1 && e.inTenths == 1000 + i);
    CHECK(e.phase == 3 && e.weighed == (i & 1) && e.profile == 4 && e.pressure == 1 && e.target == 40 && e.preinfusion == 51);
    CHECK(e.wait == 9 && e.duration == 30 && e.outTenths == 200 && e.loss == 50 && e.cup == 40 && e.cal == 42);
    CHECK(e.delay100 == 37 && e.tempStart == 93 && e.tempEnd == 91);
  }
  static uint8_t back[CURVE_BYTES];
  uint16_t n;
  for (int i = 0; i < 60; i++) {
    CHECK(j.readCurve((uint8_t)i, back, n) && n == 40 && back[0] == i && back[79] == (uint8_t)(i + 79));
  }
  CHECK(EEPROM.mem[0] == 0xA8);

  // a second run writes nothing; the next extraction follows the others
  EEPROM.blockOps = 0;
  CHECK(!migrateJournal(entries, curves) && EEPROM.blockOps == 0);
  CHECK(j.add(e) == 60);

  // an empty journal stays empty
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  CHECK(migrateJournal(entries, curves) && entries == 0 && curves == 0 && !j.read(0, e));

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
