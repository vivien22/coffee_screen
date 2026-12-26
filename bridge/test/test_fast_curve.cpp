// The samples of an extraction gathered until the coffee is kept or dropped (src/bridge/FastCurve.h)
#include <cstdio>
#include <cstring>
#include <string>

#include "FastCurve.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static bool add(FastCurve &curve, const char *line) { return curve.add(line, strlen(line)); }
static std::string text(const FastCurve &curve) { return std::string(curve.text(), curve.textLength()); }

int main() {
  static char first[32], second[32];
  FastCurve curve;
  curve.begin(first, second, sizeof(first));

  add(curve, "S END 3");   // no sample: nothing to keep
  CHECK(!curve.ready());
  add(curve, "S 0 1");
  add(curve, "S 100 2");
  CHECK(!curve.ready());
  CHECK(add(curve, "S END 6"));
  CHECK(curve.ready() && curve.number() == 6 && text(curve) == "S 0 1\nS 100 2\n");

  // the next extraction while that one is not written yet: apart
  add(curve, "S 0 7");
  CHECK(text(curve) == "S 0 1\nS 100 2\n");
  CHECK(!add(curve, "S END 7"));   // and lost if it ends before
  CHECK(curve.number() == 6 && text(curve) == "S 0 1\nS 100 2\n");
  curve.done();
  CHECK(!curve.ready());

  // S DROP and S 0 start again
  add(curve, "S 0 1");
  add(curve, "S DROP");
  add(curve, "S END 8");
  CHECK(!curve.ready());
  add(curve, "S 0 1");
  add(curve, "S 100 2");
  add(curve, "S 0 3");
  add(curve, "S END 255");
  CHECK(curve.ready() && curve.number() == 255 && text(curve) == "S 0 3\n");
  curve.done();

  add(curve, "S 0 1");
  add(curve, "S END 256");
  add(curve, "S END x999");
  CHECK(!curve.ready());

  // full: the rest is dropped, a shorter line too, until the next extraction
  add(curve, "S 0 1234567890");
  add(curve, "S 100 1234567890");
  add(curve, "S 200 1234567890");
  add(curve, "S 3");
  add(curve, "S END 9");
  CHECK(curve.ready() && text(curve) == "S 0 1234567890\nS 100 1234567890\n");
  curve.done();
  add(curve, "S 0 1");
  add(curve, "S END 10");
  CHECK(text(curve) == "S 0 1\n");

  // the machine switched off in the middle of a coffee, then a coffee whose S 0 was not sent: nothing of the first one is left
  curve.done();
  add(curve, "S 0 1");
  add(curve, "S 100 2");
  curve.clear();
  add(curve, "S 200 3");
  add(curve, "S END 11");
  CHECK(curve.ready() && curve.number() == 11 && text(curve) == "S 200 3\n");

  // without the buffers (no PSRAM): nothing is kept
  FastCurve none;
  none.begin(nullptr, nullptr, 100);
  add(none, "S 0 1");
  add(none, "S END 1");
  CHECK(!none.ready());

  printf("test_fast_curve: %s\n", failures ? "FAIL" : "ALL OK");
  return failures ? 1 : 0;
}
