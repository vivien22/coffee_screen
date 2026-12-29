/*
  DistanceI2c: the ultrasonic sensor of the tank in its I2C mode (an RCWL-9610 module with 10 k on its pin 7). The only place that knows this protocol,
  for the Nano R4 and for the ESP32-S3.

  The order is the byte 0x01, the answer 3 bytes, the distance in micrometres, the high byte first. The two are 120 ms apart at least (RCWL-9610 datasheet
  V3.0): WATER_LEVEL_MEASURE_MS. Each is one transaction of the bus (I2cBus.h), and the sensor acknowledges both: one that is absent is known at once.
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"
#include "I2cBus.h"

struct DistanceI2c {
  static bool ask() {
    const uint8_t measure = 0x01;
    return i2cBusWrite(I2C_ADDRESS_WATER_LEVEL, &measure, 1);
  }

  static bool take(uint32_t &mm) {
    uint8_t bytes[3];
    if (!i2cBusRead(I2C_ADDRESS_WATER_LEVEL, bytes, sizeof(bytes))) {
      return false;
    }
    mm = (((uint32_t)bytes[0] << 16) | ((uint32_t)bytes[1] << 8) | bytes[2]) / 1000;
    return true;
  }
};
