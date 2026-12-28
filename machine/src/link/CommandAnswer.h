/*
  CommandAnswer: the text the console says after a line sent by the network, and when it is complete. The rules are those of the bridge, with its own headers:
    a list (j, s)            up to its line END; what came after it is not part of it
    a change (s name value)  its line OK ... or ERR ...
    p                        its line PERF ...
    any other line           QUIET_MS without a new character
  No Arduino here: test/test_link_console.cpp.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "../../../bridge/src/bridge/CommandKind.h"
#include "../../../bridge/src/bridge/ListAnswer.h"

// 0: not a console line. Any printable line is one, as on the bridge: 4 for those whose answer has no known end
inline int commandKind(const char *command) {
  const int known = knownCommandKind(command);
  if (known != 0) {
    return known;
  }
  for (const char *c = command; *c; c++) {
    if ((unsigned char)*c < 0x20 || (unsigned char)*c > 0x7E) {
      return 0;
    }
  }
  return *command ? 4 : 0;
}

class CommandAnswer {
  public:
    static const uint32_t QUIET_MS = 400;

    // The text goes to `buffer`, of `size` characters with its end; what is over is dropped (the answer is then never complete)
    CommandAnswer(int kind, char *buffer, size_t size) : kind_(kind), text_(buffer), size_(size) { text_[0] = '\0'; }

    void add(const char *text, size_t length, uint32_t now) {
      if (length == 0 || length_ + length >= size_) {
        return;
      }
      memcpy(text_ + length_, text, length);
      length_ += length;
      text_[length_] = '\0';
      lastAt_ = now;
    }

    // Once it is, the text ends where the answer does
    bool complete(uint32_t now) {
      switch (kind_) {
        case 1: {
          const size_t list = listLength(text_, length_);
          if (list == 0) {
            return false;
          }
          length_ = list;
          text_[length_] = '\0';
          return true;
        }
        case 2: return hasLine("OK ") || hasLine("ERR ");
        case 3: return hasLine("PERF ");
        case 5: return hasLine("HEAT ");
        default: return length_ > 0 && (uint32_t)(now - lastAt_) >= QUIET_MS;
      }
    }

    // A journal sent to somebody else at the same time gives its end only: its first line is not there
    bool hasLine(const char *head) const {
      const size_t headLength = strlen(head);
      for (const char *line = text_; const char *end = strchr(line, '\n'); line = end + 1) {
        if ((size_t)(end - line) >= headLength && memcmp(line, head, headLength) == 0) {
          return true;
        }
      }
      return false;
    }

    size_t length() const { return length_; }

  private:
    const int kind_;
    char *const text_;
    const size_t size_;
    size_t length_ = 0;
    uint32_t lastAt_ = 0;
};
