/*
  SlotClock: the time in the slots of BusSchedule, given by the ticks themselves: tick n begins the slot n, and the clock of the chip is only used since the last tick.
  So a timer whose period is not exactly the one of the clock can never drift out of the slots, and a slot only begins with its tick.

  tick() is called by the interrupt of the timer, elapsedUs() by the task it wakes, on the same core: the interrupt can cut the task, never the contrary.

  Pure logic: test/test_xiao_bus.cpp.
*/

#pragma once
#include <stdint.h>
#include "BusSchedule.h"

class SlotClock {
  public:
    // (inlined, so in the IRAM with the interrupt)
    __attribute__((always_inline)) inline void tick(int64_t nowUs) {
      tickAt_ = nowUs;
      ticks_ = ticks_ + 1;
    }

    // Since the timer was started. now(): the clock of the chip, read here so that it is never older than the tick
    template <typename Clock> uint64_t elapsedUs(Clock now) const {
      uint64_t ticks;
      int64_t since;
      do {
        ticks = ticks_;
        since = now() - tickAt_;
      } while (ticks != ticks_);   // cut by a tick: again
      return ticks * BusSchedule::SLOT_US + (since < BusSchedule::SLOT_US ? (uint32_t)since : BusSchedule::SLOT_US - 1);
    }

  private:
    volatile uint64_t ticks_ = 0;   // (32 bits would last 124 days, and the board stays powered)
    volatile int64_t tickAt_ = 0;
};
