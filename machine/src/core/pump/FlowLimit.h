/*
  FlowLimit: limits the flow of the pump during the main extraction (RUNNING), from the flow sensor alone (the pressure is not used; only a held
  flow also moves the level with it, through shift(): see PumpController).
  The limit is a setting of the user (menu LIMIT, after PRE and WARM); 0 means no limit.

  The pump runs through the dimmer (drivers/PumpDimmer.h): its power is a level from 0 to 100 %. The flow that a level gives is not
  known (it depends on the pressure, and the pump does not pump at all below some level): it is measured
  instead. Once per window (FLOW_LIMIT_WINDOW_MS) the water that entered the boiler (In, flow sensor) gives the flow, and the level
  is corrected by FLOW_LIMIT_GAIN % per ml/s of difference with the limit, kept between FLOW_LIMIT_MIN_LEVEL and 100 %: a flow
  under the limit makes the level climb up to 100 % (the limit is a ceiling, the pump is never held back below it). The volume given may also
  be In - Out (the flow through the puck): when it goes down, the flow is 0.

  Pure logic (no Arduino): the time and the volume In are given by the caller, so the test runs on the PC (test/test_flow_limit.cpp).
  The time given must be the time of the volume (when the flow sensor counted it), not the time of the call: see PumpController::step().
*/

#pragma once

#include <stdint.h>

class FlowLimit {
  public:
    // Start of the RUNNING phase: limitMlPerS is the limit (ml/s, > 0), inMl the volume In of the flow sensor at that moment.
    // startLevel: the level to start from (a phase of a profile that follows another one where the pump already ran), negative =
    // FLOW_LIMIT_START_LEVEL.
    void begin(float limitMlPerS, uint32_t now, float inMl, float startLevel = -1.0f);

    // A new limit without a restart (the transition of a phase of a profile moves it): the level goes on from where it is
    void setLimit(float limitMlPerS) { limit_ = limitMlPerS; }

    // Called on every pass of RUNNING. Returns the level of the pump now (%).
    // mayClimb false: something else holds the pump lower, so a flow under the limit says nothing of this level. It does not climb (it
    // would have to come all the way back once the pump is free again), but it still comes down.
    uint8_t tick(uint32_t now, float inMl, bool mayClimb = true);

    // Moves the level by this much (%), within its limits; the window of the measure goes on. mayClimb false: it does not move up.
    void shift(float percent, bool mayClimb);

    uint8_t level() const { return (uint8_t)(level_ + 0.5f); }   // the level of the pump (%)
    float measuredFlow() const { return flow_; }                  // the flow In of the last window (ml/s) (read by the tests only)

  private:
    float limit_ = 0.0f;          // ml/s
    float level_ = 0.0f;          // %
    float flow_ = 0.0f;
    uint32_t windowStart_ = 0;
    float inAtWindow_ = 0.0f;     // volume In at the start of the window
};
