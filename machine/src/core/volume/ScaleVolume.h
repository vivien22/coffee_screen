/*
  ScaleVolume: the Volume of an extraction weighed by the Bluetooth scale (the sources of the volume: docs/profiles/ARCHITECTURE.md). The cup is the
  WEIGHT since the start of the extraction (1 g = 1 ml of the target); the water (In - Out), its flow and the loss stay those of the
  flow sensors: the pre-infusion, the "Auto" pre-infusion, the heater and the calibration of the loss keep reading them.

  Both run side by side: begin(), update() and end() also drive the FlowVolume, so that the controller can go on with it at once,
  without a jump, when the scale is lost during an extraction.

  The cup may be moved on the scale, or the scale go quiet, for a moment (asked by the user 2026-12-19): the weight is DISTURBED when
  no weight comes for SCALE_TIMEOUT_MS, when it falls SCALE_DROP_G under the start or SCALE_LIFT_G under the highest of the last
  samples, or when it rises SCALE_JUMP_G more than the water that went in (a hand on the cup). While disturbed the cup is the last
  good weight plus what the flow sensors counted since (the tare is never changed); the screen goes on showing the raw weight. The
  weight is followed again once it has been steady for SCALE_STABLE_MS and fits that estimate (between the last good weight less
  SCALE_RECOVER_UNDER_G and the estimate plus SCALE_RECOVER_TOL_G). The scale is LOST (healthy() false: the flow sensors take over,
  to the end) only when the cup is off it, or no weight comes, for SCALE_DISTURB_MAX_MS. A weight that stays wrong keeps the
  estimate. A result that is an estimate (estimated()) calibrates nothing.

  The stop before the target is learned on the weight, with its own delay (SCALE_STOP_* in Config.h): the weight comes late (filter of
  the scale, Bluetooth, the phone) and the drops of the puck go on after the stop, the delay takes both. Between two samples the cup
  goes on at the flow of the weight, for SCALE_EXTRAPOLATE_MAX_MS at most.

  The scale tared right after the start (asked by the user 2026-12-21: the pump does not wait for the tare, see
  MachineControl::startPushed()): when the machine has asked for a tare (expectTare()), the weight falls from the weight at the start to
  about 0 a moment later. That fall is the tare, not the cup taken away: the zero of the cup is taken AGAIN on that weight (rezero()),
  once, and only within TARE_WINDOW_MS of the start. Everything that compares two weights starts again from it (the samples of the
  lift and of the jump, the flow of the weight, a disturbance in progress): no weight from before the tare is ever compared with one
  from after it. The tared weight is recognised by where it lands (within TARE_ARRIVED_G of 0) and by its step from what the scale
  would read without a tare (at least TARE_ZERO_G, and half the weight at the start: the noise of a light cup is not a tare).
  What fell into the cup before the tared weight arrived is not counted: the scale has taken it into its zero. Without a tare in the
  window the zero stays the weight at the start; a tare that comes later is a weight that falls (disturbed, then lost).

  The last good weight is kept: a disturbance while the drops after the stop are measured ends that measure (nothing learned) and the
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
#include "../../common/config/Config.h"

class ScaleVolume : public Volume {
  public:
    ScaleVolume(FlowVolume &flow, Scale &scale);

    // The scale can be used for an extraction that starts now: a weight came a moment ago
    bool ready(uint32_t now) const { return scale_.fresh(now); }

    // The scale is not lost for the extraction in progress (see the top of the file)
    bool healthy() const { return !lost_; }
    // The weight is not followed at this moment: the cup is estimated
    bool disturbed() const { return disturbed_; }
    // The result of the extraction is an estimate (disturbed at the stop and not back since): it calibrates nothing
    bool estimated() const { return estimated_; }

    void begin() override;
    void update(uint32_t now) override;
    void end() override { flow_.end(); }

    // The scale has just been asked to tare (the extraction started at now, on a weight that was not 0): its tared weight, if it
    // comes within TARE_WINDOW_MS, is the new zero of the cup (see the top of the file). Call it right after begin().
    void expectTare(uint32_t now);

    // How fast the delay of the stop is learned (a setting of the phone)
    void setLearningGain(float gain) { stopDelay_.setGain(gain); }

    // The zero of the cup: the weight when the extraction started, or the tared weight that came after it
    float tareGrams() const { return tareG_; }

    // The water stays the one of the flow sensors
    float waterMl() override { return flow_.waterMl(); }
    float waterLiveMl() override { return flow_.waterLiveMl(); }
    float waterRateMlPerSec() override { return flow_.waterRateMlPerSec(); }
    float cupRateMlPerSec() override { return rateG_; }   // the one of the weight: the water enters the boiler faster than it fills the cup
    float inMl() override { return flow_.inMl(); }
    float outMl() override { return flow_.outMl(); }

    // The weight in the cup since begin(), MANUAL or not (the scale weighs what is in the cup in both)
    float cupMl(bool manual) override;
    float cupLiveMl(bool manual) override { (void)manual; return cupLiveG_; }

    float anticipationMl() override { return stopDelay_.anticipationMl(rateG_); }
    // The water and the flow at the stop given by the controller are those of the flow sensors: the weight and its flow are taken here
    void beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool teaches) override;
    void cancelSettle() override { stopDelay_.cancel(); }
    bool settlePending() const override { return stopDelay_.pending(); }
    uint32_t settleMs() const override { return stopDelay_.settleMs(); }
    bool settle(uint32_t now) override;
    void setStopDelaySeconds(float seconds) override { stopDelay_.setSeconds(seconds); }
    float stopDelaySeconds() const override { return stopDelay_.seconds(); }
    bool stopDelayLearned() override { return stopDelay_.takeChanged(); }

  private:
    // The weight is not followed any more for now: the cup goes on from anchorG (see the top of the file)
    void disturb(uint32_t now, float anchorG);
    // Follow the estimate, and go back to the weight when it is steady and fits
    void updateDisturbed(uint32_t now);
    // The cup of the flow sensors (In - Out - loss), never under 0
    float flowCupMl();
    // The tare that was asked has arrived with the last weight (see the top of the file)
    bool tareArrived(uint32_t now) const;
    // The last weight is the new zero of the cup: everything restarts from it
    void rezero();
    // The samples kept for the lift and the jump start again from the weight of the last sample (the cup: weight)
    void restartRecent(float weight);

    FlowVolume &flow_;
    Scale &scale_;
    StopDelay stopDelay_;
    float tareG_ = 0.0f;       // the zero of the cup: the weight when the extraction started (or the tared weight, see expectTare())
    bool tareExpected_ = false;   // a tare was asked at the start and has not come yet (TARE_WINDOW_MS at most)
    uint32_t tareAskedAt_ = 0;
    float cupG_ = 0.0f;        // the last good weight in the cup (since the start)
    float cupLiveG_ = 0.0f;    // the same, carried on at the flow since that sample
    float rateG_ = 0.0f;       // the flow into the cup (g/s) at the last good sample
    uint32_t now_ = 0;         // the time of the last update()
    float recentG_[SCALE_LIFT_SAMPLES] = {};   // the last weights since the start (one per sample of the scale), for the lift
    uint8_t recentCount_ = 0;
    uint8_t recentNewest_ = 0;
    uint32_t recentAt_ = 0;    // the time of the sample last added
    float recentWater_[SCALE_LIFT_SAMPLES] = {};   // the water sent at each of those weights, for the jump
    float goodCupMl_ = 0.0f;   // flowCupMl() at the last good weight
    bool disturbed_ = false;
    bool lost_ = false;
    bool estimated_ = false;   // see estimated()
    bool frozen_ = false;      // the measure after the stop was ended by a disturbance: the result does not move
    float anchorG_ = 0.0f;     // the last good weight before the disturbance
    float anchorCupMl_ = 0.0f; // flowCupMl() then
    float seenG_ = 0.0f;       // the last weight seen while disturbed
    uint32_t seenAt_ = 0;
    uint32_t steadySince_ = 0; // the weight has not jumped since then
    uint32_t cleanSince_ = 0;  // the samples older than this are not used for the flow (after a disturbance)
    bool cleaned_ = false;     // cleanSince_ applies
    bool gone_ = false;        // the cup is off the scale, or no weight
    uint32_t goneSince_ = 0;
};
