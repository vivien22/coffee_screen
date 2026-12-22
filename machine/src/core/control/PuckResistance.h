/*
  PuckResistance: tells when the puck starts to resist during an "Auto" pre-infusion (asked by the user 2026-12-05), from the flow of
  the water that stays in the system (In - Out, ml/s). Pure logic: no sensor, no clock of its own (tested by test/test_puck_resistance.cpp).

  While the puck fills, the water goes freely into it: the flow In is high and nothing goes back through the OPV. Once the puck is full
  the pressure rises up to the OPV, which opens: the flow In drops and the flow Out appears (In + Out stays about the same), so In - Out
  drops twice as fast as In alone. The puck resists when that flow stays under PREINFUSION_AUTO_DROP_PERCENT of the highest flow seen
  since begin(), for PREINFUSION_AUTO_CONFIRM_MS. The first PREINFUSION_AUTO_SETTLE_MS are not judged (the pump starts, its flow
  climbs) and a highest flow under PREINFUSION_AUTO_MIN_PEAK_ML_PER_S is not either (the pump hardly runs: no water is no
  resistance, the no-flow safety of ExtractionController handles it).

  Without the OPV pressure (a pump level too low in the pre-infusion) the flow never drops this way: at the timeout of the
  phase the extraction goes on to its main phase (ExtractionController::puckTimedOut()).
  Later a pressure transducer will tell it instead.
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

class PuckResistance {
  public:
    // The pre-infusion starts now
    void begin(uint32_t now) {
      startedAt_ = now;
      peak_ = 0.0f;
      lowSince_ = 0;
      low_ = false;
    }

    // Called on every pass with the flow of the water that stays (ml/s): true once the puck resists (and from then on)
    bool tick(uint32_t now, float netMlPerS) {
      if ((uint32_t)(now - startedAt_) < PREINFUSION_AUTO_SETTLE_MS) {
        return false;   // the pump starts
      }
      if (netMlPerS > peak_) {
        peak_ = netMlPerS;
      }
      if (peak_ < PREINFUSION_AUTO_MIN_PEAK_ML_PER_S) {
        low_ = false;
        return false;
      }

      const bool dropped = netMlPerS <= peak_ * (PREINFUSION_AUTO_DROP_PERCENT / 100.0f);
      if (!dropped) {
        low_ = false;      // a short dip (the noise of the sensors) is forgotten
        return false;
      }
      if (!low_) {
        low_ = true;
        lowSince_ = now;
      }
      return (uint32_t)(now - lowSince_) >= PREINFUSION_AUTO_CONFIRM_MS;
    }

    // The highest flow seen (ml/s), for the trace
    float peak() const { return peak_; }   // read by the tests only

  private:
    uint32_t startedAt_ = 0;
    float peak_ = 0.0f;
    uint32_t lowSince_ = 0;
    bool low_ = false;
};
