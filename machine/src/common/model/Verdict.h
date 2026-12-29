/*
  Verdict: how the coffee that is shown ran, for the scale on the ring around it (asked by the owner 2026-12-29): plain data of the snapshot. The
  rule that gives it: control/VerdictRule.h.
*/

#pragma once
#include <stdint.h>

struct Verdict {
  enum Speed : uint8_t { NONE, SLOW, NORMAL, FAST };   // NONE: nothing to say of this coffee, the ring stays empty

  Speed speed = NONE;
  bool lowPressure = false;        // the pressure asked was not reached although the pump gave all it could
  uint16_t rateHundredths = 0;     // the flow in the cup, hundredths of g/s (or ml/s)

  bool operator==(const Verdict &other) const {
    return speed == other.speed && lowPressure == other.lowPressure && rateHundredths == other.rateHundredths;
  }
  bool operator!=(const Verdict &other) const { return !(*this == other); }
};
