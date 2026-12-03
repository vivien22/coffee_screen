/*
  DimmerBus: the I2C bus of the pump dimmer, the HARDWARE I2C of D0 (SCL, blue wire) and D1 (SDA, yellow wire): the simple I2C of SCI2
  at 100 kHz, through the Wire class of the core (a software I2C until 2026-12-03). Board specific (DimmerBusRenesas.cpp); the host
  tests have their own (test/stubs/ArduinoStubs.cpp).

  Open drain, set by hand after the core has opened the bus. EXTERNAL PULL-UPS ARE NEEDED on both lines (10 k to 5 V tested).
  Each function is ONE transaction: about 0.3 ms, 5 ms at most when it does not end (the bus is then opened again).
*/

#pragma once

#include <stdint.h>

void dimmerBusBegin();

// Start, address + write, the bytes, stop. True if everything was acknowledged.
bool dimmerBusWrite(const uint8_t *data, uint8_t length);

// Start, address + read, one byte, stop. -1 if the module did not acknowledge or a line stayed at 0.
int dimmerBusRead();

// How many times SDA was held at 0 before a transaction (9 clocks and a stop are then sent to free it)
uint16_t dimmerBusRecoveries();
