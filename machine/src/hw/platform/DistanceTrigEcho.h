/*
  DistanceTrigEcho: the ultrasonic sensor of the tank in its Trig / Echo mode (an RCWL-9610 module as it is sold, or an HC-SR04). On the ESP32-S3 only
  (xiao_s3/DistanceTrigEchoXiao.cpp): two pins of its own, nothing on the I2C bus.

  The order is a pulse on Trig, the answer the length of the pulse on Echo (xiao_s3/EchoMeter.h). Nothing acknowledges the order: ask() is true once an echo
  has been seen, only that proves the sensor.
*/

#pragma once
#include <stdint.h>

struct DistanceTrigEcho {
  static bool ask();
  static bool take(uint32_t &mm);
};
