// The flags byte of a curve (storage/Journal.h) from what the tests say of it, one bool per kind of values, and the way back
#pragma once
#include "src/core/storage/Journal.h"

inline uint8_t curveFlags(bool weighed, bool pressure = false, bool pump = false, bool setpoint = false, bool heat = false) {
  return (uint8_t)((weighed ? CURVE_FLAG_WEIGHED : 0) | (pressure ? CURVE_FLAG_PRESSURE : 0) | (pump ? CURVE_FLAG_PUMP : 0) |
                   (setpoint ? CURVE_FLAG_SETPOINT : 0) | (heat ? CURVE_FLAG_HEAT : 0));
}

inline bool readCurve(const Journal &j, uint8_t sequence, uint8_t *samples, uint16_t &count, bool *weighed, bool *pressure = nullptr,
                      bool *pump = nullptr, bool *setpoint = nullptr, bool *heat = nullptr) {
  uint8_t flags = 0;
  if (!j.readCurve(sequence, samples, count, &flags)) return false;
  if (weighed) *weighed = flags & CURVE_FLAG_WEIGHED;
  if (pressure) *pressure = flags & CURVE_FLAG_PRESSURE;
  if (pump) *pump = flags & CURVE_FLAG_PUMP;
  if (setpoint) *setpoint = flags & CURVE_FLAG_SETPOINT;
  if (heat) *heat = flags & CURVE_FLAG_HEAT;
  return true;
}
