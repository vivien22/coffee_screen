/*
  PastCoffee: a coffee of the journal shown again at rest, as its result looked (asked by the user 2026-12-23): what a turn of the encoder
  to the left asks for.

  Plain data of the snapshot, filled by the control (control/PastCoffees) from the data flash and shown by the interface (ui/ScreenFeed).
  Its curves point into the buffers of the control, as model/PressureCurve.h says.
*/

#pragma once
#include <stdint.h>
#include "PressureCurve.h"

struct PastCoffee {
  bool open = false;           // past coffees are being looked at: the turns go from one to another, a push of the encoder ends it
  bool ready = false;          // the one selected has been read: the values below are its own. Until then the screen keeps what it shows.
  uint8_t changes = 0;         // how many were read (wraps around): another count, another coffee to show
  bool grams = false;          // it was weighed by the scale: g, not ml
  uint16_t volume = 0;         // in the cup, as its line of the journal has it (whole ml or g)
  uint16_t durationSeconds = 0;
  PressureCurve curve;         // its pressure...
  PressureCurve previous;      // ...and the one of the coffee before it, the grey area; empty: none
};
