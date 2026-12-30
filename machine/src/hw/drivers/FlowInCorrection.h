/*
  FlowInCorrection: the water that went through the In sensor, from its pulses.

  The In sensor (a small turbine at the inlet of the pump) does not give the same number of pulses per millilitre at every flow:
  weighed on the machine on 2026-12-22 (21 points of 25 s, cold water, valve open and closed, 0.6 to 5.3 ml/s, 0 to 11.4 bar,
  see docs/DOCUMENTATION.md, "Calibration of the flow sensors"), it reads too little under 2.5 ml/s (0.16 to 0.21 ml/s missing
  under 2 ml/s), 2 to 4 % too much from 3 to 5.3 ml/s, and about 0.1 ml/s less again against 10 bar than against none. The real
  flow follows a straight line of the flow read with FLOW_K_FACTOR_IN, plus a term of the pressure:

      real = FLOW_IN_GAIN x read + FLOW_IN_OFFSET_ML_S + FLOW_IN_PRESSURE_ML_S_PER_BAR x max(0, bar - FLOW_IN_PRESSURE_FROM_BAR)

  which leaves 0.01 ml/s (valve closed) and 0.04 ml/s (valve open) of error on those points (0.18 and 0.13 before).

  The line does not go through zero, so it is applied only to a time when the sensor gave pulses: no pulse is no water, whatever
  the pressure. A flow too small for a pulse in every FLOW_UPDATE_MS (under 0.34 ml/s read) leaves counts without any: FlowInGap gives
  them the offset too, at the next pulse, when they lasted FLOW_IN_GAP_MAX_MS at most (weighed 2026-12-30, valve closed: 0.17 ml/s
  counted for 0.42, 0.25 for 0.44). After a longer time it is a start or a pulse alone, not a flow: nothing is added. The pressure
  term is not: it reads a little too much already at these flows.

  Plain arithmetic, no hardware: tested on the computer (test_flow_in_correction).
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

// The water (ml) of `pulses` pulses of In counted in `durationMs`, the pressure being `bar` (0 when it is not known: the line alone)
inline float flowInCorrectedMl(uint16_t pulses, uint32_t durationMs, float bar) {
  if (pulses == 0 || durationMs == 0) {
    return 0.0f;
  }
  const float seconds = durationMs / 1000.0f;
  const float overBar = bar > FLOW_IN_PRESSURE_FROM_BAR ? bar - FLOW_IN_PRESSURE_FROM_BAR : 0.0f;
  return FLOW_IN_GAIN * (pulses / FLOW_K_FACTOR_IN) + (FLOW_IN_OFFSET_ML_S + FLOW_IN_PRESSURE_ML_S_PER_BAR * overBar) * seconds;
}

// The counts without a pulse since the last one that had some
class FlowInGap {
  public:
    void reset() { emptyMs_ = NO_PULSE_YET; }   // the next pulse is a start

    // The water (ml) that these counts let through, to add to a count of `pulses`. Changes nothing: the live volume asks for it too.
    float ml(uint16_t pulses) const {
      return pulses > 0 && emptyMs_ <= FLOW_IN_GAP_MAX_MS ? FLOW_IN_OFFSET_ML_S * (emptyMs_ / 1000.0f) : 0.0f;
    }

    // A count is over
    void counted(uint16_t pulses, uint32_t durationMs) {
      if (pulses > 0) {
        emptyMs_ = 0;
      } else if (emptyMs_ <= FLOW_IN_GAP_MAX_MS) {   // (over it, it stays over it)
        emptyMs_ = durationMs < NO_PULSE_YET ? emptyMs_ + durationMs : NO_PULSE_YET;
      }
    }

  private:
    static const uint32_t NO_PULSE_YET = FLOW_IN_GAP_MAX_MS + 1;
    uint32_t emptyMs_ = NO_PULSE_YET;
};
