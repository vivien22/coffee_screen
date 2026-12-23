// When the bridge reads the journal of the R4 again for its copy. No Arduino in it: tested on the PC (test/test_journal_reads.cpp).
#pragma once
#include <stdint.h>

// Two tasks use it. The USB task only counts the NEWSHOT lines (the only writer of an aligned 32-bit word: no lock needed); all the
// rest belongs to the loop. So a NEWSHOT that comes during a read is never wiped by the end of that read, whose text may be older.
class JournalReads {
  public:
    // The USB task: the R4 printed NEWSHOT
    void newShot() { newShots = newShots + 1; }

    // The loop: read at atMs, with all the tries again
    void askAt(uint32_t atMs) {
      triesLeft = TRIES;
      nextMs = atMs;
    }

    // The loop: is a read to start now?
    bool due(uint32_t nowMs) {
      const uint32_t count = newShots;
      if (count != newShotsSeen) {
        newShotsSeen = count;
        askAt(nowMs + NEWSHOT_DELAY_MS);
      }
      return triesLeft > 0 && (int32_t)(nowMs - nextMs) >= 0;
    }

    // The loop: a read starts; the next try, if this one fails, is later
    void started(uint32_t nowMs) {
      triesLeft--;
      nextMs = nowMs + RETRY_MS;
    }

    void succeeded() { triesLeft = 0; }
    bool noTryLeft() const { return triesLeft == 0; }

  private:
    static const int TRIES = 3;
    static const uint32_t RETRY_MS = 5000;
    static const uint32_t NEWSHOT_DELAY_MS = 500;

    volatile uint32_t newShots = 0;
    uint32_t newShotsSeen = 0;
    int triesLeft = 0;   // 0: nothing to read
    uint32_t nextMs = 0;
};
