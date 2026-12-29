/*
  FileRoom: how much of the file system of the ESP32 an app may take. The files of the machine come first: whatever the app, there is always room for 50 curves
  of the longest coffee, every profile at its longest, the lines of the journal, and the copy of each that is written before it takes its place. So none of them is
  ever refused because of an APK, even one received while the journal is still empty.

  No Arduino file here: test/test_link_upload.cpp.
*/

#pragma once
#include <stddef.h>
#include "../core/storage/CurveFile.h"
#include "../core/storage/Journal.h"
#include "../core/storage/ProfileFilesXiao.h"

static const size_t FILE_BLOCK = 4096;   // of LittleFS: a file takes whole ones, and it keeps some addresses in each

constexpr size_t fileBlocks(size_t size) { return size / (FILE_BLOCK - 32) + 1; }

static const size_t FOLDER_BLOCKS = 32;   // the names and the sizes, two blocks at least for each step the folder has grown
static const size_t MACHINE_BLOCKS = (JOURNAL_COUNT + 1) * fileBlocks(CURVE_FILE_MAX) + (PROFILE_PLACES + 1) * fileBlocks(PROFILE_TEXT_MAX) + 2 * fileBlocks(1024 + 12) +
                                     FOLDER_BLOCKS;
static const size_t MACHINE_FILES_ROOM = MACHINE_BLOCKS * FILE_BLOCK;

// The longest app that may be written now, the old one removed. used: what the files take, as LittleFS counts it
inline size_t appRoom(size_t total, size_t used) {
  if (total <= MACHINE_FILES_ROOM || total <= used) {
    return 0;
  }
  const size_t left = total - used;
  const size_t most = total - MACHINE_FILES_ROOM;   // (what the machine has written already is part of its room)
  return left < most ? left : most;
}
