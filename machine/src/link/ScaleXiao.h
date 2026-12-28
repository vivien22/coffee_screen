/*
  ScaleXiao: the Bluetooth scale (Timemore Dot) held by the machine itself, with the library of the bridge (bridge/lib/TimemoreDot).

  A task of its own, on the core of the radio (0), runs the connection: TimemoreDot::update() blocks for seconds while it connects. The main loop only
  takes what has arrived (takeBattery(), takeWeight(): a copy under a lock of a few instructions) and leaves a request (tare()). So a scale that is off,
  far, or that fails to connect costs the loop nothing.

  The flash: the pairing with a NEW scale writes its keys in NVS, and a write there stops both cores. So the search only starts at rest, and without any
  scale paired yet the connection waits for a moment at rest too. With one already paired it comes back whenever it can, in the middle of a coffee too, as with the
  bridge.
*/

#pragma once
#include <stdint.h>

void scaleBegin();                          // starts the task; the radio starts there
bool scaleTakeBattery(uint8_t &percent);    // the main loop only, like the two below; at every pass, before the weight
bool scaleTakeWeight(float &grams);
void scaleTare();
