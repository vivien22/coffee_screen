/*
  EchoMeter: one measurement of the ultrasonic sensor in its Trig / Echo mode, and what proves that the sensor is there.

  After a pulse on Trig the sensor holds Echo high for as long as the sound took to the water and back. Echo rises some 20 ms after the pulse, and a
  measurement lasts 120 ms at most (RCWL-9610 datasheet V3.0): only the length of the pulse counts here, never when it comes. Nothing acknowledges the order. An
  input with no sensor on it can move by itself (review of 2026-12-28, F7), so an echo is ONE pulse, rise then fall, and no other edge
  before the next measurement; the 50 Hz picked up by a loose wire gives several. A pulse too short for the range of the sensor is refused, and one
  too long too (what the sensor gives when nothing comes back).

  edge() is called by the interrupt, the rest by the loop, each with the same lock held (DistanceTrigEchoXiao.cpp). edge() is always inlined: the interrupt must
  not call code that is in the flash. No Arduino call here: tested on the PC with WaterLevel itself (test/test_xiao_distance.cpp).
*/

#pragma once
#include <stdint.h>

static const uint32_t ECHO_MIN_US = 150;     // 26 mm: the sensor sees nothing nearer than 2 cm
static const uint32_t ECHO_MAX_US = 26500;   // 4.5 m, its range
static const uint32_t SOUND_M_S = 343;       // at 20 C; 0.17 % more per degree

class EchoMeter {
  public:
    // A new measurement. echoHigh: the line at this moment. Returns true if the pulse on Trig may be sent: never while Echo is still high,
    // the sensor has not finished (or something holds the line), and a pulse now would mix two measurements.
    bool ask(bool echoHigh) {
      uint32_t us;
      proven_ = proven_ || echo(us);   // the one before, read here too: WaterLevel takes no distance from a sensor not known yet
      edges_ = 0;
      rose_ = false;
      return !echoHigh;
    }

    // An edge of Echo: the level after it, and when. Returns true at the first edge too many: noise, no need to hear the others.
    __attribute__((always_inline)) inline bool edge(bool high, int64_t us) {
      if (edges_ > 2) {
        return true;
      }
      edges_ = (uint8_t)(edges_ + 1);
      if (edges_ == 1 && high) {
        rose_ = true;
        roseUs_ = us;
      } else if (edges_ == 2 && rose_ && !high) {
        lengthUs_ = (uint32_t)(us - roseUs_);
      } else {
        edges_ = 3;   // not the rise, then the fall, of one pulse
      }
      return edges_ > 2;
    }

    // An echo was seen once since the start
    bool proven() const { return proven_; }

    bool distance(uint32_t &mm) const {
      uint32_t us;
      if (!echo(us)) {
        return false;
      }
      mm = (us * SOUND_M_S + 1000) / 2000;   // m/s = mm/ms; half of the way there and back
      return true;
    }

  private:
    bool echo(uint32_t &us) const {
      us = lengthUs_;
      return edges_ == 2 && lengthUs_ >= ECHO_MIN_US && lengthUs_ <= ECHO_MAX_US;
    }

    uint8_t edges_ = 0;       // since the measurement started; 3 = too many, or not in the order of a pulse
    bool rose_ = false;
    bool proven_ = false;
    int64_t roseUs_ = 0;
    uint32_t lengthUs_ = 0;   // valid with 2 edges only
};
