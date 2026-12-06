/*
  PressureFilter: a Kalman filter with two states, the pressure and its rate of change (bar/s), for the pressure transducer.

  Why two states: a filter that only knows the value (a low-pass, or a one-state Kalman) can smooth hard only by lagging behind a
  ramp; one that also follows the slope predicts where the ramp goes, so it smooths the noise of the pump without lagging. The idea
  is the one of the pressure filter of GaggiMate (lib/NayrodPID TwoStateKalmanFilter); this code is written for this project.

  The model (textbook "constant velocity" model):
    predict  pressure += rate x dt, rate unchanged (but multiplied by rateLeak, see below)
             the uncertainty grows by Q = accelNoise x [dt^4/4, dt^3/2; dt^3/2, dt^2] (the rate may change between two samples)
    correct  with the measured pressure, of uncertainty measurementNoise (R)

  Two departures from the pure filter, both to keep the output calm on the screen and in the control loop:
    - rateLeak (< 1) slowly pulls the rate back to 0: after a ramp stops, the prediction does not carry the pressure past it.
    - the gain of the rate is capped at the critical damping of the equivalent alpha-beta filter (beta <= 2 - alpha - 2 x
      sqrt(1 - alpha)): the pure gains are slightly under-damped and turn the noise into slow waves. The uncertainty is updated
      with the pure gains, so that its steady state does not change.

  Pure arithmetic: no Arduino call, tested on the host (test/test_pressure_filter.cpp).
*/

#pragma once

class PressureFilter {
  public:
    // measurementNoise: R, the variance of a measurement (bar^2); accelNoise: the scale of Q ((bar/s^2)^2)
    PressureFilter(float measurementNoise, float accelNoise);

    // A new measurement taken dtSeconds after the previous one: returns the filtered pressure. The first one is taken as it is.
    float update(float measured, float dtSeconds);

    // Forget everything: the next measurement starts the filter again (after a fault of the sensor)
    void reset() { started_ = false; }

    // The pull of the rate back to 0, applied once per update (1 = none). Set it for the dt in use.
    void setRateLeak(float leak) { rateLeak_ = leak; }

    float pressure() const { return pressure_; }
    float rate() const { return rate_; }   // bar/s

  private:
    float measurementNoise_;
    float accelNoise_;
    float rateLeak_ = 1.0f;

    bool started_ = false;
    float pressure_ = 0.0f;
    float rate_ = 0.0f;

    // The covariance of the estimate (symmetric: p01 = p10)
    float p00_ = 0.0f, p01_ = 0.0f, p11_ = 0.0f;
};
