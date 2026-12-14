/*
  ScaleVolume: the Volume of an extraction weighed by the Bluetooth scale (docs/profiles/ARCHITECTURE.md, step 4). The cup is the
  WEIGHT since the start of the extraction (1 g = 1 ml of the target); the water (In - Out), its flow and the loss stay those of the
  flow sensors: the pre-infusion, the "Auto" pre-infusion, the heater and the calibration of the loss keep reading them.

  Both run side by side: begin(), update() and end() also drive the FlowVolume, so that the controller can go on with it at once,
  without a jump, when the scale is lost during an extraction (healthy() false: no weight for SCALE_TIMEOUT_MS, or the weight fell
  SCALE_DROP_G under the start: the cup was taken).

  The stop before the target is learned on the weight, with its own delay (SCALE_STOP_* in Config.h): the weight comes late (filter of
  the scale, Bluetooth, the phone) and the drops of the puck go on after the stop, the delay takes both. Between two samples the cup
  goes on at the flow of the weight, for SCALE_EXTRAPOLATE_MAX_MS at most.

  The last good weight is kept: a cup taken while the drops after the stop are measured ends that measure (nothing learned) and the
  result stays the weight it had. A cup being LIFTED passes through every weight on its way down: a weight more than SCALE_LIFT_G
  under the highest of the last SCALE_LIFT_SAMPLES is not followed, the result stays that peak (2026-12-11, journal #180 said 7 g
  for 60 g: the last sample before the drop of SCALE_DROP_G).
*/

#pragma once
#include <stdint.h>
#include "Volume.h"
#include "FlowVolume.h"
#include "Scale.h"
#include "StopDelay.h"
#include "../Config.h"

class ScaleVolume : public Volume {
  public:
    ScaleVolume(FlowVolume &flow, Scale &scale);

    // The scale can be used for an extraction that starts now: a weight came a moment ago
    bool ready(uint32_t now) const { return scale_.fresh(now); }

    // The scale can still be trusted for the extraction in progress (see the top of the file)
    bool healthy(uint32_t now) const;

    void begin() override;
    void update(uint32_t now, bool pressurePhase) override;
    void end() override { flow_.end(); }

    // How fast the delay of the stop is learned (a setting of the phone)
    void setLearningGain(float gain) { stopDelay_.setGain(gain); }

    // The weight when the extraction started
    float tareGrams() const { return tareG_; }

    // The water stays the one of the flow sensors
    float waterMl() override { return flow_.waterMl(); }
    float waterLiveMl() override { return flow_.waterLiveMl(); }
    float waterRateMlPerSec() override { return flow_.waterRateMlPerSec(); }
    float cupRateMlPerSec() override { return rateG_; }   // the one of the weight: the water enters the boiler faster than it fills the cup
    float inMl() override { return flow_.inMl(); }
    float outMl() override { return flow_.outMl(); }

    // The weight in the cup since begin(), MANUAL or not (the scale weighs what is in the cup in both)
    uint16_t cupMl(bool manual) override;
    float cupLiveMl(bool manual) override { (void)manual; return cupLiveG_; }

    // The loss belongs to the flow sensors (it is still calibrated, by the weight: see CoffeeMachine)
    void setLossMl(float ml) override { flow_.setLossMl(ml); }
    float lossMl() const override { return flow_.lossMl(); }

    float anticipationMl() override { return stopDelay_.anticipationMl(rateG_); }
    // The water and the flow at the stop given by the controller are those of the flow sensors: the weight and its flow are taken here
    void beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool learn) override;
    void cancelSettle() override { stopDelay_.cancel(); }
    bool settlePending() const override { return stopDelay_.pending(); }
    bool settle(uint32_t now) override;
    void setStopDelaySeconds(float seconds) override { stopDelay_.setSeconds(seconds); }
    float stopDelaySeconds() const override { return stopDelay_.seconds(); }
    bool stopDelayLearned() override { return stopDelay_.takeChanged(); }

  private:
    FlowVolume &flow_;
    Scale &scale_;
    StopDelay stopDelay_;
    float tareG_ = 0.0f;       // the weight when the extraction started
    float cupG_ = 0.0f;        // the last good weight in the cup (since the start)
    float cupLiveG_ = 0.0f;    // the same, carried on at the flow since that sample
    float rateG_ = 0.0f;       // the flow into the cup (g/s) at the last good sample
    uint32_t now_ = 0;         // the time of the last update()
    float recentG_[SCALE_LIFT_SAMPLES] = {};   // the last weights since the start (one per sample of the scale), for the lift
    uint8_t recentCount_ = 0;
    uint8_t recentNewest_ = 0;
    uint32_t recentAt_ = 0;    // the time of the sample last added
};
