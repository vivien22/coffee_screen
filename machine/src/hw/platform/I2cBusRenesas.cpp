// I2cBusRenesas.cpp: see I2cBus.h

#include "I2cBus.h"
#include <Arduino.h>
#include <Wire.h>

static const uint16_t SCL_MASK = 1u << 1;   // D0 = P301
static const uint16_t SDA_MASK = 1u << 2;   // D1 = P302
static const uint32_t TIMEOUT_US = 5000;    // a transaction takes about 0.3 ms: not over after this, it is given up
static const uint32_t HALF_US = 30;         // half a clock period of the recovery, made by hand

static TwoWire bus(0, 1);                   // SCL = D0, SDA = D1: the simple I2C of SCI2
static uint16_t recoveries = 0;

static bool isHigh(uint16_t mask) { return R_PORT3->PIDR & mask; }
static void half() { delayMicroseconds(HALF_US); }

// A line by hand, the peripheral closed: pulled to 0, or released with its pull-up
static void low(uint8_t pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
  half();
}

static void release(uint8_t pin) {
  pinMode(pin, INPUT_PULLUP);
  half();
}

// Opens the peripheral (100 kHz). Also used to start again after a transaction that failed.
static void openBus() {
  bus.begin();
  bus.setWireTimeout(TIMEOUT_US);

  // The core leaves the pins of an SCI I2C as push-pull outputs: the R4 and the module would drive the lines against each other
  // (wrong values read, 2026-12-03). Open drain is set here. The internal pull-ups do not hold the lines then: external ones are
  // needed (10 k to 5 V).
  const uint32_t config = IOPORT_CFG_PERIPHERAL_PIN | IOPORT_PERIPHERAL_SCI0_2_4_6_8 | IOPORT_CFG_PULLUP_ENABLE
                          | IOPORT_CFG_NMOS_ENABLE;
  R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_03_PIN_01, config);
  R_IOPORT_PinCfg(&g_ioport_ctrl, BSP_IO_PORT_03_PIN_02, config);
}

// The module holds SDA (a clock lost in the middle of a byte): clocks until it lets it go, then a stop
static void freeBus() {
  recoveries++;
  bus.end();
  release(1);
  for (uint8_t i = 0; i < 9 && !isHigh(SDA_MASK); i++) {
    low(0);
    release(0);
  }
  low(0);
  low(1);
  release(0);
  release(1);
  openBus();
}

// False if a line stays at 0 (module without its 5 V, no pull-up): nothing is sent then, it would only wait for the timeout
static bool busIsFree() {
  if (!isHigh(SDA_MASK)) {
    freeBus();
  }
  return isHigh(SDA_MASK) && isHigh(SCL_MASK);
}

void i2cBusBegin() { openBus(); }

uint16_t i2cBusRecoveries() { return recoveries; }

bool i2cBusWrite(uint8_t address, const uint8_t *data, uint8_t length) {
  if (!busIsFree()) {
    return false;
  }
  bus.beginTransmission(address);
  bus.write(data, length);
  const bool ok = bus.endTransmission() == 0;
  if (!ok) {
    openBus();   // the peripheral may still be in the middle of the transaction that failed
  }
  return ok;
}

bool i2cBusRead(uint8_t address, uint8_t *data, uint8_t length) {
  if (!busIsFree()) {
    return false;
  }
  if (bus.requestFrom(address, (size_t)length) != length) {
    openBus();
    return false;
  }
  for (uint8_t i = 0; i < length; i++) {
    data[i] = (uint8_t)bus.read();
  }
  return true;
}
