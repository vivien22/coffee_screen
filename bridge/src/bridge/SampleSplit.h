// Takes the lines "S ..." (the samples of an extraction, FastCurve.h) and "T ..." (the trace of the boiler, TraceRing.h) out of the text of the R4:
// they are neither shown in /console nor part of an answer. Every other byte goes on, unchanged and in order. A chunk may end anywhere: only an 'S'
// or a 'T' at the start of a line waits for the next byte. No Arduino in it: tested on the PC (test/test_sample_split.cpp).
#pragma once
#include <stddef.h>

class SampleSplit {
  public:
    static const size_t LINE_SIZE = 80;   // a sample is about 40 characters, a line of the trace 50; a longer line is taken out all the same, and dropped

    // The connection was lost: what was left of its last line is forgotten
    void reset() { state = START; }

    // Writes to `out` (room for length + 1) what is not of such a line, and returns how much. sample(line, length) is called for each
    // whole one, without its end: its first letter says which it is.
    template <typename Sample>
    size_t split(const char *data, size_t length, char *out, Sample sample) {
      size_t passed = 0;
      for (size_t i = 0; i < length; i++) {
        const char c = data[i];
        if (state == START && (c == 'S' || c == 'T')) {
          line[0] = c;
          state = HELD;
        } else if (state == HELD && c == ' ') {
          line[1] = ' ';
          lineLength = 2;
          state = SAMPLE;
        } else if (state == SAMPLE) {
          if (c == '\n') {
            if (lineLength <= LINE_SIZE) {
              if (line[lineLength - 1] == '\r') {
                lineLength--;
              }
              sample(line, lineLength);
            }
            state = START;
          } else if (lineLength < LINE_SIZE) {
            line[lineLength++] = c;
          } else {
            lineLength = LINE_SIZE + 1;
          }
        } else {
          if (state == HELD) {
            out[passed++] = line[0];
          }
          out[passed++] = c;
          state = c == '\n' ? START : OTHER;
        }
      }
      return passed;
    }

  private:
    enum State { START, HELD, SAMPLE, OTHER };   // HELD: an 'S' or a 'T' that starts a line (line[0]), not passed yet
    State state = START;
    char line[LINE_SIZE];
    size_t lineLength = 0;
};
