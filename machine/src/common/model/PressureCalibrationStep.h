/*
  PressureCalibrationStep: the steps of the calibration of the pressure that drive the pump (pump/PressureCalibration.h), by name.

  Here, in model/, because the name of a step travels between layers that do not know each other: the console reads it on its line
  ("c opv [count]", "c opv [count] save", "c filter", "c flow", "c flow scale", "c flow open") and asks for it through model/ConsoleRequests.h; the control starts it.
*/

#pragma once
#include <stdint.h>

enum PressureCalibrationStep : uint8_t {
  PRESSURE_CAL_NONE = 0,
  PRESSURE_CAL_OPV,
  PRESSURE_CAL_FILTER,
  PRESSURE_CAL_FLOW,
  PRESSURE_CAL_FLOW_SCALE   // "c flow [level] scale": the same step, the water also weighed by the scale
  , PRESSURE_CAL_FLOW_OPEN  // "c flow [level] open": the valve OPEN, the water of the grouphead weighed
  , PRESSURE_CAL_OPV_SAVE   // "c opv [count] save": the same step as "c opv", the mean then kept in the data flash
};
