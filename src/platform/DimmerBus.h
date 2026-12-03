/*
  DimmerBus: the I2C bus of the pump dimmer, a SOFTWARE I2C on D1 (SDA, yellow wire) and D0 (SCL, blue wire). These are the roles of the
  hardware I2C of the two pins (SCI2), not used yet. Board specific (DimmerBusRenesas.cpp); the host tests have their own
  (test/stubs/ArduinoStubs.cpp).

  Open drain: a line is pulled to 0 or released, never driven to 1. The internal pull-ups of the R4 are on; 4.7 to 10 k to 5 V on both
  lines are advised. The timing is the one tested on 2026-11-29 with the pump running (about 15 kHz).
  Each function is ONE transaction: about 1 to 2 ms, and a few ms at most when SCL stays at 0 (the transaction is then given up).
*/

#pragma once

#include <stdint.h>

void dimmerBusBegin();

// Start, address + write, the bytes, stop. True if everything was acknowledged.
bool dimmerBusWrite(const uint8_t *data, uint8_t length);

// Start, address + read, one byte, stop. -1 if the module did not acknowledge or SCL stayed at 0.
int dimmerBusRead();

// How many times SDA was held at 0 before a transaction (9 clocks and a stop are then sent to free it)
uint16_t dimmerBusRecoveries();
