/*
  FlashMap: where everything is in the data flash of the R4 (8192 bytes, in blocks of 1 KB). The picture of every byte is
  docs/flash_map.html, made by tools/mapping/flash_map.sh from what the firmware really writes (test/test_flash_map.cpp).

  A write erases and programs a WHOLE block, and a power cut during it can lose the block. So what is written after every extraction
  (its line, what it taught) is kept away from what the user set, which is only written when it is changed. The curves are the
  exception: their ring shares the blocks 1 and 7 (CURVES_IN_SETTINGS_BLOCK below):

    block 0     0 .. 16       the log of the restarts (storage/BootLog.h), written once per start
                17 .. 21      free
                22 .. 23      the address of the newest curve (the head of the chain, storage/Journal.h)
                24 .. 1004    the journal: its next slot, then its entries, one written per extraction
                1005 .. 1023  free
    block 1     1024 .. 1151  what the machine LEARNED (storage/SettingsStore.h), written after an extraction
    blocks 1-7  1152 .. 8063  the curves of the journal, a ring: a block is written once in several extractions
    block 7     8064 .. 8191  the SETTINGS (storage/SettingsStore.h), written when one is changed

  Nothing else is in the data flash: a new value takes a free place of its zone, and test_flash_map fails if two values share a byte.
*/

#pragma once

static const int BOOT_LOG_ADDRESS = 0;

static const int CURVE_HEAD_ADDRESS = 22;      // 2 bytes
static const int JOURNAL_ADDRESS = 24;         // the next slot (1 byte), then the entries
static const int JOURNAL_AREA_END = 1024;      // the entries stay in the first block: an entry and the next slot are one operation

static const int LEARNED_ADDRESS = 1024;
static const int LEARNED_ZONE_SIZE = 128;

static const int CURVE_ADDRESS = LEARNED_ADDRESS + LEARNED_ZONE_SIZE;   // 1152
static const int CURVE_AREA_END = 8064;

static const int SETTINGS_ADDRESS = CURVE_AREA_END;
static const int SETTINGS_ZONE_SIZE = 128;

// The ring of the curves enters the block of the settings (7168 .. 8063) and the one of the learned values (1152 .. 2047): the curve
// of an extraction that falls there erases and programs that block, and a power cut at that moment loses the settings (or what was
// learned). Known and ACCEPTED on the R4 by the user (2026-12-22), who does not accept it on the ESP32: there the addresses are the same,
// but each zone is stored apart (storage/FlashZonesXiao.h, to be changed with this map). test_machine (flashOfManyExtractions) follows every write of whole extractions and allows this one only.
static const bool CURVES_IN_SETTINGS_BLOCK = CURVE_AREA_END > SETTINGS_ADDRESS / 1024 * 1024;

static_assert(SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE == 8192, "the settings end the data flash");
static_assert(LEARNED_ADDRESS / 1024 == (LEARNED_ADDRESS + LEARNED_ZONE_SIZE - 1) / 1024, "the learned values are in ONE block");
static_assert(SETTINGS_ADDRESS / 1024 == (SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE - 1) / 1024, "the settings are in ONE block");
static_assert(LEARNED_ADDRESS / 1024 != SETTINGS_ADDRESS / 1024 && LEARNED_ADDRESS >= JOURNAL_AREA_END,
              "what every extraction writes (its line, what it taught) is not in the block of the settings");
