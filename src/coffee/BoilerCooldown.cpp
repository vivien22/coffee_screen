// BoilerCooldown.cpp: see BoilerCooldown.h

#include "BoilerCooldown.h"
#include "../Config.h"

void BoilerCooldown::begin(uint32_t now, float inMl) {
  started_ = true;
  end_ = COOLDOWN_RUNNING;
  startedAt_ = phaseAt_ = now;
  in0_ = inMl;
  waterMl_ = 0.0f;
  firstPulse_ = true;
  pumpOn_ = true;   // the first pulse starts at once (update() ends it at once if the boiler is cool already)
}

void BoilerCooldown::stop() {
  if (active()) {
    finish(COOLDOWN_STOPPED);
  }
}

bool BoilerCooldown::update(uint32_t now, float inMl, bool temperatureValid, float probeC, float setpointC) {
  if (!active()) {
    return false;
  }
  const uint32_t elapsed = now - startedAt_;
  waterMl_ = inMl - in0_;

  if (!temperatureValid) {
    finish(COOLDOWN_NO_PROBE);   // without the probe nobody knows when to stop
  } else if (probeC <= setpointC + COOLDOWN_DONE_MARGIN) {
    finish(COOLDOWN_DONE);
  } else if (waterMl_ >= COOLDOWN_MAX_ML) {
    finish(COOLDOWN_MAX_VOLUME);
  } else if (elapsed >= COOLDOWN_MAX_MS) {
    finish(COOLDOWN_MAX_TIME);
  } else if (elapsed >= COOLDOWN_NO_FLOW_MS && waterMl_ < COOLDOWN_NO_FLOW_ML) {
    finish(COOLDOWN_NO_WATER);
  } else {
    // Pulses: the pump runs for a pulse, then rests so that the probe can follow the boiler
    const uint32_t inPhase = now - phaseAt_;
    const uint32_t pulseMs = firstPulse_ ? COOLDOWN_FIRST_PULSE_MS : COOLDOWN_PULSE_MS;
    if (pumpOn_ && inPhase >= pulseMs) {
      pumpOn_ = false;
      firstPulse_ = false;
      phaseAt_ = now;
    } else if (!pumpOn_ && inPhase >= COOLDOWN_REST_MS) {
      pumpOn_ = true;
      phaseAt_ = now;
    }
  }
  return active();
}
