/*
  Flash: the only door to the EEPROM. Reads go through here too, so that another storage (the ESP32) only changes this module.
  Writes are done with as few block operations as possible.

  The EEPROM of the Arduino Nano R4 is an emulation on the 8 KB data flash, in blocks of 1 KB. Every call of the EEPROM library that
  changes something reads the whole block, changes the byte and ERASES and PROGRAMS the whole block again (some milliseconds, the
  loop of the machine waits). EEPROM.update() of ten bytes of the same block is ten block operations; EEPROM.put() groups the bytes of
  ONE object. flashWrite() groups the bytes of SEVERAL ranges: one erase + program per block that holds a change, and none when
  nothing changes. Each operation is counted and timed in the performance trace (platform/Perf.h, command p of the console).

  Nothing here checks that the machine is not extracting: the callers keep the flash writes out of an active extraction (the stop of
  the pump must never wait for a block).
*/

#pragma once
#include <Arduino.h>

static const int FLASH_BLOCK_BYTES = 1024;   // the erase and program block of the data flash of the R4 (FLASH_BLOCK_SIZE of the core)

// The size of the EEPROM, in bytes
uint16_t flashLength();

// One byte of the EEPROM
uint8_t flashRead(int address);

// size bytes of the EEPROM, from address
void flashGet(int address, void *data, uint16_t size);

// One object, as it was written (what EEPROM.get() does)
template <typename T>
inline void flashGet(int address, T &value) {
  flashGet(address, &value, sizeof(value));
}

// The bytes to write at an address of the EEPROM
struct FlashRange {
  int address;
  const void *data;
  uint16_t size;
};

// What came of a write. A block may fail to be written (no memory for its page, or the erase / program refused): nothing says so in the
// bytes, which stay as they were. Whoever has something that waits keeps it and asks again later (a write is only the bytes that
// differ: asking again is harmless); whoever answers "saved" after several writes (the console) wants every one of them written.
struct FlashResult {
  uint8_t operations;   // the block operations done (0 when every byte was already as wanted); read by the tests only
  bool written;         // every byte is as wanted; false: at least one block could not be written. (ESP32: or kept in RAM for a moment, FlashXiao.cpp)
};

// Writes the ranges
FlashResult flashWrite(const FlashRange *ranges, uint8_t count);

// One range
inline FlashResult flashWrite(int address, const void *data, uint16_t size) {
  const FlashRange range = {address, data, size};
  return flashWrite(&range, 1);
}
