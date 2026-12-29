// FlowLimit.cpp: see FlowLimit.h

#include "FlowLimit.h"
#include "../../common/config/Config.h"

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

void FlowLimit::begin(float limitMlPerS, uint32_t now, float inMl, float startLevel) {
  limit_ = limitMlPerS;
  level_ = startLevel < 0.0f ? (float)FLOW_LIMIT_START_LEVEL : clampf(startLevel, (float)FLOW_LIMIT_MIN_LEVEL, (float)PUMP_LEVEL_FULL);
  flow_ = 0.0f;
  windowStart_ = now;
  inAtWindow_ = inMl;
}

void FlowLimit::shift(float percent, bool mayClimb) {
  if (mayClimb || percent < 0.0f) {
    level_ = clampf(level_ + percent, (float)FLOW_LIMIT_MIN_LEVEL, (float)PUMP_LEVEL_FULL);
  }
}

uint8_t FlowLimit::tick(uint32_t now, float inMl, bool mayClimb) {
  const uint32_t elapsed = now - windowStart_;
  if (elapsed >= FLOW_LIMIT_WINDOW_MS) {
    // In - Out goes down when more water goes back through the OPV than enters: nothing goes through the puck, so the flow is 0 and the level
    // climbs. (In alone never goes down: the volumes start again from 0 before begin() only.)
    const float entered = inMl > inAtWindow_ ? inMl - inAtWindow_ : 0.0f;
    flow_ = entered * 1000.0f / (float)elapsed;
    if (mayClimb || flow_ > limit_) {
      level_ = clampf(level_ + FLOW_LIMIT_GAIN * (limit_ - flow_), (float)FLOW_LIMIT_MIN_LEVEL, (float)PUMP_LEVEL_FULL);
    }
    windowStart_ = now;
    inAtWindow_ = inMl;
  }
  return level();
}
