// HeaterController.cpp: the steps of the model, the window of the relay and what keeps it off.

#include "HeaterController.h"
#include "../../common/config/Config.h"
#include "../../common/config/Debug.h"

// The gains were computed for these values: change them in tools/mpc too, then run tools/mpc/export_firmware.py
static_assert(SENSOR_PERIOD_MS == (uint32_t)(BoilerModel::PERIOD_S * 1000.0f + 0.5f), "BoilerModel.h was made for another period");
static_assert((float)TEMP_FILTER_TIME_CONSTANT == BoilerModel::FILTER_TAU_S, "BoilerModel.h was made for another filter of the probe");

HeaterController::HeaterController(uint8_t relayPin) : relayPin_(relayPin) {
}

void HeaterController::begin() {
  pinMode(relayPin_, OUTPUT);
  digitalWrite(relayPin_, LOW);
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
void HeaterController::runModel(uint32_t now, float temperature, float inflowMlPerSec, bool waterEnding, bool cooldown) {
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
  while (steps-- > 0) {
    duty_ = control_.step(temperature, inflowMlPerSec, applied, !waterEnding, cooldown);
  }
}

// One pass. The relay is on for part of each window (time-proportional control), or off whatever the model asks.
void HeaterController::update(uint32_t now, bool probeValid, bool heatAllowed, float temperature, float inflowMlPerSec, bool waterEnding, bool cooldown) {
  if (!probeValid) {
    running_ = false;
    dutyPercent_ = 0;
    setRelay(false);
    return;
  }

  runModel(now, temperature, inflowMlPerSec, waterEnding, cooldown);

  if ((uint32_t)(now - windowStart_) >= (uint32_t)HEATER_WINDOW_MS) {
    windowStart_ = now;
  }

  float duty = duty_;
  if (fullPowerBelow_ > 0.0f && setpoint_ - temperature > fullPowerBelow_) {
    duty = 1.0f;
  }
  if (!heatAllowed || !(temperature <= setpoint_ + HEATER_OVERHEAT_C)) {
    duty = 0.0f;
  }
  const uint32_t onTimeMs = (uint32_t)(duty * HEATER_WINDOW_MS + 0.5f);
  dutyPercent_ = (uint8_t)(duty * 100.0f + 0.5f);
  setRelay((uint32_t)(now - windowStart_) < onTimeMs);

  if ((uint32_t)(now - lastDebugAt_) >= 1000UL) {
    lastDebugAt_ = now;
    DEBUG_PRINT(F("Heater ms = ")); DEBUG_PRINT(onTimeMs);
    DEBUG_PRINT(F(" Temperature = ")); DEBUG_PRINTLN(temperature);
  }
}

// Switches the relay only when its state changes.
void HeaterController::setRelay(bool on) {
  if (on == on_) {
    return;
  }
  on_ = on;
  digitalWrite(relayPin_, on ? HIGH : LOW);
}
