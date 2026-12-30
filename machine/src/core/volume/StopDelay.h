/*
  StopDelay: the stop before the target (see "The stop before the target" in docs/DOCUMENTATION.md).

  When the pump stops the water goes on for a moment (the pulses not counted yet, the water in the pipes, the pump slowing down),
  so the pump is stopped a little BEFORE the target: the water still to come is the flow at that moment times a delay (seconds of
  flow, STOP_ANTICIPATION_MAX_ML at most).

  The delay is learned. After a stop at the end of the main phase the water keeps being measured for STOP_SETTLE_MS; the water that
  really came, divided by the flow at the stop, is the delay that would have been right, and the delay moves STOP_DELAY_GAIN of the
  way toward it (kept between 0 and STOP_DELAY_MAX_S). The machine saves it when takeChanged() says it changed.

  The scale (ScaleVolume.h) learns its own delay the same way, on the weight in the cup, with its own limits (SCALE_STOP_* in Config.h):
  the second constructor gives them. The words "water" and "ml" below are then grams in the cup.
  What still falls into the cup after the stop grows less than the flow (SCALE_STOP_FLOW_EXPONENT, from 19 weighed coffees), so the
  scale gives a reference flow: its delay is the one at that flow, and is shorter at a faster one, longer at a slower one.

  Pure logic (no Arduino): the time, the volumes and the flows are given by the caller (FlowVolume and ScaleVolume, which each hold one; test/test_anticipation.cpp).
*/

#pragma once

#include <stdint.h>

class StopDelay {
  public:
    // The delay of the flow sensors (STOP_DELAY_*, STOP_SETTLE_MS, STOP_ANTICIPATION_MAX_ML)
    StopDelay();

    // Another source with its own limits: the first delay, the highest one, how long the water after the stop is measured, and the
    // most that is ever anticipated. referenceRate: the flow at which the delay is the learned one (see above); 0 = the same at any flow
    StopDelay(float defaultSeconds, float maxSeconds, uint32_t settleMs, float maxAnticipation, float referenceRate = 0.0f);

    // How far each learning moves the delay (STOP_DELAY_GAIN unless set)
    void setGain(float gain) { gain_ = gain; }
    void setSeconds(float seconds) { seconds_ = seconds; }   // the saved delay, at start-up
    float seconds() const { return seconds_; }

    // The volume still to come if the pump stopped now, at netRateMlPerS (In - Out): the pump stops when the volume plus this
    // reaches the target.
    float anticipationMl(float netRateMlPerS) const;

    // The pump just stopped at the end of the main phase: the water that comes from now on is measured against netMl (In - Out at the
    // stop). learn: the flow at the stop (netRateMlPerS) can teach the delay.
    void beginSettle(uint32_t now, float netMl, float netRateMlPerS, bool learn);

    // The pump runs again (the flush, a new extraction): the water that comes is not the one of the stop any more, nothing is learned.
    void cancel();

    // Called on every pass while pending(): true once, when STOP_SETTLE_MS are over; the delay was learned then if it could be.
    // netMl: In - Out at this very moment.
    bool settle(uint32_t now, float netMl);

    bool pending() const { return pending_; }   // the water after a stop is being measured
    uint32_t settleMs() const { return settleMs_; }   // how long that measure lasts, from the stop

    // True once after the delay changed (worth a write of the EEPROM)
    bool takeChanged() {
      const bool was = changed_;
      changed_ = false;
      return was;
    }

  private:
    // The water still to come for one second of delay, at that flow: the flow itself, or what it counts for (referenceRate_)
    float waterPerSecond(float rate) const;

    float seconds_;
    float maxSeconds_;
    uint32_t settleMs_;
    float maxAnticipation_;
    float referenceRate_;
    float gain_;
    bool pending_ = false;
    bool learning_ = false;
    bool changed_ = false;
    float stopNetMl_ = 0.0f;     // In - Out when the pump stopped
    float stopNetRate_ = 0.0f;   // its flow (ml/s) at that moment
    uint32_t stoppedAt_ = 0;
};
