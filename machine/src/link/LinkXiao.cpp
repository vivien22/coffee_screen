// LinkXiao.cpp: see LinkXiao.h

#include "LinkXiao.h"
#include "FlashGate.h"
#include "ScaleXiao.h"

FlashGate flashGate;

void LinkXiao::begin() {
  scaleBegin();
}

bool LinkXiao::takeBattery(uint8_t &percent) {
  return scaleTakeBattery(percent);
}

bool LinkXiao::takeWeight(float &grams) {
  return scaleTakeWeight(grams);
}

void LinkXiao::machineIs(bool flashQuiet) {
  flashGate.set(flashQuiet);
}

void LinkXiao::tareScale(bool) {
  scaleTare();
}
