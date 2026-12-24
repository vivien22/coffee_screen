/*
  PuckResistance: tells when the puck starts to resist during an "Auto" pre-infusion (asked by the user 2026-12-05). Pure logic: no
  sensor, no clock of its own (tested by test/test_puck_resistance.cpp).

  While the puck fills, the water goes freely into it; once it is full the pressure rises. ONE of two signals is judged on a pass:

    - the pressure, when it can be trusted (decided by the user 2026-12-24): the puck resists when it stays at
      PREINFUSION_AUTO_PRESSURE_BAR or more;
    - else, and only then, the flow of the water that stays in the system (In - Out, ml/s). The pressure rises up to the OPV, which
      opens: the flow In drops and the flow Out appears (In + Out stays about the same), so In - Out drops twice as fast as In alone.
      The puck resists when that flow stays under PREINFUSION_AUTO_DROP_PERCENT of the highest flow seen since begin(). A highest flow
      under PREINFUSION_AUTO_MIN_PEAK_ML_PER_S is not judged (the pump hardly runs: no water is no resistance, the no-flow safety of
      ExtractionController handles it).

  Either must last PREINFUSION_AUTO_CONFIRM_MS, counted again when the signal changes (the transducer has just failed, or is good again).
  The first PREINFUSION_AUTO_SETTLE_MS are not judged (the pump starts, its flow climbs).

  When the puck never resists, at the timeout of the phase the extraction goes on to its main phase
  (ExtractionController::puckTimedOut()).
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
      resistsSince_ = 0;
      resists_ = false;
    }

    // Called on every pass with the flow of the water that stays (ml/s) and the filtered pressure (bar), if it can be trusted: true once
    // the puck resists
    bool tick(uint32_t now, float netMlPerS, float bar = 0.0f, bool pressureValid = false) {
      if ((uint32_t)(now - startedAt_) < PREINFUSION_AUTO_SETTLE_MS) {
        return false;   // the pump starts
      }

      // Followed with a pressure too: the flow has to be judged at once if the transducer fails during the phase
      if (netMlPerS > peak_) {
        peak_ = netMlPerS;
      }

      const bool resists = pressureValid ? bar >= PREINFUSION_AUTO_PRESSURE_BAR : flowDropped(netMlPerS);
      if (!resists) {
        resists_ = false;   // a short peak of the pressure, or a short dip of the flow, is forgotten
        return false;
      }

      if (!resists_ || pressureValid != byPressure_) {
        resists_ = true;
        byPressure_ = pressureValid;
        resistsSince_ = now;
      }
      return (uint32_t)(now - resistsSince_) >= PREINFUSION_AUTO_CONFIRM_MS;
    }

    // The highest flow seen (ml/s), for the trace
    float peak() const { return peak_; }   // read by the tests only

  private:
    // The flow is well under the highest one, which was a real flow
    bool flowDropped(float netMlPerS) const {
      return peak_ >= PREINFUSION_AUTO_MIN_PEAK_ML_PER_S && netMlPerS <= peak_ * (PREINFUSION_AUTO_DROP_PERCENT / 100.0f);
    }

    uint32_t startedAt_ = 0;
    float peak_ = 0.0f;
    uint32_t resistsSince_ = 0;
    bool resists_ = false;      // the signal has said so since resistsSince_, not long enough yet
    bool byPressure_ = false;   // that signal is the pressure (else the flow)
};
