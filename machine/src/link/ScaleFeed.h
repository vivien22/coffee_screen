/*
  ScaleFeed: what of the scale goes to the control, and in which order. The rules are those of the bridge (weightTask() of bridge/src/bridge/main.cpp):
    - the battery first, once per connection: the machine shows it for a second in place of the weight;
    - no weight before it, but BATTERY_WAIT_MS at most: a scale that never tells its battery still weighs;
    - a connection lost starts all of it again.

  And TareRequest: a tare asked by the loop, sent by the task of the scale. One that could only be sent LATE (the scale was away, or connecting) is
  dropped: a scale put to zero in the middle of a coffee would falsify its weight.

  And mayRunScale(): may the task go on with the connection now?

  No Arduino and no Bluetooth here: test/test_link_scale.cpp.
*/

#pragma once
#include <atomic>
#include <stdint.h>

class ScaleFeed {
  public:
    static const uint32_t BATTERY_WAIT_MS = 1500;   // the Dot tells its battery just after the connection

    // Call it at every pass. percent: -1 while the scale has not told it. True once per connection: the battery is to be given to the control
    bool batteryDue(bool connected, int percent, uint32_t now) {
      if (!connected) {
        waiting_ = false;
        done_ = false;
        return false;
      }
      if (done_) {
        return false;
      }
      if (!waiting_) {
        waiting_ = true;
        since_ = now;
      }
      if (percent >= 0) {
        done_ = true;
        return true;
      }
      done_ = (uint32_t)(now - since_) >= BATTERY_WAIT_MS;
      return false;
    }

    // The weights may go to the control (those that came before are dropped, not kept)
    bool weightsFlow() const { return done_; }

  private:
    bool waiting_ = false;
    bool done_ = false;
    uint32_t since_ = 0;
};

// The library of the scale pairs by itself with one it has no key for, and that writes in the flash. With the gate closed only what cannot pair goes on.
//   finding: it looks for a scale; else it is about to connect to `bonded` or not, a scale whose key is kept
inline bool mayRunScale(bool connected, bool gateOpen, bool finding, bool anyBond, bool bonded) {
  return connected || gateOpen || (finding ? anyBond : bonded);
}

class TareRequest {
  public:
    static const uint32_t LATE_MS = 500;

    // The loop
    void ask(uint32_t now) {
      at_.store(now);
      asked_.store(true);
    }

    // The task of the scale. True: send it now. now may have been read just before the request came (the two are on different cores)
    bool take(bool connected, uint32_t now) {
      if (!asked_.exchange(false)) {
        return false;
      }
      return connected && (int32_t)(now - at_.load()) <= (int32_t)LATE_MS;
    }

  private:
    std::atomic<bool> asked_{false};
    std::atomic<uint32_t> at_{0};
};
