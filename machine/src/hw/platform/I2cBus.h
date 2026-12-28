/*
  I2cBus: the I2C bus of the machine, the HARDWARE I2C of D0 (SCL, blue wire) and D1 (SDA, yellow wire): the simple I2C of SCI2
  at 100 kHz, through the Wire class of the core. Two modules are on it: the pump dimmer (drivers/PumpDimmer.h) and the water level
  sensor of the tank (drivers/WaterLevel.h). Board specific (I2cBusRenesas.cpp); the host tests have their own (test/stubs/ArduinoStubs.cpp).

  Open drain, set by hand after the core has opened the bus. EXTERNAL PULL-UPS ARE NEEDED on both lines (10 k to 5 V tested).
  Each function is ONE transaction: about 0.3 ms, 5 ms at most when it does not end (the bus is then opened again).
  On the XIAO ESP32-S3 (xiao_s3/I2cTask.cpp) the pins are GPIO 40 / 41, without Wire, and a transaction first waits for its slot: some ms, 20 at most.
  ONE transaction per pass of the loop, whoever makes it: the dimmer first (MachineControl::updateDimmer()).
*/

#pragma once

#include <stdint.h>

void i2cBusBegin();

// Start, address + write, the bytes, stop. True if everything was acknowledged.
bool i2cBusWrite(uint8_t address, const uint8_t *data, uint8_t length);

// Start, address + read, the bytes, stop. False (nothing is written in data) if the module did not acknowledge or a line stayed at 0.
bool i2cBusRead(uint8_t address, uint8_t *data, uint8_t length);

// How many times SDA was held at 0 before a transaction (9 clocks and a stop are then sent to free it)
uint16_t i2cBusRecoveries();
