/*
  HoldMeasure: what a phase that regulates a pressure gives at its end, the pressure it held and the flow through the puck (In - Out). The
  phase after it may hold that flow ("flow": -1 in the JSON, see PumpController.h, PUMP_HOLD_MEASURED_FLOW).

  Nobody knows when a phase will end, so both are followed all along with a low-pass filter (HELD_FLOW_TAU_S): with 1 s it says the
  same as a mean over the last 2 s. One reading of the flow would be far too coarse: a pulse of In in 250 ms is 0.3 ml/s, half of the
  flow of a fine grind.

  Pure logic (no Arduino): tested with the pump that uses it (test/test_pump_controller.cpp).
*/

#pragma once
#include "../../common/config/Config.h"

class HoldMeasure {
  public:
    // A step of the regulation. bar: 0 when the pressure cannot be trusted, so it is not held
    void step(float setpointBar, float bar, float flowMlPerS, float dtSeconds) {
      const float part = started_ ? dtSeconds / (HELD_FLOW_TAU_S + dtSeconds) : 1.0f;   // it starts from the first reading
      started_ = true;

      setpointBar_ = setpointBar;
      bar_ += part * (bar - bar_);
      flowMlPerS_ += part * (flowMlPerS - flowMlPerS_);
    }

    // The pump was stopped (no water) during the phase: what was measured is not the puck
    void interrupt() { interrupted_ = true; }

    // The phase held its pressure to its end, so its flow is the one of the puck at that pressure
    bool held() const { return started_ && !interrupted_ && bar_ >= neededBar(); }

    bool interrupted() const { return interrupted_; }
    float neededBar() const { return setpointBar_ - HELD_FLOW_PRESSURE_MARGIN_BAR; }
    float bar() const { return bar_; }
    float flowMlPerS() const { return flowMlPerS_; }

  private:
    float setpointBar_ = 0.0f;
    float bar_ = 0.0f;
    float flowMlPerS_ = 0.0f;
    bool started_ = false;
    bool interrupted_ = false;
};
