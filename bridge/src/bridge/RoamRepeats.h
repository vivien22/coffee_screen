// Which of the scans for a better access point are written in the event log. With a signal around the threshold, the same scan finds
// nothing better every few minutes, and its lines push the rest out of the log: the first one is written, the next ones are counted.
// Only the log: the Wi-Fi itself does not look at it. No Arduino in it: tested on the PC (test/test_roam_repeats.cpp).
#pragma once
#include <stdint.h>

class RoamRepeats {
  public:
    enum Line {
      WRITE,     // the first of a series: all its lines
      COUNT,     // a repeat: nothing
      SUMMARY,   // a repeat, a long time after the last line: one line with the count
    };

    // A scan found nothing better. SUMMARY: count and sinceMs are those of the scans since the last line, this one included.
    Line stayed(uint32_t nowMs, uint32_t &count, uint32_t &sinceMs) {
      if (!series_) {
        series_ = true;
        unwritten_ = 0;
        writtenMs_ = nowMs;
        return WRITE;
      }
      unwritten_++;
      if (nowMs - writtenMs_ < SUMMARY_MS) {
        return COUNT;
      }
      count = unwritten_;
      sinceMs = nowMs - writtenMs_;
      unwritten_ = 0;
      writtenMs_ = nowMs;
      return SUMMARY;
    }

    // Something else happened (another access point, a loss, nothing heard): the next series is written again. Returns the number of
    // scans counted and not written yet, sinceMs: over how long.
    uint32_t end(uint32_t nowMs, uint32_t &sinceMs) {
      const uint32_t count = series_ ? unwritten_ : 0;
      sinceMs = nowMs - writtenMs_;
      series_ = false;
      unwritten_ = 0;
      return count;
    }

  private:
    static const uint32_t SUMMARY_MS = 6UL * 60 * 60 * 1000;

    bool series_ = false;
    uint32_t unwritten_ = 0;
    uint32_t writtenMs_ = 0;
};
