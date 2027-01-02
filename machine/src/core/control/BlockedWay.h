/*
  BlockedWay: the way out of the water is closed (the blind basket of "Clean", the steam wand of "Descale"), told by the flow sensors alone, for a
  utility without a pressure to trust (the owner's idea, 2027-01-02). The pump then only pushes water back through the OPV, if it opens at all: In - Out
  falls to about 0.

  Blocked: no BLOCKED_NET_ML more of In - Out for BLOCKED_MS, once the pump has taken NO_FLOW_MIN_ML from the tank. Before that water it is not said:
  an empty tank gives In = Out = 0 too, and is left to NoFlowWatch.h. A tank that empties later in the same run of the pump is taken for a closed way:
  the wand pauses "Descale", and a phase of "Clean" goes to its end, the pump dry for its 10 s at most; the next time the pump starts, no water comes and
  NoFlowWatch says so. A phase that ends on its water does not wait for that: NoFlowWatch watches it all along (ExtractionController::waterMissing()). And a
  way that still holds its pressure when the pump starts, behind an OPV that lets nothing back, takes no water either: it is taken for an empty tank.

  Pure logic (no Arduino): the time and the volumes are given by the caller (test/test_blocked_way.cpp).
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

class BlockedWay {
  public:
    // The pump starts, or starts again after a pause
    void restart(uint32_t now, float inMl, float outMl) {
      startInMl_ = inMl;
      netMl_ = inMl - outMl;
      at_ = now;
      blocked_ = false;
    }

    // One pass with the pump on
    void tick(uint32_t now, float inMl, float outMl) {
      const float net = inMl - outMl;
      if (net - netMl_ >= BLOCKED_NET_ML) {
        netMl_ = net;
        at_ = now;
      } else if (net < netMl_) {
        netMl_ = net;   // In reads too little under pressure: followed down, so that the water is seen at once when the way opens
      }
      blocked_ = inMl - startInMl_ >= NO_FLOW_MIN_ML && (uint32_t)(now - at_) >= BLOCKED_MS;
    }

    bool blocked() const { return blocked_; }

  private:
    float startInMl_ = 0.0f;   // In when the pump started
    float netMl_ = 0.0f;       // In - Out at the last progress seen, or the lowest since
    uint32_t at_ = 0;          // time of that progress
    bool blocked_ = false;
};
