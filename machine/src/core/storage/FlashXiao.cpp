/*
  FlashXiao.cpp: Flash.h on the ESP32-S3. NOT TRIED ON A BOARD YET.

  The 8 KB are a copy in RAM, filled at the first use; every read is from it. They are stored zone by zone (FlashZonesXiao.h), in NVS or in
  LittleFS (platform/xiao_s3/FlashMedium.h). A write stores each zone that changes, whole, THEN changes the copy: what is read is always what a
  restart would find, and a zone that could not be stored stays as it was.

  A zone in LittleFS is a file: a header (FileHeader), then its bytes. The new file is written under another name, read back, then renamed over the
  old one: a power cut leaves the old one or the new one.
  A zone that is missing, damaged or of another size reads as blank (0xFF), the others are kept. One of the Nano R4 only (NOWHERE) is always blank.

  The web server uses LittleFS too. When it does at the moment of a write (FileLock.h), the loop does not wait: the bytes go to the copy at once and the zone is
  LATE, its file written by flashWriteLate() as soon as it can be. That is the one case where a restart would find less than what is read. Several writes that come
  meanwhile are one file in the end, so nothing is written twice nor out of order. A write REFUSED by the medium is another thing: it changes nothing.

  One loop only calls this: nothing here is made for two tasks.
*/
#include "Flash.h"
#include "../../hw/platform/Perf.h"
#include "../../hw/platform/xiao_s3/FileLock.h"
#include "../../hw/platform/xiao_s3/FlashMedium.h"
#include "Crc32.h"
#include "FlashZonesXiao.h"
#include <string.h>

static const uint8_t BLANK = 0xFF;                      // an erased byte, as on a new board
static const char *const TEMP_FILE = "/zone.tmp";       // one for all: a zone is written at a time

static uint8_t copy[FLASH_BYTES];
static bool loaded = false;

// The last write of the zone was refused, after which the flash may hold the old bytes or the new ones: the next write of the zone
// stores it even if it asks for the bytes of the copy
static bool unsure[FLASH_ZONE_COUNT];

// The copy of the zone is ahead of its file, because LittleFS was in use
static bool late[FLASH_ZONE_COUNT];

// ------------------------------------------------------------
// A zone in LittleFS

struct FileHeader {
  uint32_t magic;
  uint32_t size;   // of the zone, without the header
  uint32_t crc;    // of its bytes
};
static const uint32_t FILE_MAGIC = 0x314E4F5AUL;   // "ZON1": change it with the header

struct ZoneFile {
  FileHeader header;
  uint8_t bytes[FLASH_ZONE_MAX_BYTES];
};
static_assert(sizeof(ZoneFile) == sizeof(FileHeader) + FLASH_ZONE_MAX_BYTES, "the file is written as it is in RAM, without a hole");

static ZoneFile zoneFile;    // the one being written or read (static: too long for a stack)
static ZoneFile readBack;

static int sizeOf(const FlashZone &zone) { return zone.end - zone.address; }

// The file `name` holds this zone, whole; its bytes are then in file.bytes
static bool readZoneFile(const char *name, int size, ZoneFile &file) {
  const size_t length = sizeof(FileHeader) + size;
  return flashMedium().readFile(name, &file, length) == length && file.header.magic == FILE_MAGIC && file.header.size == (uint32_t)size &&
         file.header.crc == crc32(file.bytes, size);
}

// zoneFile.bytes, in place of the file of the zone
static FlashStore writeZoneFile(const char *name, int size) {
  const FileTry files;
  if (!files.mine()) {
    return FLASH_BUSY;
  }
  FlashMedium &medium = flashMedium();
  const size_t length = sizeof(FileHeader) + size;
  zoneFile.header = {FILE_MAGIC, (uint32_t)size, crc32(zoneFile.bytes, size)};

  const bool whole = medium.writeFile(TEMP_FILE, &zoneFile, length) && readZoneFile(TEMP_FILE, size, readBack) &&
                     memcmp(&zoneFile, &readBack, length) == 0;
  if (whole && medium.renameFile(TEMP_FILE, name)) {
    return FLASH_STORED;
  }
  medium.removeFile(TEMP_FILE);
  return FLASH_REFUSED;
}

// ------------------------------------------------------------
// The zones

