// FilesXiao.cpp: see FilesXiao.h

#include "FilesXiao.h"
#include <LittleFS.h>
#include <time.h>
#include "FlashGate.h"
#include "LogXiao.h"

FastCurve fastCurve;

static const char *const TEMP_FILE = "/fast.tmp";
static const size_t PIECE = 4096;   // one block of the file system

uint32_t clockSeconds() {
  const time_t now = time(nullptr);
  return now > 1700000000 ? (uint32_t)now : 0;
}

// (0 when the file system could not be made ready by the machine: nothing then fits)
size_t filesFree() {
  return LittleFS.totalBytes() - LittleFS.usedBytes();
}

int listFastFiles(FastFile *files) {
  int count = 0;
  File root = LittleFS.open("/");
  while (root && count < FAST_LISTED) {
    File file = root.openNextFile();
    if (!file) {
      break;
    }
    if (parseFastName(file.name(), files[count])) {
      files[count].size = file.size();
      count++;
    }
    file.close();
  }
  return count;
}

static void removeFastFile(FastFile *files, int &count, int index) {
  char name[64];
  fastFileName(name, sizeof(name), files[index]);
  LittleFS.remove(name);
  files[index] = files[--count];
}

bool makeRoom(size_t needed) {
  FastFile files[FAST_LISTED];
  int count = listFastFiles(files);
  while (count > 0 && filesFree() < needed) {
    if (!flashGate.open()) {
      return false;
    }
    int oldest = 0;
    for (int i = 1; i < count; i++) {
      if (files[i].order < files[oldest].order) {
        oldest = i;
      }
    }
    removeFastFile(files, count, oldest);
  }
  return true;
}

// ----- The curve being written: aside, then renamed, so that a restart leaves no half curve -----
static File writing;
static size_t written = 0;
static bool closed = false;   // whole and closed, only its name is missing
static FastFile added;

static void failed(const char *why) {
  if (writing) {
    writing.close();
  }
  LittleFS.remove(TEMP_FILE);
  logEvent("Flash: the fast curve of #%d is not kept (%s)", fastCurve.number(), why);
  fastCurve.done();
}

// true: there is room, and the file is open
static bool openCurve() {
  FastFile files[FAST_LISTED];
  int count = listFastFiles(files);
  added = {1, fastCurve.number(), clockSeconds(), fastCurve.textLength()};
  for (int i = 0; i < count; i++) {
    added.order = max(added.order, files[i].order + 1);
  }
  const int remove = fastToRemove(files, count, added.number, added.size, filesFree());
  if (remove >= 0) {
    removeFastFile(files, count, remove);   // one per step; the next step looks again
    return false;
  }
  if (filesFree() < added.size + FAST_FREE_KEPT) {
    failed("flash full");
    return false;
  }
  writing = LittleFS.open(TEMP_FILE, "w");
  written = 0;
  if (!writing) {
    failed("not opened");
  }
  return (bool)writing;
}

// Two steps, the gate looked at before each: the close writes, and takes its time
static void closeCurve() {
  if (!closed) {
    writing.close();
    closed = true;
    return;
  }
  closed = false;
  // The last bytes go to the flash at the close, which tells no error: the size of the file does
  File kept = LittleFS.open(TEMP_FILE, "r");
  const bool whole = kept && kept.size() == added.size;
  kept.close();
  char name[64];
  fastFileName(name, sizeof(name), added);
  if (!whole || !LittleFS.rename(TEMP_FILE, name)) {
    failed("not written");
    return;
  }
  fastCurve.done();
}

void filesUpdate() {
  if (!fastCurve.ready() || !flashGate.open()) {
    return;
  }
  if (closed) {
    closeCurve();
    return;
  }
  if (!writing) {
    openCurve();
    return;
  }
  const size_t piece = min(added.size - written, PIECE);
  if (piece == 0) {
    closeCurve();
  } else if (writing.write(reinterpret_cast<const uint8_t *>(fastCurve.text()) + written, piece) != piece) {
    failed("write refused");
  } else {
    written += piece;
  }
}
