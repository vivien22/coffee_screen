/*
  ConsoleRing: the last text the console said, written by the main loop, read by the web server (/console, and the answers of /command).

  One writer, which never waits and never knows of the reader; one reader, which copies, then checks that the writer has not come round over what it was
  copying. A position is the count of the characters ever written: a page follows the text by asking for what came after the position it has.
  No Arduino here: test/test_link_console.cpp.
*/

#pragma once
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef CONSOLE_RING_COPY
#define CONSOLE_RING_COPY memcpy   // (test/test_link_console.cpp stops in the middle of one)
#endif

class ConsoleRing {
  public:
    // Before anything else. nullptr: nothing is kept
    void begin(char *memory, size_t size) {
      memory_ = memory;
      size_ = memory != nullptr ? size : 0;
    }
    bool ready() const { return size_ > 0; }

    // The main loop
    void write(const uint8_t *text, size_t length) {
      if (length > size_) {
        return;   // (never: a write of the console is far shorter; without memory: nothing)
      }
      const uint32_t from = written_.load(std::memory_order_relaxed);
      claimed_.store(from + (uint32_t)length);   // first: what is about to be written over is no longer good
      std::atomic_thread_fence(std::memory_order_seq_cst);
      const size_t start = from % size_;
      const size_t first = length < size_ - start ? length : size_ - start;
      CONSOLE_RING_COPY(memory_ + start, text, first);
      CONSOLE_RING_COPY(memory_, text + first, length - first);
      written_.store(from + (uint32_t)length);
    }

    // ----- The reader -----
    uint32_t total() const { return written_.load(); }

    // Copies what came after `from`, `most` characters at most, and returns how many. lost: some of it is gone, `from` has moved to what is still there.
    size_t read(uint32_t &from, char *out, size_t most, bool &lost) const {
      for (;;) {
        const uint32_t end = total();
        const uint32_t back = end - from;
        if (back > size_) {
          from = end > size_ ? end - (uint32_t)size_ / 2 : end;   // (half of it: the writer goes on while this copies)
          lost = true;
          continue;
        }
        const size_t length = back < most ? back : most;
        for (size_t done = 0; done < length;) {
          const size_t start = (from + done) % size_;
          const size_t piece = length - done < size_ - start ? length - done : size_ - start;
          CONSOLE_RING_COPY(out + done, memory_ + start, piece);
          done += piece;
        }
        std::atomic_thread_fence(std::memory_order_seq_cst);
        if (claimed_.load() - from <= size_) {
          return length;
        }
      }
    }

  private:
    char *memory_ = nullptr;
    size_t size_ = 0;
    std::atomic<uint32_t> claimed_{0};   // written, or being written
    std::atomic<uint32_t> written_{0};
};
