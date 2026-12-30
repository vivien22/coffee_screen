// The trace of the regulator of the boiler (the lines "T ..." the R4 prints after "t 1", machine/src/console/ConsoleEvents.h), kept in a ring: the newest text
// takes the place of the oldest. A count of the bytes ever written, as for /console, lets a reader follow it: it asks for what came after the
// position it has. Only whole lines are given.
// The USB task writes and the loop reads: the caller holds one lock around each call (a line is short, a read is bounded by its piece).
// No Arduino in it: tested on the PC (test/test_trace_ring.cpp).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

class TraceRing {
  public:
    // Before anything else; without the buffer (nullptr) nothing is kept. bufferSize: a power of two, so that the places still follow each other
    // when the count goes back to 0, after 4 GB (9 months of trace)
    void begin(char *buffer, size_t bufferSize) {
      ring = buffer;
      size = buffer != nullptr ? (uint32_t)bufferSize : 0;
    }

    // One line, without its end
    void add(const char *line, size_t length) {
      if (length + 1 > size) {
        return;
      }
      put(line, length);
      put("\n", 1);
    }

    // The R4 has connected again: its clock may have started again. "# <seconds since 1970, 0 if unknown>", nothing before the first line of a trace
    void connected(uint32_t seconds) {
      if (count == 0) {
        return;
      }
      char line[16];
      const int length = snprintf(line, sizeof(line), "# %lu", (unsigned long)seconds);
      add(line, (size_t)length);
    }

    uint32_t total() const { return count; }

    // The whole lines from the position `from` on, as many as fit in `room` (longer than any line): their size, 0 = nothing new. `from` becomes the
    // position to ask next. lost: some of what was asked is not there any more, and the text starts at the oldest whole line there is.
    // So it is for a position never reached: the one of before a restart of the bridge.
    size_t read(uint32_t &from, char *out, size_t room, bool &lost) const {
      lost = false;
      const uint32_t oldest = count >= size && size > 0 ? count - size + 1 : 0;   // (one byte less than there are: the one before it tells if a line starts there)
      if (from > count || from < oldest) {
        lost = true;
        from = oldest;
        while (from > 0 && from < count && ring[(from - 1) % size] != '\n') {
          from++;
        }
      }
      size_t length = count - from < room ? count - from : room;
      copy(from, out, length);
      while (length > 0 && out[length - 1] != '\n') {
        length--;
      }
      from += (uint32_t)length;
      return length;
    }

  private:
    void put(const char *text, size_t length) {
      const uint32_t at = count % size;
      const size_t first = length < size - at ? length : size - at;
      memcpy(ring + at, text, first);
      memcpy(ring, text + first, length - first);
      count += (uint32_t)length;
    }

    void copy(uint32_t from, char *out, size_t length) const {
      if (length == 0) {
        return;
      }
      const uint32_t at = from % size;
      const size_t first = length < size - at ? length : size - at;
      memcpy(out, ring + at, first);
      memcpy(out + first, ring, length - first);
    }

    char *ring = nullptr;
    uint32_t size = 0;
    uint32_t count = 0;   // the bytes ever written
};
