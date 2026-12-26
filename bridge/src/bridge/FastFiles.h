// The files of the fast curves (FastCurve.h) kept in the flash: their names, and which one gives its place to a new one.
// A name is fast-<order>-<number>-<time>.txt: order counts the coffees kept (the clock may not be set, and the numbers of the journal wrap
// at 256), time is in seconds since 1970, or 0. No Arduino in it: tested on the PC (test/test_fast_files.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

static const int FAST_FILES_MAX = 10;
static const size_t FAST_BYTES_MAX = 250 * 1024;    // all of them together
static const size_t FAST_FREE_KEPT = 256 * 1024;    // left free in the flash, for the pending R4 image and the copy of the journal

struct FastFile {
  uint32_t order;
  int number;
  uint32_t time;
  size_t size;
};

static inline void fastFileName(char *name, size_t nameSize, const FastFile &file) {
  snprintf(name, nameSize, "/fast-%lu-%d-%lu.txt", (unsigned long)file.order, file.number, (unsigned long)file.time);
}

// The name of a file of the root, with or without its '/'. false: not a fast curve. The size is not told by the name.
static inline bool parseFastName(const char *name, FastFile &file) {
  if (*name == '/') {
    name++;
  }
  unsigned long order = 0, time = 0;
  int number = 0, end = 0;
  if (sscanf(name, "fast-%lu-%d-%lu.txt%n", &order, &number, &time, &end) != 3 || end == 0 || name[end] != '\0') {
    return false;
  }
  file.order = (uint32_t)order;
  file.number = number;
  file.time = (uint32_t)time;
  return true;
}

// The file to remove before one of `size` bytes is written for the coffee `number`, with `freeBytes` free in the flash; -1: none
// (there is room, or nothing left to remove). The one of the same number first, then the oldest.
static inline int fastToRemove(const FastFile *files, int count, int number, size_t size, size_t freeBytes) {
  int oldest = -1;
  size_t total = size;
  for (int i = 0; i < count; i++) {
    if (files[i].number == number) {
      return i;
    }
    total += files[i].size;
    if (oldest < 0 || files[i].order < files[oldest].order) {
      oldest = i;
    }
  }
  return count >= FAST_FILES_MAX || total > FAST_BYTES_MAX || freeBytes < size + FAST_FREE_KEPT ? oldest : -1;
}
