/*
  VolumeSource: where the volume of the extraction comes from. The sequencer of the extraction asks it
  "how much is in the cup?" and "has the target been reached?" and never looks at the flow sensors itself.

  Two implementations are planned (see docs/profiles/ARCHITECTURE.md):
    - FlowEstimateVolume: (In - Out) - loss, from the flow sensors (the current firmware, no scale).
    - ScaleVolume: the weight of a Bluetooth scale (the GaggiMate "volumetric" target).
  The machine chooses one at the start of an extraction: the scale when one is connected.

  Each source owns the delay it learns to stop the pump before the target (the water that still comes
  after a stop). The sequencer only says whether the pump is running and whether a flow limit applies.
*/

#pragma once
#include <stdint.h>

class VolumeSource {
  public:
    virtual ~VolumeSource() {}

    // A new extraction begins: forget the previous volumes, restart the counters.
    virtual void begin(uint32_t now) = 0;

    // Called on every pass of the loop. pumpRunning: the pump is on in the current phase.
    // flowLimited: the flow limit applies (the stop delay is then not learned: see FlowEstimateVolume).
    virtual void update(uint32_t now, bool pumpRunning, bool flowLimited) = 0;

    // Volume in the cup (ml, or grams for a scale), rounded, never below 0.
    virtual float cupVolume() const = 0;

    // The same at this very moment, not rounded, can be negative: used for the target check.
    virtual float cupVolumeNow() const = 0;

    // Water that is going to reach the cup after the pump has stopped (ml per second). The sequencer
    // multiplies it by stopDelaySeconds() to stop the pump before the target.
    virtual float rateMlPerSecond() const = 0;

    // Seconds of flow the pump is stopped before the target. Learned by the source.
    virtual float stopDelaySeconds() const = 0;

    // Water that is heated by the boiler (feedforward of the heater), ml/s; 0 when nothing flows.
    virtual float heatedFlowMlPerSecond() const = 0;

    // Called by the sequencer when the pump has been stopped for the target: the source measures the water
    // that comes after the stop and learns from it. Returns true once when the final volume is known.
    virtual void endOfExtraction(uint32_t now) = 0;
    virtual bool takeSettled() = 0;
};
