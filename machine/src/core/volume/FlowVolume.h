/*
  FlowVolume: the Volume of the machine without a scale. The water is In - Out of the flow sensors, the cup is that water minus the loss (see "The
  target volume" in Config.h), and the pump is stopped before the target by the delay StopDelay.h learns.
  The flow sensor is shared with the rest of the machine (the no-flow safety and the flow limit read the volume In), which
  reads it once per pass, in every mode: nothing here calls FlowSensor::update().
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../hw/drivers/FlowSensor.h"
#include "Volume.h"
#include "StopDelay.h"
#include "FirstDrop.h"

class FlowVolume : public Volume {
  public:
    explicit FlowVolume(FlowSensor &flow);

    void begin() override;
    void update(uint32_t) override {}   // nothing: the machine reads the flow sensor itself, once per pass (MachineControl::updatePressure())
    void end() override;

    // The pressure on every pass of an AUTO extraction: once it says the puck is full (PUCK_FULL_* in Config.h), the cup is the water
    // counted since then, less a small loss (barLoss), instead of the water since the start less the loss. elapsedMs: the time of the
    // extraction (its pauses left out), which the first drop counts in.
    void watchPressure(uint32_t elapsedMs, float bar, bool valid);
    bool countedFromPressure() const { return puckFull_; }
    // The result of the extraction is an estimate: the pressure was read and never held 1 bar, and little water went through. The cup,
    // kept at 0 until the stop, is then In - Out - loss (cupMl()); it calibrates nothing.
    bool estimated() const { return estimated_; }
    // The water that was there at 1 bar, moved by the first drop (FirstDrop.h: a puck that took more water before the drop leaves less
    // in the cup)
    float pressureOffsetMl() const { return puckFull_ ? puckFullMl_ - firstDrop_.correctionMl() : 0.0f; }

    // The first drop (volume/FirstDrop.h): used in this extraction (ShotProfile::countsFirstDrop(), given after begin()), the values
    // learned for the profile, the weight of the scale on every pass of a weighed extraction, and what was found
    void useFirstDrop(bool on) { firstDropOn_ = on; }
    bool firstDropUsed() const { return firstDropOn_; }
    FirstDrop &firstDrop() { return firstDrop_; }
    const FirstDrop &firstDrop() const { return firstDrop_; }
    void weighFirstDrop(uint32_t elapsedMs, float grams) {
      if (firstDropOn_) {
        firstDrop_.weigh(elapsedMs, grams, waterLiveMl());
      }
    }
    void setBarLossMl(float ml) { barLossMl_ = ml; }
    // All that is not in the cup, for the journal and the arc
    float effectiveLossMl() const { return puckFull_ ? pressureOffsetMl() + barLossMl_ : lossMl_; }

    float waterMl() override { return flow_.getNetVolume(); }
    float waterLiveMl() override { return flow_.getNetVolumeLive(); }
    float waterRateMlPerSec() override { return (flow_.getInflowRate() - flow_.getOutflowRate()) / 60.0f; }   // the sensors return ml/min

    float cupRateMlPerSec() override { return waterRateMlPerSec(); }

    float inMl() override { return flow_.getVolumeIn(); }
    float outMl() override { return flow_.getVolumeOut(); }

    float cupMl(bool manual) override;
    float cupLiveMl(bool manual) override;

    // Water that does not end in the cup (ml), the setting of the user corrected by CAL: only this source has a loss
    void setLossMl(float ml) { lossMl_ = ml; }

    float anticipationMl() override { return stopDelay_.anticipationMl(waterRateMlPerSec()); }
    // Nothing is learned from a weak flow (STOP_LEARN_MIN_ML_PER_S): it is too noisy; nor from an estimate
    void beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool teaches) override {
      stopDelay_.beginSettle(now, waterAtStop, rateAtStop, teaches && rateAtStop >= STOP_LEARN_MIN_ML_PER_S && !estimated_);
    }
    void cancelSettle() override { stopDelay_.cancel(); }
    bool settlePending() const override { return stopDelay_.pending(); }
    uint32_t settleMs() const override { return stopDelay_.settleMs(); }
    bool settle(uint32_t now) override { return stopDelay_.settle(now, waterLiveMl()); }
    void setStopDelaySeconds(float seconds) override { stopDelay_.setSeconds(seconds); }
    float stopDelaySeconds() const override { return stopDelay_.seconds(); }
    bool stopDelayLearned() override { return stopDelay_.takeChanged(); }
    void setLearningGain(float gain) { stopDelay_.setGain(gain); }   // setting "flowgain"

  private:
    // No sign that the puck is full, though the pressure is read: the count since the start less the loss is not to be trusted yet
    bool puckInDoubt();

    FlowSensor &flow_;
    float lossMl_ = DEFAULT_LOSS_ML;   // water that does not end in the cup (setting)
    StopDelay stopDelay_;
    float barLossMl_ = DEFAULT_BAR_LOSS_ML;
    bool puckFull_ = false;
    bool pressureRising_ = false;   // 1 bar reached, not yet held PUCK_FULL_HOLD_MS
    bool pressureSeen_ = false;     // a pressure that can be trusted was given in this extraction
    bool ended_ = false;            // the pump has stopped: the cup is a result
    bool estimated_ = false;        // see estimated()
    float puckFullMl_ = 0.0f;       // the water when it reached 1 bar
    uint32_t pressureRoseAt_ = 0;
    bool firstDropOn_ = false;
    FirstDrop firstDrop_;
};
