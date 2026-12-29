/*
  BusSchedule: the times of the task of the I2C bus (I2cTask.cpp). The clock is cut in slots of 2.5 ms, numbered from the start of the timer:

    | start the conversion of this slot | read the one of the slot before | ONE other thing at most: the loop, else the expander | free |
      0.38 ms                             0.48 ms                           0.2 to 0.3 ms                0.96 ms
    (calculated from the bits at 100 kHz, without the time of the driver between two transactions: NOT MEASURED)

  THE CONVERSION IS STARTED FIRST, at the beginning of the slot, so that the samples are at even times whatever is done afterwards. Is the result
  of the slot before still there when it is read just after? One conversion at 860 SPS lasts 1.16 ms, 1.06 to 1.29 ms with the 10 % of the
  clock of the ADS1115, and starts at the end of its order (0.38 ms):
    - the one of the slot before is over at 1.7 ms of its slot (2.5 ms): always;
    - the new one overwrites it 1.44 ms after the beginning of the order at the earliest: a read that ends later than READ_BEFORE_US
      (the task was held up in the middle) is not used.
  A slot that begins too late starts nothing (LATE_MAX_US): the next order would come before the end of its conversion.

  Pure logic (no Arduino, no state of the hardware): test/test_xiao_bus.cpp.
*/

#pragma once
#include <stdint.h>

class BusSchedule {
  public:
    static const uint32_t SLOT_US = 2500;          // 8 in a window of 20 ms: every harmonic of the 50 Hz but the 8th (400 Hz) cancels out
    static const uint32_t LATE_MAX_US = 1000;      // 1.5 ms are left before the next order, for the 1.29 ms of a conversion
    static const uint32_t READ_BEFORE_US = 1400;   // from the beginning of the order to the end of the read
    static const uint32_t REQUEST_US = 600;        // a request of the loop, the driver included (0.3 ms on the bus, 0.4 for the 3 bytes of the level sensor)
    static const uint32_t EXPANDER_LATE_MS = 10;   // the expander due for this long goes before the loop: neither can starve the other

    enum Service : uint8_t { SERVE_NOTHING, SERVE_REQUEST, SERVE_EXPANDER };

    struct Slot {
      bool isNew;          // false: the task was woken again in a slot already begun
      uint32_t missed;     // the slots that went by since the last one without the task
      bool onTime;         // a conversion may be started
    };

    // elapsedUs: since the timer was started (SlotClock.h)
    Slot wake(uint64_t elapsedUs) {
      const uint64_t index = elapsedUs / SLOT_US;
      Slot slot = {false, 0, false};
      if (index <= last_) {
        return slot;   // (the slot 0 ends with the first tick of the timer)
      }
      slot.isNew = true;
      slot.missed = (uint32_t)(index - last_ - 1);
      slot.onTime = elapsedUs - index * SLOT_US <= LATE_MAX_US;
      last_ = index;
      served_ = false;
      return slot;
    }

    // What to do after the ADC, or when the loop wakes the task in the middle of a slot (justBegun false): its request does not wait for the next slot if
    // it can end before. The expander does: it takes longer, and has a place of its own often enough.
    Service choose(bool justBegun, uint64_t elapsedUs, bool requestWaiting, bool expanderDue, uint32_t expanderLateMs) {
      if (served_) {
        return SERVE_NOTHING;
      }
      Service service = SERVE_NOTHING;
      if (justBegun) {
        const bool expanderFirst = expanderDue && expanderLateMs >= EXPANDER_LATE_MS;
        service = requestWaiting && !expanderFirst ? SERVE_REQUEST : expanderDue ? SERVE_EXPANDER : SERVE_NOTHING;
      } else if (requestWaiting && elapsedUs % SLOT_US + REQUEST_US <= SLOT_US) {
        service = SERVE_REQUEST;
      }
      served_ = service != SERVE_NOTHING;
      return service;
    }

  private:
    uint64_t last_ = 0;      // the last slot begun
    bool served_ = false;    // it has already done its other thing
};
