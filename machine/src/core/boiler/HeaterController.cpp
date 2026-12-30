// HeaterController.cpp: the steps of the model, the window of the relay and what keeps it off.

#include "HeaterController.h"
#include "../../common/config/Config.h"

// The gains were computed for these values: change them in tools/mpc too, then run tools/mpc/export_firmware.py
static_assert(SENSOR_PERIOD_MS == (uint32_t)(BoilerModel::PERIOD_S * 1000.0f + 0.5f), "BoilerModel.h was made for another period");
static_assert((float)TEMP_FILTER_TIME_CONSTANT == BoilerModel::FILTER_TAU_S, "BoilerModel.h was made for another filter of the probe");

HeaterController::HeaterController(uint8_t relayPin) : relay_(relayPin) {
}

void HeaterController::begin() {
  relay_.begin();
  relay_.set(false);
  on_ = false;
  running_ = false;
  windowStart_ = millis();
}

void HeaterController::setSetpoint(float celsius) {
  setpoint_ = celsius;
  control_.setSetpoint(celsius);
}

// The steps are due every SENSOR_PERIOD_MS on a fixed grid: a late pass does not slow the model down, the steps it missed are made at
// once with the same measures. After HEATER_MAX_LATE_MS these say nothing of what happened meanwhile: the model starts again.
void HeaterController::runModel(uint32_t now, float temperature, float inflowMlPerSec, bool waterEnding, bool cooldown, bool probeSilent) {
  if (running_) {
    if (on_) {
      onMs_ += (uint32_t)(now - passAt_);
    }
    if ((uint32_t)(now - steppedAt_) > HEATER_MAX_LATE_MS) {
      running_ = false;
    }
  }
  passAt_ = now;

  uint32_t steps = 1;
  float applied = 0.0f;
  const bool restarted = !running_;
  if (!running_) {
    running_ = true;
    control_.restart();
    stepDueAt_ = now + SENSOR_PERIOD_MS;
  } else if ((int32_t)(now - stepDueAt_) >= 0) {
    steps = 1 + (uint32_t)(now - stepDueAt_) / SENSOR_PERIOD_MS;
    stepDueAt_ += steps * SENSOR_PERIOD_MS;
    applied = (float)onMs_ / (float)(uint32_t)(now - steppedAt_);
  } else {
    return;
  }
  steppedAt_ = now;
  onMs_ = 0;
  for (uint32_t i = 0; i < steps; i++) {
    duty_ = control_.step(temperature, inflowMlPerSec, applied, !waterEnding, cooldown, !probeSilent);
  }

  step_ = {now, (uint8_t)steps, temperature, setpoint_, applied, duty_, inflowMlPerSec, restarted, false, !waterEnding, cooldown, probeSilent, false,
           control_.unknownW(), control_.shareW()};   // (what the relay does of it: update())
  stepped_ = true;
}

// One pass. The relay is on for part of each window (time-proportional control), or off whatever the model asks.
void HeaterController::update(uint32_t now, bool probeValid, bool heatAllowed, float temperature, float inflowMlPerSec, bool waterEnding, bool cooldown,
                              bool probeSilent) {
  stepped_ = false;
  if (!probeValid) {
    running_ = false;
    dutyPercent_ = 0;
    setRelay(false);
    return;
  }

  runModel(now, temperature, inflowMlPerSec, waterEnding, cooldown, probeSilent);

  if ((uint32_t)(now - windowStart_) >= (uint32_t)HEATER_WINDOW_MS) {
    windowStart_ = now;
  }

  float duty = duty_;
  const bool fullPower = fullPowerBelow_ > 0.0f && setpoint_ - temperature > fullPowerBelow_;
  if (fullPower) {
    duty = 1.0f;
  }
  if (!heatAllowed || probeSilent || !(temperature <= setpoint_ + HEATER_OVERHEAT_C)) {
    duty = 0.0f;
  }
  step_.heatAllowed = heatAllowed;
  step_.fullPower = fullPower && duty > 0.0f;
  const uint32_t onTimeMs = (uint32_t)(duty * HEATER_WINDOW_MS + 0.5f);
  dutyPercent_ = (uint8_t)(duty * 100.0f + 0.5f);
  setRelay((uint32_t)(now - windowStart_) < onTimeMs);
}

// Switches the relay only when its state changes.
void HeaterController::setRelay(bool on) {
  if (on == on_) {
    return;
  }
  on_ = on;
  relay_.set(on);
}
