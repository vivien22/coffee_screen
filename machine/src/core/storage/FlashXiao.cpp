// FlashXiao.cpp: Flash.h on the ESP32-S3: A STAND-IN, for the firmware to link. NOTHING IS KEPT: 8 KB of RAM, blank at every start, so the
// settings, what the machine learned and the journal are lost with each restart, although a write answers "written".
// The real storage is step 2 of the port (docs/ARCHITECTURE.md, section 7): not started, the owner decides about it.
#include "Flash.h"
#include <string.h>

static const uint16_t BYTES = 8 * FLASH_BLOCK_BYTES;   // as the data flash of the Nano R4
static const uint8_t BLANK = 0xFF;                     // an erased byte, as on a new board
static uint8_t memory[BYTES];

// Blank before the first use
static uint8_t *bytes() {
  static bool blank = false;
  if (!blank) {
    memset(memory, BLANK, sizeof(memory));
    blank = true;
  }
  return memory;
}

uint16_t flashLength() { return BYTES; }

uint8_t flashRead(int address) { return bytes()[address]; }

void flashGet(int address, void *data, uint16_t size) { memcpy(data, bytes() + address, size); }

FlashResult flashWrite(const FlashRange *ranges, uint8_t count) {
  for (uint8_t r = 0; r < count; r++) {
    memcpy(bytes() + ranges[r].address, ranges[r].data, ranges[r].size);
  }
  return {0, true};   // no block operation: there is no flash behind
}
