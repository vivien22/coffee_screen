/*
  FlowVolume: the Volume of the machine without a scale. The water is In - Out of the flow sensors (Out is the sensor, or the
  estimate of OutEstimate.h without it), the cup is that water minus the loss (see "The target volume" in Config.h), and the
  pump is stopped before the target by the delay StopDelay.h learns.
  The flow sensor is shared with the rest of the machine (the no-flow safety and the flow limit read the volume In).
*/

#pragma once
#include <Arduino.h>
#include "../Config.h"
#include "../drivers/FlowSensor.h"
#include "Volume.h"
#include "StopDelay.h"
#include "OutEstimate.h"

class FlowVolume : public Volume {
  public:
    explicit FlowVolume(FlowSensor &flow);

    void begin() override;
    void update(uint32_t now, bool pressurePhase) override;
    void end() override;

    float waterMl() override { return flow_.getNetVolume() - estimatedOutMl(); }
    float waterLiveMl() override { return flow_.getNetVolumeLive() - estimatedOutMl(); }
    float waterRateMlPerSec() override { return (flow_.getInflowRate() - outRateMlPerMin()) / 60.0f; }

    float inMl() override { return flow_.getVolumeIn(); }
    float outMl() override { return flow_.getVolumeOut() + estimatedOutMl(); }

    uint16_t cupMl(bool manual) override;
    float cupLiveMl(bool manual) override;

    void setLossMl(float ml) override { lossMl_ = ml; }
    float lossMl() const override { return lossMl_; }

    float anticipationMl() override { return stopDelay_.anticipationMl(waterRateMlPerSec()); }
    // Nothing is learned from a weak flow (STOP_LEARN_MIN_ML_PER_S): it is too noisy
    void beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool learn) override {
      stopDelay_.beginSettle(now, waterAtStop, rateAtStop, learn && rateAtStop >= STOP_LEARN_MIN_ML_PER_S);
    }
    void cancelSettle() override { stopDelay_.cancel(); }
    bool settlePending() const override { return stopDelay_.pending(); }
    bool settle(uint32_t now) override { return stopDelay_.settle(now, waterLiveMl()); }
    void setStopDelaySeconds(float seconds) override { stopDelay_.setSeconds(seconds); }
    float stopDelaySeconds() const override { return stopDelay_.seconds(); }
    bool stopDelayLearned() override { return stopDelay_.takeChanged(); }
    void setLearningGain(float gain) { stopDelay_.setGain(gain); }   // setting "flowgain"

  private:
    // The flow sensors return ml/min; the estimate of the water of the OPV is 0 with the Out sensor
    float outRateMlPerMin() { return flow_.getOutflowRate() + estimatedOutRate() * 60.0f; }
#ifdef FLOW_OUT_SENSOR
    float estimatedOutMl() const { return 0.0f; }
    float estimatedOutRate() const { return 0.0f; }
#else
    float estimatedOutMl() const { return outEstimate_.ml(); }
    float estimatedOutRate() const { return outEstimate_.rateMlPerS(); }
    OutEstimate outEstimate_;
#endif

    FlowSensor &flow_;
    float lossMl_ = DEFAULT_LOSS_ML;   // water that does not end in the cup (setting)
    StopDelay stopDelay_;
};
