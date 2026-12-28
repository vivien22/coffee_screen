/*
  DistanceSensor: one measurement of the ultrasonic sensor above the tank (drivers/WaterLevel.h decides when, and what it means).
  platformDistanceAsk() starts it and returns false if the sensor is known not to be there; at least WATER_LEVEL_MEASURE_MS later
  platformDistanceTake() gives the distance in mm, or returns false (no echo, no answer). Neither waits.

  Board specific: on the Nano R4 the sensor in its I2C mode (0x01 written, then 3 bytes, micrometres), one transaction each; on the XIAO ESP32-S3
  its Trig / Echo mode (xiao_s3/). There nothing acknowledges the order: only an echo says that the sensor is there.
*/

#pragma once
#include <Arduino.h>

#ifdef BOARD_XIAO_S3
bool platformDistanceAsk();
bool platformDistanceTake(uint32_t &mm);
#else
#include "../../common/config/Config.h"
#include "I2cBus.h"
inline bool platformDistanceAsk() {
  const uint8_t measure = 0x01;
  return i2cBusWrite(I2C_ADDRESS_WATER_LEVEL, &measure, 1);
}
inline bool platformDistanceTake(uint32_t &mm) {
  uint8_t bytes[3];
  if (!i2cBusRead(I2C_ADDRESS_WATER_LEVEL, bytes, sizeof(bytes))) {
    return false;
  }
  mm = (((uint32_t)bytes[0] << 16) | ((uint32_t)bytes[1] << 8) | bytes[2]) / 1000;
  return true;
}
#endif
