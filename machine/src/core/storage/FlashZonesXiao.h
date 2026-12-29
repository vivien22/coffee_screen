/*
  FlashZonesXiao: how the addresses of FlashMap.h are cut into zones on the ESP32-S3, where each zone is kept, and under which name. The only place
  that says it. FlashXiao.cpp stores each zone APART: writing one never touches another, so a line of the journal cannot cost the settings.

  The settings, what was learned and the causes of the starts have the addresses of the Nano R4: their code is the same on both. The lines of the journal
  have others, and the curves none: they are files of their own (JournalXiao.h). What the Nano R4 has there is NOWHERE here.

  To change the map: change FlashMap.h, then this table if a zone was added or moved to the other medium; the checks below refuse a hole, an
  overlap or a zone too long.
    - A zone whose SIZE has changed reads as blank (0xFF), never shifted: the others are kept.
    - A zone of the SAME size whose bytes mean something else is read as it was: change its marker (SETTINGS_MAGIC, LEARNED_SIGNATURE), as on
      the R4, or its name here (what was stored under the old one stays there, unused).
*/

#pragma once
#include "Flash.h"
#include "FlashMap.h"

static const int FLASH_BYTES = 8 * FLASH_BLOCK_BYTES;   // as the data flash of the Nano R4

enum FlashPlace : uint8_t {
  IN_NVS,       // small and precious: a write only adds the new value, a page is erased when it is full
  IN_LITTLEFS,  // the lines of the journal
  NOWHERE       // not used on this board: it reads as blank and refuses a write
};

struct FlashZone {
  int address;
  int end;              // the first address after it
  FlashPlace place;
  const char *name;     // the key in NVS (15 letters at most), the file in LittleFS
};

// The lines of the journal (JournalXiao.cpp): 50 of them, one more than between the addresses of the Nano R4
static const int LINES_ADDRESS = CURVE_ADDRESS;
static const int LINES_ZONE_SIZE = 1024;

static constexpr FlashZone FLASH_ZONES[] = {
  {BOOT_LOG_ADDRESS,   CURVE_HEAD_ADDRESS,                    IN_NVS,      "boots"},
  {CURVE_HEAD_ADDRESS, JOURNAL_AREA_END,                      NOWHERE,     "(R4: lines)"},
  {LEARNED_ADDRESS,    LEARNED_ADDRESS + LEARNED_ZONE_SIZE,   IN_NVS,      "learned"},
  {LINES_ADDRESS,      LINES_ADDRESS + LINES_ZONE_SIZE,       IN_LITTLEFS, "/journal.bin"},
  {LINES_ADDRESS + LINES_ZONE_SIZE, SETTINGS_ADDRESS,         NOWHERE,     "(R4: curves)"},
  {SETTINGS_ADDRESS,   SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE, IN_NVS,      "settings"},
};
static const uint8_t FLASH_ZONE_COUNT = sizeof(FLASH_ZONES) / sizeof(FLASH_ZONES[0]);
static const int FLASH_ZONE_MAX_BYTES = FLASH_BLOCK_BYTES;

// A zone of LittleFS written while the web server was using it: flashWrite() has answered "written", its bytes are read as such, and its file waits (FlashXiao.cpp)
enum FlashStore : uint8_t {
  FLASH_STORED,
  FLASH_BUSY,      // LittleFS is in use: to be asked again in a moment
  FLASH_REFUSED    // the medium says no
};
bool flashLate();              // a file waits
FlashStore flashWriteLate();   // writes it, one per call; at rest, or just before the pump starts

// From the zone `i` on, each one starts where the one before it ends (`from`), up to the end of the flash: no hole, no overlap
constexpr bool zonesFollow(int i, int from) {
  return i == FLASH_ZONE_COUNT ? from == FLASH_BYTES
                               : FLASH_ZONES[i].address == from && FLASH_ZONES[i].end > from && zonesFollow(i + 1, FLASH_ZONES[i].end);
}
constexpr bool zonesFit(int i) {
  return i == FLASH_ZONE_COUNT || ((FLASH_ZONES[i].place == NOWHERE || FLASH_ZONES[i].end - FLASH_ZONES[i].address <= FLASH_ZONE_MAX_BYTES) && zonesFit(i + 1));
}
static_assert(zonesFollow(0, 0), "the zones cover every address once, in their order");
static_assert(zonesFit(0), "a zone is not longer than the buffer it is written from");
