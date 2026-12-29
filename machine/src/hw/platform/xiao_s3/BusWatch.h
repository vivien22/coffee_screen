/*
  BusWatch: has the transaction in progress on the I2C bus stopped without an end? Its task sleeps inside the driver until the interrupt of the peripheral;
  when that one never comes, the driver of the ESP-IDF 4.4.7 only wakes after 1 s, whatever time it was given (I2cPort.h). The loop then ends the sleep itself
  (I2cTask.cpp): the driver takes it for its own timeout, resets the peripheral, and the next transaction works.

  The task counts, the loop looks, in every pass. The same transaction must be seen for STUCK_MS, over what the longest one takes (3.3 ms, SCL held), then
  once more SURE_MS later: a write of the flash stops everything for longer than that, and the transaction that was cut goes on after it.

  Pure logic: test/test_xiao_bus.cpp.
*/

#pragma once
#include <atomic>
#include <stdint.h>

class BusWatch {
  public:
    static const uint32_t STUCK_MS = 20;
    static const uint32_t SURE_MS = 2;

    // The task, around each transaction
    void begins() { count_.fetch_add(1); }
    void ends() { count_.fetch_add(1); }

    // The loop. true: this one is to be ended; if that changes nothing, true again STUCK_MS later
    bool stuck(uint32_t now) {
      const uint32_t count = count_.load();
      if ((count & 1) == 0 || count != seen_) {   // even: none in progress
        seen_ = count;
        since_ = now;
        late_ = false;
        return false;
      }
      if ((uint32_t)(now - since_) < STUCK_MS) {
        return false;
      }
      if (!late_) {
        late_ = true;
        lateSince_ = now;
        return false;
      }
      if ((uint32_t)(now - lateSince_) < SURE_MS) {
        return false;
      }
      since_ = now;
      late_ = false;
      return true;
    }

  private:
    std::atomic<uint32_t> count_{0};   // odd during a transaction
    // the loop only
    uint32_t seen_ = 0;
    uint32_t since_ = 0;
    bool late_ = false;
    uint32_t lateSince_ = 0;
};
