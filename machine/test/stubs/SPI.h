#pragma once
#include "Arduino.h"
#define MSBFIRST 1
#define SPI_MODE1 1
struct SPISettings { SPISettings(unsigned long,int,int){} };
// transfer() returns 0, or what the test decides with hook
struct SPIClass { uint8_t (*hook)(uint8_t) = nullptr; void (*touched)() = nullptr;   // touched: at each call but begin(), for a test that looks at who has the bus
  void begin(){} int position = 0;   // the bytes since the start of the transaction, the one of transfer() included: 1 = the address
  void beginTransaction(SPISettings){ position = 0; if (touched) touched(); } void endTransaction(){ if (touched) touched(); }
  uint8_t transfer(uint8_t v){position++; if (touched) touched(); return hook ? hook(v) : 0;} };
extern SPIClass SPI;
