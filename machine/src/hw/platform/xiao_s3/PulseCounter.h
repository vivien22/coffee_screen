/*
  PulseCounter: the pulses of one flow sensor, from the hardware counter that sees them.

  The hardware counts up to PULSE_COUNTER_LIMIT, where it goes back to 0 by itself: it gives 0 to 32766. It is never cleared: a pulse that came between
  the reading and the clearing would be lost. What is taken is the difference with the last reading instead, right as long as fewer than
  32767 pulses come between two takes: 100 s at the 300 Hz that the sensors give at most.

  No Arduino call here: tested on the PC (test/test_xiao_pulses.cpp).
*/

#pragma once
#include <stdint.h>

static const int16_t PULSE_COUNTER_LIMIT = 32767;

class PulseCounter {
  public:
    // The pulses since the last take; they stay for the next one
    uint16_t waiting(int16_t count) const {
      const int32_t pulses = (int32_t)count - taken_;
      return (uint16_t)(pulses < 0 ? pulses + PULSE_COUNTER_LIMIT : pulses);
    }

    uint16_t take(int16_t count) {
      const uint16_t pulses = waiting(count);
      taken_ = count;
      return pulses;
    }

    // What the hardware said at the last take
    int16_t taken() const { return taken_; }

  private:
    int16_t taken_ = 0;
};
