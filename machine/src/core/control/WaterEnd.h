/*
  WaterEnd: says that the water of an extraction is about to stop. The heat given to the element takes more than ten seconds to reach the
  water: what is heated for the last seconds of water comes too late and makes the overshoot after a coffee. So the heater stops heating
  for the water WATER_END_S before its end (HeaterController::update()), WARM_END_S for the warm up of the cup.

  The end is predicted from what is left: the volume to the target divided by the flow into the cup (smoothed), the time of a phase
  that has one, or the nearer of the two. Nothing left to count (a stop by hand) or hardly any flow: no prediction, never "ending".
  Once ending, it is taken back only if more than WATER_END_BACK_S are left over that: a small change of the flow does not switch it.

  Pure logic (no Arduino), one step every VOLUME_PERIOD_MS (test/test_water_end.cpp).
*/

#pragma once
#include "../../common/config/Config.h"

class WaterEnd {
  public:
    void reset() {
      rate_ = 0.0f;
      ending_ = false;
    }

    // mlLeft: water still to come before the pump stops; secondsLeft: time before it stops; negative = this one does not say.
    // rateMlPerSec: the flow into the cup.
    // early: how long before the end it is said.
    void step(float mlLeft, float rateMlPerSec, float secondsLeft, float early = WATER_END_S) {
      rate_ += (rateMlPerSec - rate_) * (VOLUME_PERIOD_MS / 1000.0f) / WATER_END_RATE_TAU_S;
      float left = secondsLeft;
      if (mlLeft >= 0.0f && rate_ >= WATER_END_MIN_RATE) {
        const float seconds = mlLeft / rate_;
        left = (left < 0.0f || seconds < left) ? seconds : left;
      }
      ending_ = left >= 0.0f && left <= (ending_ ? early + WATER_END_BACK_S : early);
    }

    bool ending() const { return ending_; }

  private:
    float rate_ = 0.0f;
    bool ending_ = false;
};
