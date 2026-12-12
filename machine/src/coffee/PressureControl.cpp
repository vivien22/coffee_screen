// PressureControl.cpp: see PressureControl.h

#include "PressureControl.h"
#include "../Config.h"

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

uint8_t pumpLevelOfDrive(float drive) {
  if (drive < 0.5f) {
    return 0;
  }
  const float span = (float)(PUMP_LEVEL_FULL - PUMP_START_LEVEL);
  return (uint8_t)(PUMP_START_LEVEL + clampf(drive, 0.0f, 100.0f) * span / 100.0f + 0.5f);
}

float driveOfPumpLevel(uint8_t level) {
  if (level <= PUMP_START_LEVEL) {
    return 0.0f;
  }
  return clampf((float)(level - PUMP_START_LEVEL) * 100.0f / (float)(PUMP_LEVEL_FULL - PUMP_START_LEVEL), 0.0f, 100.0f);
}

void PressureControl::begin(float startDrive) {
  startDrive_ = clampf(startDrive, 0.0f, 100.0f);
  drive_ = startDrive_;
  started_ = false;   // the integral is set at the first step, so that the drive goes on from startDrive
}

float PressureControl::step(float setpointBar, float measuredBar, float rateBarPerS, float dtSeconds) {
  const float error = setpointBar - measuredBar;
  const float feedforward = PRESSURE_FF_PERCENT_PER_BAR * setpointBar;
  const float proportional = PRESSURE_KP * error - PRESSURE_KD * rateBarPerS;

  if (!started_) {
    // No jump at the start: the integral takes what is missing between the terms and the drive of the pump as it was
    integral_ = startDrive_ - feedforward - proportional;
    lastSetpoint_ = setpointBar;   // the first step is not a ramp
    started_ = true;
  }

  // The integral, kept so that the drive stays in 0..100 % with the other terms (no wind-up: at a bound it stops growing at once, and
  // the drive leaves the bound as soon as the error changes sign)
  // While the setpoint moves (the ramp of a phase) the integral does not grow: the pressure always lags a ramp, and the integral that
  // fills during the lag stays when the pressure catches up (journal #181, blind basket: 10.4 bar for a setpoint of 9). The feedforward
  // and the proportional term follow the ramp; the integral takes over when the setpoint stops.
  const bool ramping = dtSeconds > 0.0f && fabsf(setpointBar - lastSetpoint_) > PRESSURE_KI_RAMP_BAR_PER_S * dtSeconds;
  lastSetpoint_ = setpointBar;
  const float gain = ramping ? 0.0f : PRESSURE_KI;
  integral_ = clampf(integral_ + gain * error * dtSeconds, -feedforward - proportional, 100.0f - feedforward - proportional);

  drive_ = clampf(feedforward + proportional + integral_, 0.0f, 100.0f);
  return drive_;
}
