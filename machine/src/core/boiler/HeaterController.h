/*
  HeaterController: the relay of the boiler, time-proportional over a HEATER_WINDOW_MS window.
  It decides when the relay is on; the pin itself is written by its driver (drivers/DigitalOutput).
  The power comes from BoilerControl (a model of the boiler); this class gives it its steps of SENSOR_PERIOD_MS, measures how long the
  relay was really on, and has the last word on the relay: off without a valid probe, when the machine wants no heat, or with the
  probe far over the setpoint.
  Takes its inputs as parameters (temperature, flow): it does not know the sensor, the extraction or the screen.
*/

#pragma once
#include <Arduino.h>
#include "BoilerControl.h"
#include "../../common/model/BoilerStep.h"
#include "../../hw/drivers/DigitalOutput.h"

class HeaterController {
  public:
    explicit HeaterController(uint8_t relayPin);

    // The relay is switched off.
    void begin();

    // Setpoint of the PROBE (the machine adds TEMPERATURE_OFFSET to the water temperature wanted)
    void setSetpoint(float celsius);
    float setpoint() const { return setpoint_; }   // as it was last set (read by the tests only)

    // Full power whenever the temperature is more than `degrees` under the setpoint (0 = off): the steaming mode
    void setFullPowerBelow(float degrees) { fullPowerBelow_ = degrees; }

    // Call on every loop pass, also while the machine does not heat: the model goes on and is right when the heat comes back.
    //   probeValid    false: relay off, and the model starts again from the probe when it is back
    //   heatAllowed   false: relay off (standby, boiler switched off, cooldown)
    //   inflowMlPerSec  the water entering the boiler (0 when nothing flows)
    //   waterEnding   the water is about to stop: no more heat for it (control/WaterEnd.h)
    //   cooldown      the water is the one of a cooldown (BoilerControl::step())
    //   probeSilent   the temperature is too old (SafetyRules::probeSilentHeaterOff()): relay off, and the model goes on without it
    void update(uint32_t now, bool probeValid, bool heatAllowed, float temperature, float inflowMlPerSec, bool waterEnding = false,
                bool cooldown = false, bool probeSilent = false);

    bool isOn() const { return on_; }

    // The power asked by the last update(), in % of the window (0 when the relay must stay off): the journal keeps it
    uint8_t dutyPercent() const { return dutyPercent_; }

    // The step the last update() made of the model; nullptr if it made none (one is due every SENSOR_PERIOD_MS). Kept whether somebody reads it
    // or not: nothing here knows that a trace exists.
    const BoilerStep *lastStep() const { return stepped_ ? &step_ : nullptr; }

  private:
    friend struct HeaterControllerTestAccess;   // the host tests (test/stubs/HeaterControllerTestAccess.h)

    void runModel(uint32_t now, float temperature, float inflowMlPerSec, bool waterEnding, bool cooldown, bool probeSilent);
    void setRelay(bool on);

    DigitalOutput relay_;         // the relay of the heater, active high
    BoilerControl control_;
    float setpoint_ = 0.0f;
    float fullPowerBelow_ = 0.0f;
    bool on_ = false;
    uint8_t dutyPercent_ = 0;
    float duty_ = 0.0f;           // the power asked by the model, 0..1
    uint32_t windowStart_ = 0;

    // The steps of the model, on a fixed grid, and the time the relay was on since the last one
    bool running_ = false;        // false: the next pass is the first step
    uint32_t stepDueAt_ = 0;
    uint32_t steppedAt_ = 0;
    uint32_t passAt_ = 0;
    uint32_t onMs_ = 0;

    BoilerStep step_ = {};        // for lastStep() only: nothing is computed from it
    bool stepped_ = false;
};
