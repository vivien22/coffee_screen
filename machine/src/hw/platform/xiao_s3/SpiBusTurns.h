/*
  SpiBusTurns: the turns of the display and of the probe on their SPI bus (SpiBus.h), over a mutex.

  The control (priority 10, every 5 ms) cuts into the display (priority 1, same core) nearly always while it draws, so with the bus taken: without
  a word, it could be refused in every pass of a long animation, until the 1 s that switches the heater off (PROBE_SILENT_MS). Hence the flag: a
  refusal raises it, and the display then leaves the bus free until the probe has had it, LEAVE_FREE_MS at most.

  LEAVE_FREE_MS covers a whole period of the control: a sleep that begins between two ticks loses a part of its first one, so 6 sleeps of a tick
  last more than 5 ms and 6 at most. Hence, with a band shorter than 4 ms: of two passes in a row whose work before the probe lasts less than
  1 ms, the second one always finds the bus free. A pass that waited for the dimmer comes later than that: it costs two more tries at most.

  The mutex is given by its owner (SpiBusXiao.cpp: FreeRTOS): take(), tryTake(), give() and sleepTick(). Pure logic: test/test_xiao_spi.cpp.
*/

#pragma once
#include <atomic>
#include <stdint.h>

template <class Mutex>
class SpiBusTurns {
  public:
    static const uint8_t LEAVE_FREE_MS = 6;   // ticks of 1 ms

    explicit SpiBusTurns(Mutex &mutex) : mutex_(mutex), wanted_(false) {}

    // Whoever may wait. The room is left BEFORE the take: a drawing that is over costs no pause.
    void take() {
      for (uint8_t ticks = 0; wanted_.load() && ticks < LEAVE_FREE_MS; ticks++) {
        mutex_.sleepTick();
      }
      mutex_.take();
    }

    // The control. A caller that does not come back must not raise the flag: the display would leave room for nobody, band after band
    bool tryTake(bool comesBack) {
      if (mutex_.tryTake()) {
        wanted_.store(false);
        return true;
      }
      if (comesBack) {
        wanted_.store(true);
      }
      return false;
    }

    void give() { mutex_.give(); }

    bool wanted() const { return wanted_.load(); }

  private:
    Mutex &mutex_;
    std::atomic<bool> wanted_;
};
