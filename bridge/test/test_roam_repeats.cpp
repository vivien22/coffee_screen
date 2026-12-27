// The repeated scans left out of the event log (src/bridge/RoamRepeats.h)
#include <assert.h>
#include <stdio.h>

#include "RoamRepeats.h"

static const uint32_t MIN = 60000;

int main() {
  uint32_t count = 0, since = 0;
  {   // the first is written, the next ones counted, one summary after 6 h
    RoamRepeats repeats;
    assert(repeats.stayed(MIN, count, since) == RoamRepeats::WRITE);
    for (int i = 1; i < 36; i++) {
      assert(repeats.stayed(MIN + i * 10 * MIN, count, since) == RoamRepeats::COUNT);
    }
    assert(repeats.stayed(MIN + 360 * MIN, count, since) == RoamRepeats::SUMMARY);
    assert(count == 36 && since == 360 * MIN);
    assert(repeats.stayed(MIN + 370 * MIN, count, since) == RoamRepeats::COUNT);
    assert(repeats.end(MIN + 380 * MIN, since) == 1 && since == 20 * MIN);
    assert(repeats.stayed(MIN + 390 * MIN, count, since) == RoamRepeats::WRITE);   // after a change: in full again
  }
  {   // nothing to report when there was no series, or only its written one
    RoamRepeats repeats;
    assert(repeats.end(5, since) == 0);
    repeats.stayed(5, count, since);
    assert(repeats.end(6, since) == 0);
    assert(repeats.end(7, since) == 0);
  }
  {   // millis() goes back to 0
    RoamRepeats repeats;
    repeats.stayed(0xFFFFFF00u, count, since);
    assert(repeats.stayed(100, count, since) == RoamRepeats::COUNT);
    assert(repeats.end(200, since) == 1 && since == 456);
  }
  printf("roam repeats: all tests passed\n");
  return 0;
}
