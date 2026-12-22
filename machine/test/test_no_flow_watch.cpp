// NoFlowWatch: the no-flow safety alone (what the extraction does about it: test_noflow, test_regulated_pump_off)
#include "src/core/control/NoFlowWatch.h"
#include <cstdio>
#include "TestSupport.h"

int main() {
  // water that enters: never missing, however long
  { NoFlowWatch w; w.restart(0, 1000); bool missing = false;
    for (uint32_t ms = 100; ms <= 60000; ms += 100) missing = missing || w.missing(ms * 0.003f, 1000 + ms, false);
    CHECK(!missing); }

  // no water: missing at NO_FLOW_TIMEOUT_MS, not before, and it stays missing
  { NoFlowWatch w; w.restart(10, 1000);
    CHECK(!w.missing(10, 1000 + NO_FLOW_TIMEOUT_MS - 1, false));
    CHECK(w.missing(10, 1000 + NO_FLOW_TIMEOUT_MS, false) && w.missing(10, 1000 + NO_FLOW_TIMEOUT_MS + 500, false)); }

  // less than NO_FLOW_MIN_ML is not a progress; NO_FLOW_MIN_ML is one, and the time counts again from there
  { NoFlowWatch w; w.restart(10, 0);
    CHECK(!w.missing(10 + NO_FLOW_MIN_ML * 0.5f, NO_FLOW_TIMEOUT_MS - 1, false));
    CHECK(w.missing(10 + NO_FLOW_MIN_ML * 0.9f, NO_FLOW_TIMEOUT_MS, false)); }
  { NoFlowWatch w; w.restart(10, 0);
    CHECK(!w.missing(10 + NO_FLOW_MIN_ML, NO_FLOW_TIMEOUT_MS - 1, false));
    CHECK(!w.missing(10 + NO_FLOW_MIN_ML, 2 * NO_FLOW_TIMEOUT_MS - 2, false));
    CHECK(w.missing(10 + NO_FLOW_MIN_ML, 2 * NO_FLOW_TIMEOUT_MS - 1, false)); }

  // a pump held at 0 by its regulation: not judged, and the safety counts again from the moment it runs
  { NoFlowWatch w; w.restart(10, 0);
    CHECK(!w.missing(10, 3 * NO_FLOW_TIMEOUT_MS, true));
    CHECK(!w.missing(10, 4 * NO_FLOW_TIMEOUT_MS - 1, false));
    CHECK(w.missing(10, 4 * NO_FLOW_TIMEOUT_MS, false)); }

  // the clock of the board turns over: the time since the progress is still right
  { NoFlowWatch w; w.restart(0, 0xFFFFFF00UL);
    CHECK(!w.missing(0, 0xFFFFFF00UL + NO_FLOW_TIMEOUT_MS - 1, false) && w.missing(0, 0xFFFFFF00UL + NO_FLOW_TIMEOUT_MS, false)); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
