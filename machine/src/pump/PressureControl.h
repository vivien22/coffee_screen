/*
  PressureControl: the level of the pump that holds a pressure (the PRESSURE pump of a profile, or the pressure LIMIT of a FLOW pump),
  from the filtered pressure of the transducer (drivers/PressureSensor.h). Own code (not GaggiMate's nor Gaggiuino's).

  The controller works on a "drive" of 0..100 %, not on the level of the dimmer: the pump does not pump at all under some level
  (PUMP_START_LEVEL, about 50 % on this machine, told by the user 2026-12-06), so the drive is spread over PUMP_START_LEVEL..100 % of
  the dimmer and a drive of 0 stops the pump (pumpLevelOfDrive()). Then a pressure grows with the drive about in proportion.

      drive = feedforward (PRESSURE_FF_PERCENT_PER_BAR x setpoint)       what the pump needs, about, for that pressure
            + PRESSURE_KP x error + integral (PRESSURE_KI x error x dt)  the correction
            - PRESSURE_KD x rate                                         the damping (the rate comes from the Kalman filter)

  The integral is kept so that the drive stays in 0..100 % with the other terms (no wind-up). The gains are FIRST GUESSES (no transducer yet on 2026-12-06): the calibration wizard is meant to measure the pump (level ->
  pressure) and set them.

  Pure logic (no Arduino): the time step is given by the caller (test/test_pressure_control.cpp, simulated pump and puck).
*/

#pragma once

#include <stdint.h>

// The level of the dimmer (%) for a drive (%): 0 = off, else PUMP_START_LEVEL..100
uint8_t pumpLevelOfDrive(float drive);
// The other way round (the drive of a level, to start from the level the pump has): 0 under PUMP_START_LEVEL
float driveOfPumpLevel(uint8_t level);

class PressureControl {
  public:
    // Start (a phase that regulates the pressure begins): the drive goes on from startDrive (the pump as it is), without a jump
    void begin(float startDrive);

    // One step: the setpoint and the measured pressure (bar), its rate (bar/s), the time since the previous step (s). Returns the drive.
    float step(float setpointBar, float measuredBar, float rateBarPerS, float dtSeconds);

    float drive() const { return drive_; }

  private:
    float integral_ = 0.0f;   // % of drive
    float drive_ = 0.0f;
    bool started_ = false;
    float lastSetpoint_ = 0.0f;   // the setpoint of the previous step, to know whether it is moving
    float startDrive_ = 0.0f;
};
