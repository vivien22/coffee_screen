// BoilerCooldown.cpp: see BoilerCooldown.h

#include "BoilerCooldown.h"
#include "../../common/config/Config.h"

void BoilerCooldown::begin(uint32_t now, float inMl) {
  started_ = true;
  end_ = COOLDOWN_RUNNING;
  startedAt_ = phaseAt_ = now;
  in0_ = pulseStartMl_ = inMl;
  waterMl_ = 0.0f;
  firstPulse_ = true;
  rinsing_ = false;
  recentMl_ = 0.0f;
  anticipatedC_ = 0.0f;
  sampleCount_ = 0;
  sampleNext_ = 0;
  lastSampleAt_ = now;
  pumpOn_ = true;   // the first pulse starts at once (if the boiler is cool already, update() goes to the last step at once: the pump stays on, the valve closed)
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

  if (rinsing_) {
    // The last step needs no probe: it runs its time (water must come in, else the tank is empty)
    if ((uint32_t)(now - phaseAt_) >= COOLDOWN_RINSE_MS) {
      finish(COOLDOWN_DONE);
    } else if ((uint32_t)(now - phaseAt_) >= COOLDOWN_NO_FLOW_MS && inMl - pulseStartMl_ < COOLDOWN_NO_FLOW_ML) {
      finish(COOLDOWN_NO_WATER);
    }
  } else if (!temperatureValid) {
    finish(COOLDOWN_NO_PROBE);   // without the probe nobody knows when to stop
  } else if (recordAndJudge(now, inMl, probeC) <= setpointC + COOLDOWN_DONE_MARGIN) {
    // Cool enough: the last step, the pump on with the valve closed (the water goes out through the Out sensor), then it is over
    rinsing_ = true;
    pumpOn_ = true;
    phaseAt_ = now;
    pulseStartMl_ = inMl;
  } else if (waterMl_ >= COOLDOWN_MAX_ML) {
    finish(COOLDOWN_MAX_VOLUME);
  } else if (elapsed >= COOLDOWN_MAX_MS) {
    finish(COOLDOWN_MAX_TIME);
  } else if (pumpOn_ && (uint32_t)(now - phaseAt_) >= COOLDOWN_NO_FLOW_MS && inMl - pulseStartMl_ < COOLDOWN_NO_FLOW_ML) {
    finish(COOLDOWN_NO_WATER);   // the pump runs and no water comes in: the tank is empty (checked in every pulse, not only the first)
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
      pulseStartMl_ = inMl;
    }
  }
  return active();
}

// Keeps the volume In once a second, and returns what the probe will show once the water pumped in the last COOLDOWN_LAG_MS has
// taken all it has to take off: the probe minus COOLDOWN_LAG_DEG_PER_ML for each ml of that water (see Config.h for the measures).
float BoilerCooldown::recordAndJudge(uint32_t now, float inMl, float probeC) {
  if ((uint32_t)(now - lastSampleAt_) >= 1000UL) {
    lastSampleAt_ = now;
    sampleAt_[sampleNext_] = now;
    sampleMl_[sampleNext_] = inMl;
    sampleNext_ = (sampleNext_ + 1) % SAMPLES;
    if (sampleCount_ < SAMPLES) {
      sampleCount_++;
    }
  }

  // The volume at the start of the window: the oldest sample that is not older than COOLDOWN_LAG_MS (or the volume at begin())
  float before = in0_;
  for (uint8_t i = 0; i < sampleCount_; i++) {
    const uint8_t k = (sampleNext_ + SAMPLES - 1 - i) % SAMPLES;   // from the newest to the oldest
    if ((uint32_t)(now - sampleAt_[k]) > COOLDOWN_LAG_MS) {
      before = sampleMl_[k];
      break;
    }
  }
  recentMl_ = inMl - before;
  anticipatedC_ = probeC - COOLDOWN_LAG_DEG_PER_ML * recentMl_;
  return anticipatedC_;
}
