// FlowVolume.cpp: the water counted by the flow sensors (see FlowVolume.h).

#include "FlowVolume.h"

FlowVolume::FlowVolume(FlowSensor &flow) : flow_(flow) {
}

void FlowVolume::begin() {
  flow_.startExtraction();
#ifndef FLOW_OUT_SENSOR
  outEstimate_.reset();
#endif
  stopDelay_.cancel();   // a new extraction ends the measure of the previous one
  puckFull_ = pressureRising_ = pressureSeen_ = false;
}

void FlowVolume::watchPressure(uint32_t now, float bar, bool valid) {
  if (puckFull_) {
    return;   // the pressure may fall afterwards
  }
  pressureSeen_ = pressureSeen_ || valid;
  if (!valid || bar < PUCK_FULL_BAR) {
    pressureRising_ = false;
  } else if (!pressureRising_) {
    if (waterLiveMl() >= PUCK_FULL_MIN_ML) {
      pressureRising_ = true;
      pressureRoseAt_ = now;
      puckFullMl_ = waterLiveMl();
    }
  } else if ((uint32_t)(now - pressureRoseAt_) >= PUCK_FULL_HOLD_MS) {
    puckFull_ = true;
  }
}

// The flow sensor first, then the estimate of the water of the OPV, which reads the volume In.
void FlowVolume::update(uint32_t now, bool pressurePhase) {
  flow_.update();
#ifndef FLOW_OUT_SENSOR
  outEstimate_.update(now, flow_.getVolumeIn(), pressurePhase);
#else
  (void)now;
  (void)pressurePhase;
#endif
}

void FlowVolume::end() {
  flow_.stopExtraction();
}

// In - Out is the water that stays in the system; the part that does not end in the cup is removed.
// MANUAL mode: the water that stays in the system, nothing is removed.
uint16_t FlowVolume::cupMl(bool manual) {
  // Before the puck is full the old count can be a few ml above 0, which the new one would take back: not shown
  if (!manual && !puckFull_ && pressureSeen_ && lossMl_ >= PUCK_FULL_MIN_ML && waterMl() < PUCK_SHOW_MIN_ML) {
    return 0;
  }
  const float cup = waterMl() - (manual ? 0.0f : effectiveLossMl());
  return (cup > 0.0f) ? (uint16_t)(cup + 0.5f) : 0;
}

// The same at this very moment, as a number of millilitres (not rounded, not kept at 0 when negative)
float FlowVolume::cupLiveMl(bool manual) {
  return waterLiveMl() - (manual ? 0.0f : effectiveLossMl());
}
