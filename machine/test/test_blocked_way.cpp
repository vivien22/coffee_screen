// BlockedWay (src/core/control/BlockedWay.h): the way out closed or not, from the volumes In and Out alone, with the flows measured on the machine on
// 2027-01-02 (cold, the pump at 60 %). The volumes are counted as the sensors do: whole pulses, every FLOW_UPDATE_MS, while the passes are 20 ms.
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/core/control/BlockedWay.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct Run {
  BlockedWay way;
  uint32_t now;
  double in = 0, out = 0;       // what really went by (ml)
  float inMl = 0, outMl = 0;    // what the sensors have counted
  explicit Run(uint32_t start = 1000) : now(start) { way.restart(now, 0, 0); }

  // These flows (ml/s, as the sensors read them) for this long. The time of the first pass that says "blocked" (ms from here), -1: none
  long flow(double inMlS, double outMlS, long ms) {
    long first = -1;
    for (long at = 20; at <= ms; at += 20) {
      now += 20;
      in += inMlS * 0.02;
      out += outMlS * 0.02;
      if (now % FLOW_UPDATE_MS < 20) {
        inMl = (float)(floor(in * FLOW_K_FACTOR_IN) / FLOW_K_FACTOR_IN);
        outMl = (float)(floor(out * FLOW_K_FACTOR_OUT) / FLOW_K_FACTOR_OUT);
      }
      way.tick(now, inMl, outMl);
      if (way.blocked() && first < 0) first = at;
    }
    return first;
  }
  void restart() { way.restart(now, inMl, outMl); }
};

static const long LATE_MS = BLOCKED_MS + 2 * FLOW_UPDATE_MS;

int main() {
  // The grouphead fills, then the basket is full: water back through the OPV of today (In reads less than Out), or nothing at all with a new one
  const double CLOSED[][2] = {{0.55, 0.68}, {0.70, 0.82}, {0.01, 0.36}, {0.0, 0.0}};
  for (const double *closed : CLOSED) {
    Run r;
    CHECK(r.flow(2.1, 0.1, 12000) == -1);
    CHECK(r.flow(1.9, 0.45, 5000) == -1);
    const long seen = r.flow(closed[0], closed[1], 20000);
    CHECK(seen > 500 && seen <= LATE_MS && r.way.blocked());
    // the way opens: said at once, though In - Out has gone down for 20 s
    r.flow(2.0, 0.0, 1000);
    CHECK(!r.way.blocked() && r.flow(2.0, 0.0, 20000) == -1);
  }

  // The water goes out freely: no portafilter, the wand open, a slow one still
  for (double free : {5.3, 2.0, 1.2, 0.7}) {
    Run r;
    CHECK(r.flow(free, 0.0, 60000) == -1);
  }
  {   // under 0.5 ml/s it is a closed way
    Run r;
    CHECK(r.flow(0.35, 0.0, 20000) > 0);
  }

  {   // an empty tank from the start: left to the no-flow safety, whatever the time; a few pulses of a pump that draws air do not change it
    Run r;
    CHECK(r.flow(0.0, 0.0, 60000) == -1);
    Run air;
    CHECK(air.flow(0.15, 0.0, 10000) == -1);
  }
  {   // the pump takes a second to draw
    Run r;
    CHECK(r.flow(0.0, 0.0, 3000) == -1 && r.flow(2.0, 0.0, 10000) == -1);
  }
  {   // the pump starts against a way that is closed already: the OPV lets water back, then it is known
    Run r;
    const long seen = r.flow(0.55, 0.68, 20000);
    CHECK(seen > 3000 && seen < NO_FLOW_TIMEOUT_MS);
  }
  {   // a pause: nothing is known of the way until the pump has run again
    Run r;
    r.flow(2.0, 0.0, 10000);
    CHECK(r.flow(0.0, 0.0, 5000) > 0);
    r.now += 100000;
    r.restart();
    CHECK(!r.way.blocked() && r.flow(2.0, 0.0, 5000) == -1 && r.flow(0.0, 0.0, 5000) > 0);
    r.restart();
    CHECK(r.flow(0.0, 0.0, 20000) == -1);   // (the tank emptied meanwhile)
  }
  {   // millis() wraps
    Run r(0xFFFFFFFFu - 4000);
    CHECK(r.flow(2.0, 0.0, 10000) == -1 && r.flow(0.55, 0.68, 5000) > 0);
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
