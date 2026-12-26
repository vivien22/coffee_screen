// The samples the R4 prints every 100 ms during an extraction, gathered as text until it says whether the coffee is kept:
//   S <ms> <in> <out> <bar> <g> <pump> <setpoint> <celsius> <heat>    (S 0 ... = the first one)
//   S END <n>    keep it: the coffee number n of the journal
//   S DROP       forget it
// Two buffers: the USB task fills one, the loop writes the other to the flash, so a new extraction never mixes with the one being written.
// No Arduino in it: tested on the PC (test/test_fast_curve.cpp).
#pragma once
#include <atomic>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

class FastCurve {
  public:
    // Before anything else; without the buffers (nullptr) nothing is kept
    void begin(char *first, char *second, size_t bufferSize) {
      filling = first;
      finished = second;
      size = first != nullptr && second != nullptr ? bufferSize : 0;
    }

    // The USB task: one sample line, without its end. false: a finished coffee is lost, the loop has not written the one before.
    bool add(const char *line, size_t lineLength) {
      if (lineLength >= 6 && memcmp(line, "S END ", 6) == 0) {
        return finish(line + 6, lineLength - 6);
      }
      if (lineLength == 6 && memcmp(line, "S DROP", 6) == 0) {
        clear();
        return true;
      }
      if (lineLength >= 4 && memcmp(line, "S 0 ", 4) == 0) {
        clear();
      }
      if (!full && length + lineLength + 1 <= size) {
        memcpy(filling + length, line, lineLength);
        length += lineLength;
        filling[length++] = '\n';
      } else {
        full = true;   // the rest is dropped
      }
      return true;
    }

    // The loop: a finished coffee waits to be written; its text stays until done()
    bool ready() const { return waiting; }
    const char *text() const { return finished; }
    size_t textLength() const { return finishedLength; }
    int number() const { return finishedNumber; }
    void done() { waiting = false; }

    // The USB task: what is gathered is forgotten (S DROP, or a new connection: see onR4Data() in main.cpp)
    void clear() {
      length = 0;
      full = false;
    }

  private:
    bool finish(const char *digits, size_t count) {
      char text[4] = "";
      if (count == 0 || count > 3) {
        return true;
      }
      memcpy(text, digits, count);
      const int n = atoi(text);
      if (length == 0 || n < 0 || n > 255) {
        return true;
      }
      const bool free = !waiting;
      if (free) {
        char *other = finished;
        finished = filling;
        filling = other;
        finishedLength = length;
        finishedNumber = n;
        waiting = true;
      }
      clear();
      return free;
    }

    char *filling = nullptr;
    char *finished = nullptr;
    size_t size = 0;
    size_t length = 0;
    bool full = false;
    size_t finishedLength = 0;
    int finishedNumber = 0;
    std::atomic<bool> waiting{false};   // the only thing the two tasks share
};
