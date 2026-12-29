#pragma once
#include "Adafruit_GFX.h"
class Adafruit_GC9A01A : public Adafruit_GFX { public: Adafruit_GC9A01A(int8_t, int8_t, int8_t) {} virtual void begin(uint32_t = 0) { touch(0); } };
