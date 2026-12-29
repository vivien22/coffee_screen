/*
  I2cPort: the transactions of the I2C bus of the XIAO (GPIO 40 / 41, 100 kHz), each bounded, and the recovery of a stuck bus. Called by the task of the
  bus only (I2cTask.cpp).

  The functions under the Wire class (esp32-hal-i2c.h) and not Wire: they tell a timeout from a missing acknowledge, and take the caller's own buffers.

  THE TIME LIMIT of the core 2.0.17 (ESP-IDF 4.4.7; read in the disassembly of its libdriver.a, 2026-12-28, and in the sources) is not the one given to
  Wire.setTimeOut(): i2c_master_cmd_begin() waits 1000 ms at least for an interrupt of the peripheral, whatever it is asked (Espressif corrected it in April
  2024, after this version). What ends a transaction earlier is the time limit
  of the PERIPHERAL (SCL that does not move), which the core sets to its maximum: it is set here to 3.3 ms, and turned on again before each transaction (the reset below turns it off). The driver resets the peripheral
  by itself after a timeout. A module that does not acknowledge ends the transaction at once.
  LEFT: a peripheral that gives no interrupt at all would hold the task for 1 s. The loop does not wait for it (REQUEST_WAIT_MS, WindowSilence, lost()),
  and ends that sleep (i2cPortStuck(), BusWatch.h).
*/

#pragma once
#include <stdint.h>

void i2cPortOpen();
bool i2cPortWrite(uint8_t address, const uint8_t *data, uint8_t length);
bool i2cPortRead(uint8_t address, uint8_t *data, uint8_t length);
bool i2cPortReadRegister(uint8_t address, uint8_t reg, uint8_t *data, uint8_t length);   // one transaction, with a repeated start
bool i2cPortStuck(uint32_t now);   // called by the LOOP, in every pass. true: the task sleeps in a transaction that will not end by itself
uint16_t i2cPortRecoveries();      // of the bus held by a module, and of the transactions ended by the loop
