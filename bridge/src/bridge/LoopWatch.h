// Tells when loop() no longer advances. No Arduino in it: tested on the PC (test/test_loop_watch.cpp).
#pragma once
#include <stdint.h>

// Several tasks use it: it holds one aligned 32-bit word, so no lock is needed.
class LoopWatch {
  public:
    // loop() advances, or the long operation it is in does
    void alive(uint32_t nowMs) { aliveMs = nowMs; }

    // Signed: another task may call alive() just after nowMs was read, which is then the earlier of the two
    bool frozen(uint32_t nowMs) const { return (int32_t)(nowMs - aliveMs) >= FROZEN_MS; }

  private:
    // Longer than a pass that waits for a silent R4 (10 s) and for a slow browser
    static const int32_t FROZEN_MS = 60000;

    volatile uint32_t aliveMs = 0;
};
