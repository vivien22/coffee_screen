// pass_cost.cpp: see pass_cost.h

#include "pass_cost.h"
#include "board.h"
#include "Adafruit_GFX.h"
#include "EEPROM.h"

static const size_t LONG_PASSES_KEPT = 12;

static bool charged = true;

// What was already paid of the windows and the blocks: the stubs only count them
static long windowsPaid = 0;
static int blocksPaid = 0;

static unsigned long passes = 0;
static bool inPass = false;
static double startMicros = 0;
static Pass current = {};
static Pass drawing = {};
static std::deque<Pass> longOnes;

static unsigned long second = 0;
static double longestSoFar = 0, longest = 0;

// The windows opened and the blocks written since the last call
static void payWindowsAndBlocks() {
  const long windows = screenTraffic().windows - windowsPaid;
  const int blocks = EEPROM.blockOps - blocksPaid;
  if (windows == 0 && blocks == 0) {
    return;
  }
  windowsPaid += windows;
  blocksPaid += blocks;
  current.windows += windows;
  current.flashBlocks += blocks;
  if (charged) {
    boardSpend(windows * WINDOW_MICROS + blocks * FLASH_BLOCK_MICROS);
  }
}

// Each pixel, just before it reaches the frame buffer
static void payPixel(int16_t, int16_t, uint16_t) {
  payWindowsAndBlocks();
  current.pixels++;
  if (charged) {
    boardSpend(PIXEL_MICROS);
  }
}

void passCostBegin() {
  pixelSent() = payPixel;
}

void passCostSkip() {
  windowsPaid = screenTraffic().windows;
  blocksPaid = EEPROM.blockOps;
}

void passStart() {
  inPass = true;
  startMicros = boardMicros();
  current = {(unsigned long)(startMicros / 1000), 0, 0, 0, 0};
}

void passEnd() {
  payWindowsAndBlocks();
  inPass = false;   // (the drawing is whole: a script that stops from here on sees what stays on the glass)
  boardSpend(PASS_MICROS);
  passes++;
  current.micros = boardMicros() - startMicros;

  if (current.pixels) {
    drawing = current;
  }
  if (current.micros >= LONG_PASS_MICROS) {
    longOnes.push_front(current);
    if (longOnes.size() > LONG_PASSES_KEPT) {
      longOnes.pop_back();
    }
  }

  const unsigned long now = (unsigned long)(boardMicros() / 1e6);
  if (now != second) {
    second = now;
    longest = longestSoFar;
    longestSoFar = 0;
  }
  if (current.micros > longestSoFar) {
    longestSoFar = current.micros;
  }
}

void passCostSet(bool on) { charged = on; }
bool passCostOn() { return charged; }

bool passHalfDrawn() { return inPass && current.pixels; }

unsigned long passCount() { return passes; }
const Pass &lastPass() { return current; }
const Pass &lastDrawing() { return drawing; }
double longestOfTheSecond() { return longest; }
const std::deque<Pass> &longPasses() { return longOnes; }
