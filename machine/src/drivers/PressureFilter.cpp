// PressureFilter.cpp: see PressureFilter.h

#include "PressureFilter.h"
#include <math.h>

// The uncertainty of the rate when the filter starts (bar/s)^2: large, so that the first samples set the rate quickly
static const float START_RATE_VARIANCE = 25.0f;

PressureFilter::PressureFilter(float measurementNoise, float accelNoise)
    : measurementNoise_(measurementNoise), accelNoise_(accelNoise) {
}

float PressureFilter::update(float measured, float dt) {
  if (!started_) {
    // The first measurement is the estimate; its rate is unknown
    pressure_ = measured;
    rate_ = 0.0f;
    p00_ = measurementNoise_;
    p01_ = 0.0f;
    p11_ = START_RATE_VARIANCE;
    started_ = true;
    return pressure_;
  }

  // ----- Predict: where the pressure should be now, and how sure we are of it -----
  rate_ *= rateLeak_;
  pressure_ += rate_ * dt;

  const float dt2 = dt * dt;
  const float q00 = accelNoise_ * dt2 * dt2 / 4.0f;
  const float q01 = accelNoise_ * dt2 * dt / 2.0f;
  const float q11 = accelNoise_ * dt2;

  // P = F P F' + Q with F = [1 dt; 0 1]
  const float p00 = p00_ + 2.0f * dt * p01_ + dt2 * p11_ + q00;
  const float p01 = p01_ + dt * p11_ + q01;
  const float p11 = p11_ + q11;

  // ----- Correct with the measurement (only the pressure is measured) -----
  const float innovation = measured - pressure_;
  const float s = p00 + measurementNoise_;
  const float gainPressure = p00 / s;
  const float gainRate = p01 / s;

  // The rate gain used is capped at the critical damping (see the header); the covariance keeps the pure gains
  const float criticalRateGain = (2.0f - gainPressure - 2.0f * sqrtf(1.0f - gainPressure)) / dt;
  const float usedRateGain = gainRate < criticalRateGain ? gainRate : criticalRateGain;

  pressure_ += gainPressure * innovation;
  rate_ += usedRateGain * innovation;

  p00_ = (1.0f - gainPressure) * p00;
  p01_ = (1.0f - gainPressure) * p01;
  p11_ = p11 - gainRate * p01;

  return pressure_;
}
