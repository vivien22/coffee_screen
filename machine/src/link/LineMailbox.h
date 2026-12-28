/*
  LineMailbox: ONE console line on its way from a task of the link (the web server) to the main loop, which reads it as a line typed on the USB port.

      the task: post() ──> the loop: read(), character by character ──> the console

  One place, no queue: a second line is refused while the first one waits. A line the loop has not begun can be taken back (cancel()), and cancel() says
  whether it was in time: a "g start" given up by its sender never starts the pump later. Neither side ever waits for the other.
  No Arduino here: test/test_link_console.cpp.
*/

#pragma once
#include <atomic>
#include <stddef.h>
#include <string.h>
#include "../common/model/ConsoleSource.h"

class LineMailbox : public ConsoleSource {
  public:
    static const size_t LINE_SIZE = 41;   // 39 characters as the bridge takes, the newline, the end

    // ----- The task (one only) -----
    // false: refused, too long or the one before still waits
    bool post(const char *line) {
      const size_t length = strlen(line);
      if (state_.load() != EMPTY || length == 0 || length + 2 > LINE_SIZE) {
        return false;
      }
      memcpy(line_, line, length);
      line_[length] = '\n';
      line_[length + 1] = '\0';
      state_.store(POSTED);
      return true;
    }

    bool taken() const { return state_.load() != POSTED; }

    // true: it will never be read; false: the loop has it already
    bool cancel() {
      State expected = POSTED;
      return state_.compare_exchange_strong(expected, EMPTY);
    }

    // ----- The main loop -----
    int read(bool lineMayStart) override {
      if (!reading_) {
        State expected = POSTED;
        if (!lineMayStart || !state_.compare_exchange_strong(expected, READING)) {
          return -1;
        }
        reading_ = true;
        at_ = 0;
      }
      const char c = line_[at_++];
      if (c == '\n') {
        reading_ = false;
        state_.store(EMPTY);   // last: from here the task may write the next one
      }
      return (unsigned char)c;
    }

  private:
    enum State { EMPTY, POSTED, READING };
    std::atomic<State> state_{EMPTY};
    char line_[LINE_SIZE] = "";
    bool reading_ = false;   // the loop only, as at_
    size_t at_ = 0;
};
