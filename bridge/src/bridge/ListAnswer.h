// Where a list sent by the R4 (the journal, the settings) ends. No Arduino in it: tested on the PC (test/test_list_answer.cpp).
#pragma once
#include <stddef.h>
#include <string.h>

// The length of the text up to its first line END, newline included; 0 while that line has not come.
// Not only at the very end of the text: the R4 may say something else (TARE, NEWSHOT) just after it.
static inline size_t listLength(const char *text, size_t length) {
  size_t lineStart = 0;
  for (size_t i = 0; i < length; i++) {
    if (text[i] != '\n') {
      continue;
    }
    const char *line = text + lineStart;
    size_t lineLength = i - lineStart;
    if (lineLength > 0 && line[lineLength - 1] == '\r') {
      lineLength--;
    }
    if (lineLength == 3 && memcmp(line, "END", 3) == 0) {
      return i + 1;
    }
    lineStart = i + 1;
  }
  return 0;
}
