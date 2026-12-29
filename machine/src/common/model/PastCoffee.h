/*
  PastCoffee: a coffee of the journal shown again at rest, as its result looked (asked by the user 2026-12-23): what a turn of the encoder
  to the left asks for.

  Plain data of the snapshot, filled by the control (control/PastCoffees) from the data flash and shown by the interface (ui/ScreenFeed).
  Its curve points into the buffers of the control, as model/PressureCurve.h says.
*/

#pragma once
#include <stdint.h>
#include "PressureCurve.h"
#include "Verdict.h"

struct PastCoffee {
  bool open = false;           // past coffees are being looked at: the turns go from one to another, a push of the encoder ends it
  bool ready = false;          // the one selected has been read: the values below are its own. Until then the screen keeps what it shows.
  uint8_t changes = 0;         // how many were read (wraps around): another count, another coffee to show
  uint8_t number = 0;          // its number in the journal (it wraps at 256)
  uint8_t profile = 0;         // the slot of the profile it ran, perhaps one this firmware does not know
  const char *name = nullptr;  // the name its line kept (the ESP32: the slot went to another profile since); null: the one of the slot
  bool grams = false;          // it was weighed by the scale: g, not ml
  bool endedOnTime = false;    // as the one of the snapshot: the tag TIME
  uint16_t volumeTenths = 0;   // in the cup, tenths of ml or of g, as its line of the journal has it
  uint16_t durationSeconds = 0;
  PressureCurve curve;         // its pressure, and the setpoint it followed
  Verdict verdict;             // slow, normal or fast
};
