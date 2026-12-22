/*
  BoilerCooldown: when the steaming mode is left (steam switch) the boiler is at the steaming temperature (135-145 C), far above the
  brewing one. The heater cannot take heat away, so cold water from the tank is pumped through the boiler and out of the grouphead
  (the valve open, like the flush: the water goes to the drip tray) until the probe is back near the brewing setpoint. This also
  refills what the steam took from the boiler: whatever leaves by the grouphead is replaced by the pump.

  The probe is outside the boiler body and answers late (10 s or more), so the pump works in pulses: COOLDOWN_FIRST_PULSE_MS on (the first pulse is longer: the boiler is far too hot), then COOLDOWN_PULSE_MS on, then
  COOLDOWN_REST_MS off to let the probe follow, again and again. The probe lags (7.5 s before it moves, 8-11 s more after the pump stops),
  so the end is judged on the probe MINUS the fall still to come from the water pumped in the last COOLDOWN_LAG_MS: it is over as soon
  as that is under the setpoint by COOLDOWN_DONE_MARGIN or less, and also after COOLDOWN_MAX_ML (the steam wand left open), COOLDOWN_MAX_MS, without water (less than
  COOLDOWN_NO_FLOW_ML after COOLDOWN_NO_FLOW_MS of any pulse: the tank may run dry on the way), or without a valid probe.

  Just before it ends (the probe is where it must be) comes a last step of COOLDOWN_RINSE_MS: the pump runs with the valve CLOSED, so the
  water can only go out through the OPV valve and the Out flow sensor on its return, which it cools (steam came back there once).

  Pure logic (no Arduino): the time, the volume In, the probe and its setpoint are given by the caller (test/test_boiler_cooldown.cpp).
*/

#pragma once

#include <stdint.h>
#include "../../common/config/Config.h"

enum CooldownEnd : uint8_t { COOLDOWN_RUNNING, COOLDOWN_DONE, COOLDOWN_MAX_VOLUME, COOLDOWN_MAX_TIME, COOLDOWN_NO_WATER, COOLDOWN_NO_PROBE, COOLDOWN_STOPPED };

class BoilerCooldown {
  public:
    void begin(uint32_t now, float inMl);

    // Called on every pass. Both temperatures are those of the PROBE (the setpoint includes TEMPERATURE_OFFSET).
    // Returns true while the cooldown goes on (the valve stays open), pumpOn() says if the pump runs at this moment.
    bool update(uint32_t now, float inMl, bool temperatureValid, float probeC, float setpointC);

    void stop();   // stopped from outside (a push of the user, the steaming mode entered again)

    bool active() const { return end_ == COOLDOWN_RUNNING && started_; }
    bool pumpOn() const { return active() && pumpOn_; }
    bool valveOpen() const { return active() && !rinsing_; }   // closed during the last step (the rinse of the Out sensor)
    CooldownEnd end() const { return end_; }
    float waterMl() const { return waterMl_; }   // the water pumped since begin()
    float recentMl() const { return recentMl_; }   // the water of the last COOLDOWN_LAG_MS: the probe has not shown it all yet (read by the tests only)
    float anticipatedC() const { return anticipatedC_; }   // the probe minus the fall still to come (read by the tests only)

  private:
    void finish(CooldownEnd end) { end_ = end; pumpOn_ = false; }
    float recordAndJudge(uint32_t now, float inMl, float probeC);

    bool started_ = false;
    bool pumpOn_ = false;
    bool firstPulse_ = true;   // the first pulse lasts COOLDOWN_FIRST_PULSE_MS
    bool rinsing_ = false;     // the last step: pump on, valve closed, for COOLDOWN_RINSE_MS
    CooldownEnd end_ = COOLDOWN_STOPPED;
    uint32_t startedAt_ = 0;
    uint32_t phaseAt_ = 0;   // start of the current pulse or rest
    float in0_ = 0.0f;
    float pulseStartMl_ = 0.0f;   // the volume In at the start of the current pulse (no-water check)
    float waterMl_ = 0.0f;
    float recentMl_ = 0.0f;
    float anticipatedC_ = 0.0f;

    // The volume In once a second over the last COOLDOWN_LAG_MS (a ring), to know how much water went in recently
    static const uint8_t SAMPLES = COOLDOWN_LAG_MS / 1000UL + 2;
    uint32_t sampleAt_[SAMPLES] = {};
    float sampleMl_[SAMPLES] = {};
    uint8_t sampleCount_ = 0;   // how many are valid
    uint8_t sampleNext_ = 0;    // where the next one goes
    uint32_t lastSampleAt_ = 0;
};
