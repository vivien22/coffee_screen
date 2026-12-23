// journal_clear: erases the journal of the last extractions and their flow curves (EEPROM addresses 24 to 1004 and 1152 to 8063, storage/FlashMap.h) and nothing else: the
// settings, what the machine learned and the log of the restarts are not touched. Flash it with: pio run -e journal_clear -t upload, then flash the machine again:
// pio run -t upload. Needed once when the layout of the journal or of the curves changes (the old ones would be misread).
#include <Arduino.h>
#include <EEPROM.h>
#include "../../src/core/storage/Flash.h"
#include "../../src/core/storage/Journal.h"   // CURVE_AREA_END

// The data flash is erased and programmed one block of 1 KB at a time: those addresses are blanked block by block, one erase and
// program per block that holds something (EEPROM.update() byte by byte would be one block operation per byte: minutes).
static uint8_t blank[FLASH_BLOCK_BYTES];

void setup() {
  Serial.begin(115200);
  const uint32_t start = millis();
  while (!Serial && millis() - start < 3000) {
    delay(10);   // the USB serial of the R4: the message below is seen only if a monitor is open
  }
  delay(300);
  memset(blank, 0xFF, sizeof(blank));   // blank: an empty slot
  // The journal (the learned values are right after its block), then the curves, with their head
  const int areas[][2] = {{CURVE_HEAD_ADDRESS, JOURNAL_ADDRESS + 1 + JOURNAL_COUNT * (int)sizeof(JournalEntry)}, {CURVE_ADDRESS, CURVE_AREA_END}};
  for (const auto &area : areas) {
    for (int address = area[0]; address < area[1]; ) {
      const int toBlockEnd = FLASH_BLOCK_BYTES - address % FLASH_BLOCK_BYTES;   // up to the end of the block: ONE operation
      const int size = min(toBlockEnd, area[1] - address);
      flashWrite(address, blank, (uint16_t)size);
      address += size;
    }
  }
  Serial.println(F("JOURNAL CLEARED"));
}

void loop() {}
