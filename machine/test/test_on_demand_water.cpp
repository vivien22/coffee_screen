// OnDemandWater: what the flush and the warm up of the cup count (their run in the machine: test_flush, test_machine)
#include "src/core/control/OnDemandWater.h"
#include <cmath>
#include <cstdio>
#include "TestSupport.h"

static bool near(float a, float b) { return fabsf(a - b) < 0.001f; }

int main() {
  // the flush: its time, the water it sent since it started (never negative), its progress
  { OnDemandWater w; w.beginFlush(4, 50.0f);
    CHECK(w.flushSeconds() == 4 && near(w.flushedMl(50.0f), 0) && near(w.flushedMl(62.5f), 12.5f) && near(w.flushedMl(49.0f), 0));
    CHECK(near(w.flushProgress(0), 0) && near(w.flushProgress(1000), 0.25f) && near(w.flushProgress(4000), 1) && near(w.flushProgress(9000), 1)); }
  { OnDemandWater w; CHECK(near(w.flushProgress(1000), 0)); }   // no flush: no progress

  // the warm up from rest: its water, the water of the stop counted, done at its volume
  { OnDemandWater w; w.newExtraction(); w.beginWarm(40, 0, 0);
    CHECK(near(w.carriedMl(), 0) && near(w.warmedMl(10, 2), 12) && !w.warmDone(39.9f) && w.warmDone(40.0f));
    CHECK(near(w.warmLeftMl(12), 28) && near(w.warmLeftMl(45), 0));
    CHECK(near(w.warmProgress(0), 0) && near(w.warmProgress(10), 0.25f) && near(w.warmProgress(40), 1) && near(w.warmProgress(50), 1)); }
  { OnDemandWater w; w.beginWarm(0, 0, 0); CHECK(near(w.warmProgress(10), 0)); }   // no volume: no progress

  // the warm up that replaces a flush: 10 ml and 3/4 of the arc of the flush are carried; the rest of the ring is the rest of the water
  { OnDemandWater w; w.newExtraction(); w.beginWarm(40, 10, 0.75f);
    CHECK(near(w.carriedMl(), 10) && near(w.warmedMl(0, 0), 10) && near(w.warmedMl(15, 1), 26));
    CHECK(near(w.warmProgress(10), 0.75f));                    // no jump back: it goes on from the arc of the flush
    CHECK(near(w.warmProgress(25), 0.875f));                   // half of the 30 ml left: half of the quarter left
    CHECK(near(w.warmProgress(40), 1) && w.warmDone(40)); }

  // a flush that already sent more than the warm up asks: done at once, the ring by the water alone
  { OnDemandWater w; w.newExtraction(); w.beginWarm(20, 25, 0.5f);
    CHECK(w.warmDone(w.warmedMl(0, 0)) && near(w.warmProgress(25), 1)); }

  // a new extraction carries nothing
  { OnDemandWater w; w.beginWarm(40, 10, 0.75f); w.newExtraction(); CHECK(near(w.carriedMl(), 0)); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
