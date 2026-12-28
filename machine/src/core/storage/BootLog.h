/*
  BootLog: why the board restarted, for the last BOOT_LOG_COUNT starts, kept in the EEPROM (a restart cannot be looked at while it
  happens: powered by a phone, or by nothing at all a moment later). One block operation for each start, done later by the
  StorageScheduler (BOOT_LOG_WRITE_DELAY_MS: a board that restarts in a loop does not wear the block). The serial command p prints
  them, the last one first, e.g. "BOOT watchdog, power-on, power-on".
*/

#pragma once
#include <Arduino.h>
#include "FlashMap.h"

// At BOOT_LOG_ADDRESS (storage/FlashMap.h): [signature][causes, the last first][their traces]; journal_clear leaves it alone
static const uint8_t BOOT_LOG_COUNT = 8;

// Keeps the cause of this start and the trace left before it (platformResetCause(), platformTraceRead(), platform/Platform.h), in RAM.
// Call it once, at start-up, before the first platformTrace().
void bootLogRecord(uint8_t cause, uint8_t trace);

// The start is not written yet; bootLogWrite() writes it (one block operation). false: it could not be written, it still waits
bool bootLogPending();
bool bootLogWrite();

// Prints the line "BOOT <cause>, <cause>..."; a restart by the watchdog says where: "watchdog (in screen, last command j)"
void bootLogPrint();

// The same line as text, cut to the size (BOOT_LOG_TEXT_SIZE holds the longest one): for the page /log of the ESP32
static const size_t BOOT_LOG_TEXT_SIZE = 480;
void bootLogText(char *text, size_t size);
