/*
  EdgeQueue: the edges of the encoder that the loop has not taken yet (see PinInterrupts.cpp, the same queue for the Nano R4). note() is
  called by the interrupt, the rest by the loop, each with the same lock held (EncoderXiao.cpp).

  note() is always inlined: the interrupt must not call code that is in the flash (GpioInterruptsXiao.h).
  No Arduino call here: tested on the PC (test/test_xiao_encoder.cpp).
*/

#pragma once
#include <stdint.h>

class EdgeQueue {
  public:
    static const uint16_t EDGES = 256;   // 64 detents: the longest wait of the loop is the 1 s of a console whose reader stalls

    // An edge, with the lines right after it. The time is kept on 32 bits: enough for 71 minutes, which no pass comes near.
    __attribute__((always_inline)) inline void note(uint8_t lines, int64_t us) {
      if (lost_ || count_ >= EDGES) {
        lost_ = true;   // full: nothing more is noted until the loop has been told
        return;
      }
      const uint16_t place = (uint16_t)((first_ + count_) % EDGES);
      lines_[place] = lines;
      us_[place] = (uint32_t)us;
      count_ = (uint16_t)(count_ + 1);
    }

    // The oldest edge. nowUs: read with the lock held, so that no edge is newer
    bool take(int64_t nowUs, uint8_t &lines, int64_t &us) {
      if (count_ == 0) {
        return false;
      }
      lines = lines_[first_];
      us = nowUs - (uint32_t)((uint32_t)nowUs - us_[first_]);
      first_ = (uint16_t)((first_ + 1) % EDGES);
      count_ = (uint16_t)(count_ - 1);
      return true;
    }

    // Edges were dropped after the last one given; told once
    bool takeLost() {
      const bool lost = lost_;
      lost_ = false;
      return lost;
    }

    void clear() {
      count_ = 0;
      lost_ = false;
    }

  private:
    uint8_t lines_[EDGES] = {};
    uint32_t us_[EDGES] = {};
    uint16_t first_ = 0;
    uint16_t count_ = 0;
    bool lost_ = false;
};
