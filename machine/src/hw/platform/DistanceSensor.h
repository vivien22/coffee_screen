/*
  DistanceSensor: one measurement of the ultrasonic sensor above the tank (drivers/WaterLevel.h decides when, and what it means).
  platformDistanceAsk() starts it and returns false if the sensor is not known to be there; at least WATER_LEVEL_MEASURE_MS later
  platformDistanceTake() gives the distance in mm, or returns false (no echo, no answer). Neither waits for the sound.

  How the sensor is spoken to is a transport: a struct with ask() and take(), in a file of its own. LEVEL_SENSOR_I2C (Pins.h, PinsXiao.h) chooses it at compile
  time, since it follows a resistor soldered on the module. Both are compiled for the ESP32-S3 whatever the choice, the linker drops the other one.
  Another transport: its file beside these two, and its name in DistanceTransport.
*/

#pragma once
#include <stdint.h>
#include <type_traits>
#include "../../common/config/Config.h"
#include "DistanceI2c.h"
#include "DistanceTrigEcho.h"

using DistanceTransport = std::conditional<LEVEL_SENSOR_I2C, DistanceI2c, DistanceTrigEcho>::type;

inline bool platformDistanceAsk() { return DistanceTransport::ask(); }
inline bool platformDistanceTake(uint32_t &mm) { return DistanceTransport::take(mm); }
