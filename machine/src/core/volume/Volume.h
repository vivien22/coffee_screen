/*
  Volume: where the water of an extraction is counted. ExtractionController (the sequencer of the phases) asks it "how much water
  went through?", "how much is in the cup?", "how much will still come after a stop?" and never reads the volume sensors itself.

  Two implementations, chosen by CupCounter (volume/CupCounter.h), see docs/profiles/ARCHITECTURE.md:
  FlowVolume (volume/FlowVolume.h): the flow sensors, (In - Out) - loss.
  ScaleVolume (volume/ScaleVolume.h): the cup weighed by the Bluetooth scale (the GaggiMate "volumetric" target).

  "Water" is In - Out: what stays in the system. The cup is the water minus what does not reach it (a loss, for FlowVolume).
  Each implementation owns the stop delay it learns: its error is measured on its own sensors.
*/

#pragma once
#include <stdint.h>

class Volume {
  public:
    virtual ~Volume() {}

    // A new extraction starts: the counters restart, the measure of a previous stop ends.
    virtual void begin() = 0;

    // Called on every pass with its time: what the source follows by itself (the weight of the scale). The flow sensor is read by the
    // machine, before this (MachineControl::updatePressure()).
    virtual void update(uint32_t now) = 0;

    // The extraction is over: the counting stops (the values are kept).
    virtual void end() = 0;

    // Water that stays in the system since begin() (ml): rounded to the pulses counted, and at this very moment (the pulses not
    // converted yet included).
    virtual float waterMl() = 0;
    virtual float waterLiveMl() = 0;
    // Its flow (ml/s), can be negative
    virtual float waterRateMlPerSec() = 0;

    // The flow into the cup as this source sees it (ml/s), can be negative: when the target will be reached (WaterEnd.h)
    virtual float cupRateMlPerSec() = 0;

    // The water counted by the sensors, In and Out (ml), for the journal
    virtual float inMl() = 0;
    virtual float outMl() = 0;

    // Water in the cup: the water, minus what does not reach the cup (not in MANUAL: manual is true). In ml (or in g, weighed), not
    // rounded: whoever shows or keeps it rounds it, once. The first one is never below 0, the second one can be.
    virtual float cupMl(bool manual) = 0;
    virtual float cupLiveMl(bool manual) = 0;

    // ----- The stop before the target -----
    // Water still to come if the pump stopped now (ml): the pump stops when the cup plus this reaches the target
    virtual float anticipationMl() = 0;
    // The pump just stopped at the end of the main phase: the water that comes next is measured, for the result and, if this end may
    // teach (teaches), to learn the delay
    virtual void beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool teaches) = 0;
    virtual void cancelSettle() = 0;
    virtual bool settlePending() const = 0;
    virtual uint32_t settleMs() const = 0;   // how long that measure lasts, from the stop
    // Called on every pass while settlePending(): true once, when the water after the stop is known
    virtual bool settle(uint32_t now) = 0;
    // The delay (seconds of flow), saved by the machine when stopDelayLearned() says it changed
    virtual void setStopDelaySeconds(float seconds) = 0;
    virtual float stopDelaySeconds() const = 0;
    virtual bool stopDelayLearned() = 0;
};
