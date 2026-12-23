// ExtractionOutcome: the first reason of an end is the one kept, what a new extraction clears, what makes one calibratable
// (the outcomes of real extractions: test_machine, test_volume, test_pre)
#include "src/core/control/ExtractionOutcome.h"
#include <cstdio>
#include "TestSupport.h"

static ExtractionOutcome good() {
  ExtractionOutcome o; o.finishedNormally = true; o.volumeMl = CALIBRATION_MIN_ML; return o;
}

int main() {
  // the first reason is kept, with the phase it was in
  { ExtractionOutcome o; CHECK(o.endReason == END_NONE);
    o.endedBy(END_TARGET, 3); o.endedBy(END_USER, 6);
    CHECK(o.endReason == END_TARGET && o.endPhase == 3); }

  // a new extraction: the values and the reason are cleared, the phase of the last end is left
  { ExtractionOutcome o = good(); o.durationSeconds = 27; o.netMl = 70; o.finalInMl = 80; o.finalOutMl = 10;
    o.completed = o.degraded = o.settleCut = o.settled = true; o.endedBy(END_TARGET, 3);
    o.begin();
    CHECK(o.settled);                                                              // not taken yet: it stays
    CHECK(o.volumeMl == 0 && o.durationSeconds == 0 && o.netMl == 0 && o.finalInMl == 0 && o.finalOutMl == 0);
    CHECK(o.endReason == END_NONE && o.endPhase == 3 && !o.finishedNormally && !o.completed && !o.degraded && !o.settleCut);
    o.endedBy(END_USER, 1); CHECK(o.endReason == END_USER && o.endPhase == 1); }   // and the next reason is taken

  // the whole and the tenths are each rounded once, from the volume: the whole of 36.46 is not the one of its 36.5
  { ExtractionOutcome o; o.volumeMl = 36.46f; CHECK(o.wholeMl() == 36 && o.tenths() == 365);
    o.volumeMl = 36.52f; CHECK(o.wholeMl() == 37 && o.tenths() == 365); o.volumeMl = 99.96f; CHECK(o.wholeMl() == 100 && o.tenths() == 1000); }

  // calibratable: ended normally, AUTO, enough in the cup, nothing that makes its loss unusual
  { CHECK(good().calibratable(false, false));
    CHECK(!good().calibratable(true, false));    // MANUAL
    CHECK(!good().calibratable(false, true));    // the cup was estimated
    ExtractionOutcome o = good(); o.finishedNormally = false; CHECK(!o.calibratable(false, false));   // an abort, an error
    o = good(); o.degraded = true; CHECK(!o.calibratable(false, false));                              // a pause, an "Auto" timeout
    o = good(); o.settleCut = true; CHECK(!o.calibratable(false, false));                             // the count after the stop cut short
    o = good(); o.volumeMl = CALIBRATION_MIN_ML - 1; CHECK(!o.calibratable(false, false)); }          // too little to learn from

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
