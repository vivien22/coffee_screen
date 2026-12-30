/*
  BoilerStep: what the regulator of the boiler (boiler/BoilerControl.h) was given at one of its steps and what it answered. Told to the outside when
  the trace of the boiler is on (console line t), so that the observer can be run again on a PC, step by step, and its model identified.

  Plain data, filled by HeaterController, which makes the steps.
*/

#pragma once
#include <stdint.h>

struct BoilerStep {
  uint32_t ms;             // the clock of the pass that made it (millis())
  uint8_t steps;           // of the model, made at once with these same values: 1, more after a late pass
  float probeC;            // the filtered temperature, and the setpoint of the probe
  float setpointC;
  float applied;           // the part (0..1) of the time since the last step the relay was really on
  float asked;             // the power the model asks, 0..1, before what keeps the relay off or fully on
  float inflowMlPerSec;
  bool restarted;          // the model forgot everything just before this step
  bool heatAllowed;
  bool heatWater;          // false: the water is about to stop, nothing more is heated for it
  bool cooldown;
  bool probeSilent;        // the temperature is too old: the model went on without it
  bool fullPower;          // the steaming mode has the relay fully on, whatever is asked
  float unknownW;          // after the step: d, W, and m, W per ml/s (BoilerControl.h)
  float shareW;
};
