// pass_cost: how long the board would have been busy. The PC draws a whole screen in no time; here each pixel, each window and each block of the
// data flash takes its time on the clock of the board, while it is done: a drawing is seen coming, and what the machine does meanwhile
// (an edge of the encoder, the next step of a fade) falls where it would.
//
// GUESSES, to be calibrated on the machine (command p of its console: "ring" and "screen" of the line TASKS). They come from two times
// measured on the board (docs/DECISIONS.md, 2026-12-23) and from the pixels and windows the same drawings send here:
//     the whole ring:                         6496 pixels, 480 windows    30 ms
//     the ring erased and the three rows:    22429 pixels, 667 windows    62 ms
// hence 1.5 us and 42 us. Two checks: 16 bits at the 24 MHz the driver asks for are 0.7 us, and the pass of 60 ms seen when the arc
// went back (erased, then its circle and its segments drawn) is 61 ms with them.
// What the processor computes is in them on average only: a drawing that computes a lot (the graph of the pressure, the icons) is longer
// on the board than here.

#pragma once
#include <deque>

static const double PIXEL_MICROS = 1.5;
static const double WINDOW_MICROS = 42;
static const double PASS_MICROS = 400;            // GUESS: a pass that draws nothing, "well under 1 ms" in docs/ARCHITECTURE.md
static const double FLASH_BLOCK_MICROS = 50000;   // about 50 ms, docs/ARCHITECTURE.md

static const double LONG_PASS_MICROS = 20000;     // from this long, a pass is kept in the list of the long ones

struct Pass {
  unsigned long at;   // when it began, ms
  double micros;
  long pixels, windows;
  int flashBlocks;
};

// Call once: from then on what is drawn takes its time
void passCostBegin();

// What was done up to now takes no time (between two boards)
void passCostSkip();

// The two ends of a pass of the loop
void passStart();
void passEnd();

// false: drawing and writing take no time at all (only PASS_MICROS is left)
void passCostSet(bool on);
bool passCostOn();

bool passHalfDrawn();   // in a pass that has begun to draw: what it sent up to now is not what stays on the glass
unsigned long passCount();
const Pass &lastPass();
const Pass &lastDrawing();               // the last pass that drew something
double longestOfTheSecond();             // micros, over the last whole second of the board
const std::deque<Pass> &longPasses();    // the last ones, the most recent first
