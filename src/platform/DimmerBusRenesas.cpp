// DimmerBusRenesas.cpp: see DimmerBus.h

#include "DimmerBus.h"
#include <Arduino.h>

static const uint8_t ADDRESS = 0x50;
// The same pin roles as the hardware I2C of these pins (SCI2), so that it can be tried without touching the wires
static const uint16_t SDA_MASK = 1u << 2;   // D1 = P302
static const uint16_t SCL_MASK = 1u << 1;   // D0 = P301
static const uint32_t HALF_US = 30;         // half a clock period
static const uint32_t STUCK_US = 3000;      // SCL released and still at 0 after this: the transaction is given up

static bool stuck = false;
static uint16_t recoveries = 0;

static void low(uint16_t mask) { R_PORT3->PDR |= mask; }                 // output, and an output of these pins is a 0
static void release(uint16_t mask) { R_PORT3->PDR &= (uint16_t)~mask; }  // input with its pull-up
static bool isHigh(uint16_t mask) { return R_PORT3->PIDR & mask; }
static void half() { delayMicroseconds(HALF_US); }

void dimmerBusBegin() {
  pinMode(0, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  R_PORT3->PODR &= (uint16_t)~(SDA_MASK | SCL_MASK);
}

uint16_t dimmerBusRecoveries() { return recoveries; }

// SCL released, then waits for it to be at 1 (the module may hold it)
static void clockUp() {
  release(SCL_MASK);
  if (stuck) {
    return;   // this transaction has already failed: no more waiting
  }
  const uint32_t start = micros();
  while (!isHigh(SCL_MASK)) {
    if (micros() - start > STUCK_US) {
      stuck = true;
      return;
    }
  }
  half();
}

static void startCondition() {
  stuck = false;
  release(SDA_MASK);
  release(SCL_MASK);
  half();
  if (!isHigh(SDA_MASK)) {
    // The module holds SDA (a clock lost in the middle of a byte): clocks until it lets it go, then a stop
    recoveries++;
    for (uint8_t i = 0; i < 9 && !isHigh(SDA_MASK) && !stuck; i++) {
      low(SCL_MASK);
      half();
      clockUp();
    }
    low(SCL_MASK);
    half();
    low(SDA_MASK);
    half();
    clockUp();
    release(SDA_MASK);
    half();
  }
  clockUp();
  low(SDA_MASK);
  half();
  low(SCL_MASK);
  half();
}

// Both lines are free afterwards, whatever happened
static void stopCondition() {
  low(SDA_MASK);
  half();
  clockUp();
  release(SDA_MASK);
  half();
}

// True if the byte was acknowledged
static bool writeByte(uint8_t value) {
  for (uint8_t i = 0; i < 8 && !stuck; i++) {
    if (value & 0x80) {
      release(SDA_MASK);
    } else {
      low(SDA_MASK);
    }
    value <<= 1;
    half();
    clockUp();
    low(SCL_MASK);
  }
  release(SDA_MASK);
  half();
  clockUp();
  const bool acknowledged = !isHigh(SDA_MASK);
  low(SCL_MASK);
  half();
  return acknowledged && !stuck;
}

// One byte, not acknowledged (it is the last one)
static uint8_t readByte() {
  uint8_t value = 0;
  release(SDA_MASK);
  for (uint8_t i = 0; i < 8 && !stuck; i++) {
    half();
    clockUp();
    value = (uint8_t)((value << 1) | (isHigh(SDA_MASK) ? 1 : 0));
    low(SCL_MASK);
  }
  release(SDA_MASK);
  half();
  clockUp();
  low(SCL_MASK);
  half();
  return value;
}

bool dimmerBusWrite(const uint8_t *data, uint8_t length) {
  startCondition();
  bool ok = !stuck && writeByte(ADDRESS << 1);
  for (uint8_t i = 0; ok && i < length; i++) {
    ok = writeByte(data[i]);
  }
  stopCondition();
  return ok && !stuck;
}

int dimmerBusRead() {
  startCondition();
  int value = -1;
  if (!stuck && writeByte((ADDRESS << 1) | 1)) {
    value = readByte();
  }
  stopCondition();
  return stuck ? -1 : value;
}
