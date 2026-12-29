// DistanceSensorXiao.cpp: DistanceSensor.h on the ESP32-S3, the sensor found on either connector. NOT TRIED ON A BOARD YET.
//
// Both stay set up side by side: with the sensor on the I2C bus, Trig rests low, Echo is held low by its pull-down and its interrupt never comes. With no
// sensor at all, the bus carries one short order that nothing acknowledges every other measurement (4 s), in the place of a request of the loop
// (BusSchedule.h): no retry, no recovery of I2cPort, no counter. The driver of the ESP-IDF resets its own peripheral at every tenth of them, inside that place.
#include <stdio.h>
#include "../DistanceI2c.h"
#include "../DistanceSensor.h"
#include "DistanceSearch.h"
#include "DistanceTrigEcho.h"

static DistanceSearch<DistanceI2c, DistanceTrigEcho> sensor;   // the I2C first: it answers at once

bool platformDistanceAsk() { return sensor.ask(); }
bool platformDistanceTake(uint32_t &mm) { return sensor.take(mm); }

void platformDistanceStatus(char *text, size_t size) {
  static const char *const MODES[] = {"searching", "by I2C", "by Trig / Echo"};   // in the order of DistanceSearch::Mode
  snprintf(text, size, " | %s", MODES[sensor.mode()]);
}
