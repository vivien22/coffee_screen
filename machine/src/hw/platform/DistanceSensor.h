/*
  DistanceSensor: one measurement of the ultrasonic sensor above the tank (drivers/WaterLevel.h decides when, and what it means).
  platformDistanceAsk() starts it and returns false if no sensor is known to be there; at least WATER_LEVEL_MEASURE_MS later
  platformDistanceTake() gives the distance in mm, or returns false (no echo, no answer). Neither waits for the sound.

  How the sensor is spoken to is a transport: a struct with ask() and take(), in a file of its own. The Nano R4 has one, DistanceI2c. The ESP32-S3 has two, I2C
  and Trig / Echo, and finds by itself which one answers (xiao_s3/DistanceSearch.h).
*/

#pragma once
#include <stdint.h>

#ifdef BOARD_XIAO_S3

static const bool DISTANCE_SEARCH_ENDS = false;   // the sensor may be plugged later
bool platformDistanceAsk();
bool platformDistanceTake(uint32_t &mm);
void platformDistanceStatus(char *text, size_t size);   // how the sensor is read, for the end of the line of the command l

#else

#include "DistanceI2c.h"

static const bool DISTANCE_SEARCH_ENDS = true;    // a sensor that is not there at the start is not asked again
inline bool platformDistanceAsk() { return DistanceI2c::ask(); }
inline bool platformDistanceTake(uint32_t &mm) { return DistanceI2c::take(mm); }
inline void platformDistanceStatus(char *, size_t) {}

#endif
