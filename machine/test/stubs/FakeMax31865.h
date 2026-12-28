// FakeMax31865: the MAX31865 of the probe behind the SPI stub, as its datasheet describes it: the configuration, the RTD registers, the address
// that moves on after each byte while CS stays low, the bits that clear themselves. The registers of the thresholds and of the faults read 0.
//   SPI.hook = answer; rtdRegister = ...   what the probe gives (0 = no answer), bit 0 = the fault bit

#pragma once
#include <SPI.h>
#include <stdint.h>

struct FakeMax31865 {
  uint8_t config = 0;             // 0x00 at its power-on
  uint16_t held = 0;              // the RTD registers: they follow the probe while the chip converts, and keep their last value otherwise
  bool deaf = false;              // the configuration can no longer be written
  unsigned long conversionMs = 0; // the first conversion after it is asked (62.5 ms at 50 Hz). 0: at once, delay() does not move the clock of the tests
  unsigned long readyAt = 0;
  int writes = 0;                 // of the configuration
  uint8_t lastWrites[2] = {};     // the last two, as sent
  int bytes = 0;                  // on the bus, addresses included

  static const uint8_t CONVERTS = 0xC0;     // bias and automatic conversion
  static const uint8_t KEPT = 0xD1;         // the others clear themselves
};
static FakeMax31865 fakeProbe;
static uint16_t rtdRegister = 0;

static uint8_t answer(uint8_t sent) {
  static uint8_t address = 0;
  FakeMax31865 &chip = fakeProbe;
  chip.bytes++;
  if (SPI.position == 1) {
    address = sent;
    return 0;
  }
  if (address & 0x80) {
    if (address == 0x80) {
      chip.writes++;
      chip.lastWrites[0] = chip.lastWrites[1];
      chip.lastWrites[1] = sent;
      if (!chip.deaf) {
        const bool converted = (chip.config & FakeMax31865::CONVERTS) == FakeMax31865::CONVERTS;
        chip.config = sent & FakeMax31865::KEPT;
        if (!converted) chip.readyAt = millis() + chip.conversionMs;
      }
    }
    address++;
    return 0;
  }
  if ((chip.config & FakeMax31865::CONVERTS) == FakeMax31865::CONVERTS && (int32_t)(uint32_t)(millis() - chip.readyAt) >= 0) chip.held = rtdRegister;
  switch (address++) {
    case 0x00: return chip.config;
    case 0x01: return (uint8_t)(chip.held >> 8);
    case 0x02: return (uint8_t)chip.held;
    default: return 0;
  }
}
