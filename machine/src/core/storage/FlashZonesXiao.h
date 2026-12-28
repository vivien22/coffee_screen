/*
  FlashZonesXiao: how the addresses of FlashMap.h are cut into zones on the ESP32-S3, where each zone is kept, and under which name. The only place
  that says it. FlashXiao.cpp stores each zone APART: writing one never touches another, so a curve cannot cost the settings.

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
  IN_LITTLEFS   // the journal
};

struct FlashZone {
  int address;
  int end;              // the first address after it
  FlashPlace place;
  const char *name;     // the key in NVS (15 letters at most), the file in LittleFS
};

// The curves, a file per block of 1 KB: what Journal::stepCurve() writes at once is in one block, so in one file
constexpr int curvesFrom(int block) {
  return block * FLASH_BLOCK_BYTES > CURVE_ADDRESS ? block * FLASH_BLOCK_BYTES : CURVE_ADDRESS;
}
constexpr int curvesTo(int block) {
  return (block + 1) * FLASH_BLOCK_BYTES < CURVE_AREA_END ? (block + 1) * FLASH_BLOCK_BYTES : CURVE_AREA_END;
}

static constexpr FlashZone FLASH_ZONES[] = {
  {BOOT_LOG_ADDRESS,   CURVE_HEAD_ADDRESS,                    IN_NVS,      "boots"},
  {CURVE_HEAD_ADDRESS, JOURNAL_AREA_END,                      IN_LITTLEFS, "/journal.bin"},    // the lines, and the address of the newest curve
  {LEARNED_ADDRESS,    LEARNED_ADDRESS + LEARNED_ZONE_SIZE,   IN_NVS,      "learned"},
  {curvesFrom(1),      curvesTo(1),                           IN_LITTLEFS, "/curves_1.bin"},
  {curvesFrom(2),      curvesTo(2),                           IN_LITTLEFS, "/curves_2.bin"},
  {curvesFrom(3),      curvesTo(3),                           IN_LITTLEFS, "/curves_3.bin"},
  {curvesFrom(4),      curvesTo(4),                           IN_LITTLEFS, "/curves_4.bin"},
  {curvesFrom(5),      curvesTo(5),                           IN_LITTLEFS, "/curves_5.bin"},
  {curvesFrom(6),      curvesTo(6),                           IN_LITTLEFS, "/curves_6.bin"},
  {curvesFrom(7),      curvesTo(7),                           IN_LITTLEFS, "/curves_7.bin"},
  {SETTINGS_ADDRESS,   SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE, IN_NVS,      "settings"},
};
static const uint8_t FLASH_ZONE_COUNT = sizeof(FLASH_ZONES) / sizeof(FLASH_ZONES[0]);
static const int FLASH_ZONE_MAX_BYTES = FLASH_BLOCK_BYTES;

// From the zone `i` on, each one starts where the one before it ends (`from`), up to the end of the flash: no hole, no overlap
constexpr bool zonesFollow(int i, int from) {
  return i == FLASH_ZONE_COUNT ? from == FLASH_BYTES
                               : FLASH_ZONES[i].address == from && FLASH_ZONES[i].end > from && zonesFollow(i + 1, FLASH_ZONES[i].end);
}
constexpr bool zonesFit(int i) {
  return i == FLASH_ZONE_COUNT || (FLASH_ZONES[i].end - FLASH_ZONES[i].address <= FLASH_ZONE_MAX_BYTES && zonesFit(i + 1));
}
static_assert(zonesFollow(0, 0), "the zones cover every address once, in their order");
static_assert(zonesFit(0), "a zone is not longer than the buffer it is written from");
