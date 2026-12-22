/*
  NoFlowWatch: the no-flow safety. The pump runs but the water does not enter the boiler (an empty tank, a pump that lost its prime):
  NO_FLOW_TIMEOUT_MS without NO_FLOW_MIN_ML more of In, and the water is missing.

  It only watches. What is done about it is decided by the sequencer (ExtractionController::waterMissing()): an AUTO / profile
  extraction is paused, MANUAL and the warm up stop in error.

  A regulated pump that its own regulation holds at 0 (the pressure over the setpoint or the limit of the phase, a choked puck) moves
  no water by design: that time is not "no water". The reference follows meanwhile, so the safety counts again from the moment the
  pump runs again (a tank that emptied meanwhile is found NO_FLOW_TIMEOUT_MS later).

  Pure logic (no Arduino): the time and the volume In are given by the caller (test/test_no_flow_watch.cpp).
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

class NoFlowWatch {
  public:
    // The pump of a watched phase starts, or starts again after a pause: the reference restarts
    void restart(float inMl, uint32_t now) {
      inMl_ = inMl;
      at_ = now;
    }

    // One pass of a phase that is watched. inMl: the volume In so far; pumpHeld: the regulation holds the pump at 0.
    // True: the water is missing.
    bool missing(float inMl, uint32_t now, bool pumpHeld) {
      if (pumpHeld || inMl - inMl_ >= NO_FLOW_MIN_ML) {
        restart(inMl, now);   // held: nothing to judge; or the water moved: the progress seen
        return false;
      }
      return (uint32_t)(now - at_) >= NO_FLOW_TIMEOUT_MS;
    }

  private:
    float inMl_ = 0.0f;   // volume In at the last progress seen
    uint32_t at_ = 0;     // time of that progress
};