static void loadZone(const FlashZone &zone) {
  const int size = sizeOf(zone);
  if (zone.place == NOWHERE) {
    memset(copy + zone.address, BLANK, size);
    return;
  }
  const bool found = zone.place == IN_NVS ? flashMedium().readValue(zone.name, zoneFile.bytes, size) == (size_t)size
                                          : readZoneFile(zone.name, size, zoneFile);
  if (found) {
    memcpy(copy + zone.address, zoneFile.bytes, size);
  } else {
    memset(copy + zone.address, BLANK, size);
  }
}

// The copy, loaded before its first use. No global object reads it in its constructor (test_machine_r4 checks it): the first use is in setup().
static uint8_t *bytes() {
  if (!loaded) {
    loaded = true;
    flashMedium().begin();
    flashMedium().removeFile(TEMP_FILE);   // left by a power cut during a write
    for (uint8_t i = 0; i < FLASH_ZONE_COUNT; i++) {
      loadZone(FLASH_ZONES[i]);
      unsure[i] = late[i] = false;
    }
  }
  return copy;
}

static bool touches(const FlashZone &zone, const FlashRange *ranges, uint8_t count) {
  for (uint8_t r = 0; r < count; r++) {
    if (ranges[r].size > 0 && ranges[r].address < zone.end && ranges[r].address + ranges[r].size > zone.address) {
      return true;
    }
  }
  return false;
}

// zoneFile.bytes = the zone as it is, with the ranges over it
static void buildZone(const FlashZone &zone, const FlashRange *ranges, uint8_t count) {
  memcpy(zoneFile.bytes, copy + zone.address, sizeOf(zone));
  for (uint8_t r = 0; r < count; r++) {
    const int from = ranges[r].address > zone.address ? ranges[r].address : zone.address;
    const int rangeEnd = ranges[r].address + ranges[r].size;
    const int to = rangeEnd < zone.end ? rangeEnd : zone.end;
    if (from < to) {
      memcpy(zoneFile.bytes + (from - zone.address), (const uint8_t *)ranges[r].data + (from - ranges[r].address), to - from);
    }
  }
}

// zoneFile.bytes, in the flash
static FlashStore storeZone(const FlashZone &zone) {
  PerfScope scope(PERF_FLASH);
  const int size = sizeOf(zone);
  if (zone.place == IN_NVS) {
    return flashMedium().writeValue(zone.name, zoneFile.bytes, size) ? FLASH_STORED : FLASH_REFUSED;
  }
  return writeZoneFile(zone.name, size);
}

// ------------------------------------------------------------
// Flash.h

uint16_t flashLength() { return FLASH_BYTES; }

uint8_t flashRead(int address) { return bytes()[address]; }

void flashGet(int address, void *data, uint16_t size) { memcpy(data, bytes() + address, size); }

FlashResult flashWrite(const FlashRange *ranges, uint8_t count) {
  uint8_t *stored = bytes();
  FlashResult result = {0, true};

  for (uint8_t i = 0; i < FLASH_ZONE_COUNT; i++) {
    const FlashZone &zone = FLASH_ZONES[i];
    if (!touches(zone, ranges, count)) {
      continue;
    }
    if (zone.place == NOWHERE) {
      result.written = false;
      continue;
    }
    buildZone(zone, ranges, count);
    if (!unsure[i] && memcmp(zoneFile.bytes, stored + zone.address, sizeOf(zone)) == 0) {
      continue;
    }
    const FlashStore store = storeZone(zone);
    if (store == FLASH_REFUSED) {
      unsure[i] = true;
      result.written = false;   // the zones after it are written all the same
      continue;
    }
    memcpy(stored + zone.address, zoneFile.bytes, sizeOf(zone));
    late[i] = store == FLASH_BUSY;
    if (store == FLASH_STORED) {
      unsure[i] = false;
      result.operations++;
    }
  }
  return result;
}

// ------------------------------------------------------------
// FlashZonesXiao.h

bool flashLate() {
  for (const bool zone : late) {
    if (zone) {
      return true;
    }
  }
  return false;
}

FlashStore flashWriteLate() {
  for (uint8_t i = 0; i < FLASH_ZONE_COUNT; i++) {
    if (!late[i]) {
      continue;
    }
    memcpy(zoneFile.bytes, copy + FLASH_ZONES[i].address, sizeOf(FLASH_ZONES[i]));
    const FlashStore store = storeZone(FLASH_ZONES[i]);
    if (store == FLASH_STORED) {
      late[i] = unsure[i] = false;
    }
    return store;
  }
  return FLASH_STORED;
}
