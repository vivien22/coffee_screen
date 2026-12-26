// The sample lines taken out of the text of the R4 (src/bridge/SampleSplit.h)
#include <cstdio>
#include <cstring>
#include <string>

#include "SampleSplit.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static std::string passed, samples;

static void feed(SampleSplit &split, const std::string &chunk) {
  char out[1024];
  const size_t n = split.split(chunk.data(), chunk.size(), out, [](const char *line, size_t length) {
    samples.append(line, length);
    samples += '|';
  });
  CHECK(n <= chunk.size() + 1);
  passed.append(out, n);
}

int main() {
  const std::string text = "SET temp 93\r\nS 0 0 0 5 - 60 - 900 30\r\nSETTINGS\r\nS\r\n\r\nxS 1\nS 12300 4520 810 902 214 78 90 885 35\r\n"
                           "S END 6\r\nNEWSHOT\r\nS DROP\r\nSS 2\r\nTARE\r\n";
  const std::string other = "SET temp 93\r\nSETTINGS\r\nS\r\n\r\nxS 1\nNEWSHOT\r\nSS 2\r\nTARE\r\n";
  const std::string lines = "S 0 0 0 5 - 60 - 900 30|S 12300 4520 810 902 214 78 90 885 35|S END 6|S DROP|";

  // whole, cut anywhere in two, and byte by byte
  for (size_t cut = 0; cut <= text.size(); cut++) {
    SampleSplit split;
    passed.clear();
    samples.clear();
    feed(split, text.substr(0, cut));
    feed(split, text.substr(cut));
    CHECK(passed == other);
    CHECK(samples == lines);
  }
  SampleSplit split;
  passed.clear();
  samples.clear();
  for (char c : text) {
    feed(split, std::string(1, c));
  }
  CHECK(passed == other);
  CHECK(samples == lines);

  // only the 'S' that starts a line waits: the start of a line goes on at once
  passed.clear();
  feed(split, "JOUR");
  CHECK(passed == "JOUR");
  feed(split, "NAL\nS");
  CHECK(passed == "JOURNAL\n");
  feed(split, "ET\n");
  CHECK(passed == "JOURNAL\nSET\n");

  // a connection lost in a sample, or just after the 'S': the next one starts clean
  for (const char *cut : {"S 100 20", "S"}) {
    passed.clear();
    samples.clear();
    feed(split, cut);
    split.reset();
    feed(split, "VERSION 1\n");
    CHECK(passed == "VERSION 1\n");
    CHECK(samples.empty());
  }

  // a line far too long is taken out and dropped
  passed.clear();
  samples.clear();
  feed(split, "S " + std::string(500, '1') + "\nEND\n");
  CHECK(passed == "END\n");
  CHECK(samples.empty());

  printf("test_sample_split: %s\n", failures ? "FAIL" : "ALL OK");
  return failures ? 1 : 0;
}
