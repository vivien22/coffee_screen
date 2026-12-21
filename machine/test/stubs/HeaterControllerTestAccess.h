// HeaterControllerTestAccess: what the host tests reach inside HeaterController (its `friend struct`), one function per thing, each
// saying why the public interface is not enough. The tests call the helpers under it, not the struct.

#pragma once
#include "src/boiler/HeaterController.h"

struct HeaterControllerTestAccess {
  // The power the model asked, 0..1 as a float: dutyPercent() rounds it to 1 %, too coarse to tell that late steps give the very same
  // power as steps on time
  static float duty(const HeaterController &heater) { return heater.duty_; }

  // When the next step of the model is due: the steps cannot be counted from outside (a step that asks the same power changes
  // nothing on the relay)
  static uint32_t stepDueAt(const HeaterController &heater) { return heater.stepDueAt_; }

  // The setpoint of the probe, as the machine gave it (setSetpoint())
  static float setpoint(const HeaterController &heater) { return heater.setpoint_; }

  // The margin of the full power of the steaming mode (setFullPowerBelow()), as the machine set it: on the relay it shows only with
  // a boiler that far under the setpoint
  static float fullPowerBelow(const HeaterController &heater) { return heater.fullPowerBelow_; }

  // The model of the boiler the controller steps: for what the model was told (BoilerControlTestAccess)
  static const BoilerControl &model(const HeaterController &heater) { return heater.control_; }
};

// ----- The helpers of the tests -----
static inline float dutyOf(const HeaterController &heater) { return HeaterControllerTestAccess::duty(heater); }
static inline uint32_t stepDueAt(const HeaterController &heater) { return HeaterControllerTestAccess::stepDueAt(heater); }
static inline float fullPowerBelow(const HeaterController &heater) { return HeaterControllerTestAccess::fullPowerBelow(heater); }
