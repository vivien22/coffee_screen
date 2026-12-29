/*
  VerdictRule: was a coffee slow, normal or fast, and did its pressure reach what was asked? From its line of the journal and its curve, one point
  every CURVE_SAMPLE_MS.

  ONE RULE ON TWO SIDES: verdict() in web/journal_viewer.html is the same one, with the same limits. A change here is made there too, and the other way;
  test/test_verdict.cpp and web/test_verdict.js give both sides the same real coffees (test/reference/verdict_journal.txt).

  The limits come from the 14 coffees of 2026-12-23 to 26: they compare a coffee with those, not with a good espresso, and are the same for every
  profile and target.
    low pressure   the pressure asked, steady for VERDICT_STEADY_POINTS, is missed by more than VERDICT_SHORT_TENTHS on average, over 2 s at least, although
                   the pump gave all it can for 3 s (it is "no resistance" on the page)
    slow, fast     the cup over the time since VERDICT_FROM_TENTHS
  None for a coffee that did not go to its end, with less than 10 g (a rinse), or whose curve has no pressure or no pump. ("Manual" and "Time" have no
  line at all: nobody asks for them.)

  Whole numbers only: tenths of bar, of g and of a second, so that a value just on a limit falls on the same side on the page and here. No hardware.
*/

#pragma once
#include "../../common/model/Verdict.h"
#include "../storage/JournalLine.h"

static const uint8_t VERDICT_FROM_TENTHS = 10;       // 1 bar: the water goes through the puck (FROM_BAR on the page)
static const uint8_t VERDICT_SHORT_TENTHS = 30;      // 3 bar (SHORT_BAR)
static const uint8_t VERDICT_FULL_TENTHS_S = 30;     // 3 s (FULL_PUMP_S)
static const uint8_t VERDICT_SLOW_TENTHS = 10;       // 1.0 g/s (SLOW)
static const uint8_t VERDICT_FAST_TENTHS = 19;       // 1.9 g/s (FAST)
static const uint8_t VERDICT_CUP_MIN_TENTHS = 100;   // 10 g
static const uint8_t VERDICT_POINT_TENTHS_S = CURVE_SAMPLE_MS / 100;   // the time between two points
static const uint8_t VERDICT_STEADY_POINTS = 2000 / CURVE_SAMPLE_MS;   // 2 s

// pressures, setpoints (tenths of bar) and pumps (%): count points each. nullptr: the curve has no such value (no setpoint: no phase asked for a pressure)
inline Verdict verdictOf(const JournalEntry &line, const uint8_t *pressures, const uint8_t *setpoints, const uint8_t *pumps, uint16_t count) {
  Verdict verdict;
  if (!wentToItsEnd(line) || line.cupTenths < VERDICT_CUP_MIN_TENTHS || pressures == nullptr || pumps == nullptr || count == 0) {
    return verdict;
  }

  uint16_t first = 0;
  while (first < count && pressures[first] < VERDICT_FROM_TENTHS) {
    first++;
  }
  if (first == count) {
    return verdict;
  }
  uint16_t last = count - 1;   // the pump still on: after it come the last drops
  while (last > 0 && pumps[last] <= 5) {
    last--;
  }

  // A curve that is full stops before the coffee: its duration is then the one of the line
  const int32_t curveTenths = (int32_t)count * VERDICT_POINT_TENTHS_S, lineTenths = (int32_t)line.duration * 10;
  const int32_t tenths = lineTenths > curveTenths ? lineTenths - (first + 1) * (int32_t)VERDICT_POINT_TENTHS_S
                                                  : ((int32_t)last - first) * VERDICT_POINT_TENTHS_S;
  if (tenths <= 0) {
    return verdict;
  }

  int32_t missing = 0;   // tenths of bar, over the steady points
  uint16_t steady = 0, full = 0;
  for (uint16_t i = 0; i <= last; i++) {
    if (pumps[i] >= 99 && pressures[i] > VERDICT_FROM_TENTHS) {
      full++;
    }
    // (from the first bar on: "Flat" holds its setpoint while the group and the puck still fill, no pressure is missing yet)
    if (setpoints != nullptr && i >= first && i >= VERDICT_STEADY_POINTS && setpoints[i] >= 20 &&
        abs((int16_t)setpoints[i] - setpoints[i - VERDICT_STEADY_POINTS]) < 2) {
      missing += (int16_t)setpoints[i] - pressures[i];
      steady++;
    }
  }
  verdict.lowPressure = steady >= VERDICT_STEADY_POINTS && missing > (int32_t)VERDICT_SHORT_TENTHS * steady &&
                        full * VERDICT_POINT_TENTHS_S >= VERDICT_FULL_TENTHS_S;

  // (cup / time against a limit, both multiplied: no division, nothing rounded)
  const int32_t cup = (int32_t)line.cupTenths * 10;
  verdict.speed = cup < VERDICT_SLOW_TENTHS * tenths ? Verdict::SLOW : cup > VERDICT_FAST_TENTHS * tenths ? Verdict::FAST : Verdict::NORMAL;
  const int32_t rate = ((int32_t)line.cupTenths * 100 + tenths / 2) / tenths;
  verdict.rateHundredths = rate > 9999 ? 9999 : (uint16_t)rate;
  return verdict;
}
