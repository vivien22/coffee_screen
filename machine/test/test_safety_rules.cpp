// SafetyRules: each rule alone, on both sides of each of its thresholds (what the machine does about them: test_machine*.cpp; how many
// windows make an overpressure: test_pressure_sensor)
#include "src/core/control/SafetyRules.h"
#include <cmath>
#include <cstdio>
#include "TestSupport.h"

static const ExtractionState STATES[] = {
  EXTRACTION_IDLE, EXTRACTION_PREINFUSION, EXTRACTION_PREINFUSION_WAIT, EXTRACTION_RUNNING, EXTRACTION_WARMING,
  EXTRACTION_FLUSHING, EXTRACTION_MANUAL, EXTRACTION_FINISHED, EXTRACTION_ERROR, EXTRACTION_ERROR_NO_WATER};

static void overpressure() {
  // over the limit: whatever the pump does
  CHECK(SafetyRules::overpressure(true, false, 0, false) && SafetyRules::overpressure(true, false, 100, false));
  // over the range of the transducer: only while the pump runs, from the lowest level
  CHECK(!SafetyRules::overpressure(false, true, 0, false));
  CHECK(SafetyRules::overpressure(false, true, 1, false) && SafetyRules::overpressure(false, true, 100, false));
  // both: over the limit is enough, the pump off
  CHECK(SafetyRules::overpressure(true, true, 0, false));
  // neither
  CHECK(!SafetyRules::overpressure(false, false, 0, false) && !SafetyRules::overpressure(false, false, 100, false));
  // carried out once: nothing is asked again, whatever is read
  for (int over = 0; over < 2; over++) for (int saturated = 0; saturated < 2; saturated++) for (uint8_t level : {0, 1, 100})
    CHECK(!SafetyRules::overpressure(over, saturated, level, true));
}

static void utility() {
  const float bar = UTILITY_PRESSURE_BAR, rise = UTILITY_FLUSH_RISE_BAR_S;
  const float underBar = std::nextafter(bar, 0.0f), underRise = std::nextafter(rise, 0.0f);

  // the programme (MANUAL): only on a pressure to trust, however high it is (the overpressure is another rule)
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_MANUAL, false, 0, 0) == UTILITY_BLIND);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_MANUAL, true, 0, 0) == UTILITY_OK);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_MANUAL, true, bar + 6, rise + 20) == UTILITY_OK);

  // the flush: the pressure AND its climb, each from its threshold on
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, true, bar, rise) == UTILITY_BASKET_IN);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, true, underBar, rise) == UTILITY_OK);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, true, bar, underRise) == UTILITY_OK);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, true, bar + 3, -rise) == UTILITY_OK);    // what is left of the programme falls
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, true, bar + 3, rise + 5) == UTILITY_BASKET_IN);
  CHECK(SafetyRules::utilityFault(true, EXTRACTION_FLUSHING, false, bar + 3, rise + 5) == UTILITY_OK);   // a flush does not need the transducer

  // no other state is concerned, and nothing is without a utility
  for (ExtractionState state : STATES) for (int valid = 0; valid < 2; valid++) {
    if (state != EXTRACTION_MANUAL && state != EXTRACTION_FLUSHING)
      CHECK(SafetyRules::utilityFault(true, state, valid, bar + 3, rise + 5) == UTILITY_OK);
    CHECK(SafetyRules::utilityFault(false, state, valid, bar + 3, rise + 5) == UTILITY_OK);
  }

  // the start of the programme
  CHECK(SafetyRules::utilityRefused(true, false) && !SafetyRules::utilityRefused(true, true));
  CHECK(!SafetyRules::utilityRefused(false, false) && !SafetyRules::utilityRefused(false, true));   // a coffee starts without the transducer
}

static void tankAndDimmer() {
  CHECK(SafetyRules::tankIsEmpty(0));
  CHECK(!SafetyRules::tankIsEmpty(-1));   // no sensor, or lost
  CHECK(!SafetyRules::tankIsEmpty(1) && !SafetyRules::tankIsEmpty(100));

  CHECK(SafetyRules::dimmerFault(true, 1) && SafetyRules::dimmerFault(true, 100));
  CHECK(!SafetyRules::dimmerFault(true, 0));   // the pump is off: nothing to stop
  CHECK(!SafetyRules::dimmerFault(false, 0) && !SafetyRules::dimmerFault(false, 100));

  CHECK(SafetyRules::contactsFault(true, 1) && !SafetyRules::contactsFault(true, 0) && !SafetyRules::contactsFault(false, 100));
  CHECK(SafetyRules::pressureRefused(true, true) && !SafetyRules::pressureRefused(true, false) && !SafetyRules::pressureRefused(false, true) && !SafetyRules::pressureRefused(false, false));
  for (int s = EXTRACTION_IDLE; s <= EXTRACTION_ERROR_NO_WATER; s++) {   // the coffees only
    const ExtractionState state = (ExtractionState)s;
    const bool coffee = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING || state == EXTRACTION_MANUAL;
    CHECK(SafetyRules::blindStart(true, true, state) == coffee && !SafetyRules::blindStart(true, false, state));
    CHECK(!SafetyRules::blindStart(false, true, state) && !SafetyRules::blindStart(false, false, state));
  }
  CHECK(SafetyRules::probeFaultRefused(false, false) && !SafetyRules::probeFaultRefused(false, true));   // a utility needs no heat
  CHECK(!SafetyRules::probeFaultRefused(true, false) && !SafetyRules::probeFaultRefused(true, true));

  // the probe that is not read: over the time only, and never instead of a fault
  CHECK(!SafetyRules::probeSilentHeaterOff(true, 0) && !SafetyRules::probeSilentHeaterOff(true, 900) && !SafetyRules::probeSilentHeaterOff(true, PROBE_SILENT_MS));
  CHECK(SafetyRules::probeSilentHeaterOff(true, PROBE_SILENT_MS + 1) && SafetyRules::probeSilentHeaterOff(true, 0xFFFFFFFFu));
  CHECK(!SafetyRules::probeSilentHeaterOff(false, 0) && !SafetyRules::probeSilentHeaterOff(false, 60000));
  CHECK(PROBE_SILENT_MS == 1000);   // (decided by the owner)
}

int main() {
  overpressure(); utility(); tankAndDimmer();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
