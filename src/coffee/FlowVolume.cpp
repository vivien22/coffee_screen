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
  const float cup = waterMl() - (manual ? 0.0f : lossMl_);
  return (cup > 0.0f) ? (uint16_t)(cup + 0.5f) : 0;
}

// The same at this very moment, as a number of millilitres (not rounded, not kept at 0 when negative)
float FlowVolume::cupLiveMl(bool manual) {
  return waterLiveMl() - (manual ? 0.0f : lossMl_);
}
