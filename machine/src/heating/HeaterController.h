/*
  HeaterController: time-proportional heater control.
  PID + feedforward on the flow of water entering the boiler, over a PID_WINDOW_MS window.
  Takes its inputs as parameters (temperature, flow): it does not know the sensor,
  the extraction or the screen.
*/

#pragma once
#include <Arduino.h>
#include <PID_v1.h>

class HeaterController {
  public:
    explicit HeaterController(uint8_t relayPin);

    // The relay is switched off, the PID is configured.
    void begin();

    void setSetpoint(double celsius);

    // Full power whenever the temperature is more than `degrees` under the setpoint, the PID running all the same (0 = off).
    void setFullPowerBelow(double degrees) { fullPowerBelow_ = degrees; }

    // Call on every loop pass.
    // If the temperature is not valid, the heater is switched off.
    // inflowMlPerSec: flow of the water entering the boiler (0 when nothing flows).
    void update(uint32_t now, bool temperatureValid, double temperature, float inflowMlPerSec);

    // Heater off, in place of update(), while the machine does not want any heat (cooldown of the boiler). The PID forgets what it
    // had integrated: it starts afresh at the next update().
    void rest();

    bool isOn() const { return on_; }

    // The power asked by the last update(), in % of the window (0 after rest() or without a valid temperature): the journal keeps it
    uint8_t dutyPercent() const { return dutyPercent_; }

  private:
    int computeFeedforwardMs(float inflowMlPerSec) const;
    void setRelay(bool on);

    uint8_t relayPin_;

    // PID_v1 works on pointers to these three values
    double setpoint_;
    double input_;
    double output_;
    PID pid_;

    bool on_;
    uint8_t dutyPercent_ = 0;
    bool manualMode_;           // far from the setpoint: full power, PID off
    double fullPowerBelow_ = 0.0;
    int feedforwardMs_;         // part of the window given by the feedforward; the PID output is added to it
    uint32_t windowStart_;
    uint32_t lastDebugAt_;
};
