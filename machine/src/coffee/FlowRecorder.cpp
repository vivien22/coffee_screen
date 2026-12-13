// FlowRecorder.cpp: see FlowRecorder.h

#include "FlowRecorder.h"

void FlowRecorder::begin(uint32_t now) {
  count_ = 0;
  recording_ = true;
  nextAt_ = now + CURVE_SAMPLE_MS;
  lastIn_ = 0;
  lastOut_ = 0;
  lastWeight_ = 0;
}

// The water since the previous sample, in tenths of ml. A volume that goes back (noise) gives 0 and is not counted twice; more than 255
// (25.5 ml in one sample: not possible with this pump) is cut, the rest comes with the next sample.
uint8_t FlowRecorder::takeDelta(float ml, int32_t &last) {
  const int32_t now = ml <= 0.0f ? 0 : (int32_t)(ml * 10.0f + 0.5f);
  int32_t delta = now - last;
  if (delta <= 0) {
    return 0;
  }
  if (delta > 255) {
    delta = 255;
  }
  last += delta;
  return (uint8_t)delta;
}

void FlowRecorder::appendExtras(bool weighed, bool pressure, bool pump, bool setpoint, bool heat) {
  const uint16_t pressures = curvePressureCount(count_, pressure);
  for (uint16_t i = 0; i < pressures; i++) {
    samples_[2 * count_ + i] = pressures_[i];
  }
  if (weighed) {
    for (uint16_t i = 0; i < curveWeightCount(count_); i++) {
      samples_[2 * count_ + pressures + i] = (uint8_t)weights_[i];
    }
  }
  if (pump) {
    const uint16_t start = (uint16_t)(2 * count_ + pressures + (weighed ? curveWeightCount(count_) : 0));
    for (uint16_t i = 0; i < count_; i++) {
      samples_[start + i] = pumps_[i];
    }
  }
  if (setpoint) {
    const uint16_t start = (uint16_t)(2 * count_ + pressures + (weighed ? curveWeightCount(count_) : 0) + (pump ? count_ : 0));
    for (uint16_t i = 0; i < count_; i++) {
      samples_[start + i] = setpoints_[i];
    }
  }
  if (heat) {
    const uint16_t start = curveDataBytes(count_, weighed, pressure, pump, setpoint);
    for (uint16_t i = 0; i < count_; i++) {
      samples_[start + i] = temperatures_[i];
      samples_[start + count_ + i] = heater_[i];
    }
  }
}

void FlowRecorder::update(uint32_t now, float inMl, float outMl, const float *weightG, const float *bar,
                          uint8_t pumpLevel, const float *setpointBar,
                          const float *celsius, uint8_t heaterPercent) {
  // One sample per interval; if the loop was late, the samples that were due come at once (the water is in the first one)
  while (recording_ && (int32_t)(now - nextAt_) >= 0) {
    if (count_ >= CURVE_SAMPLES) {
      recording_ = false;   // full
      return;
    }
    samples_[2 * count_] = takeDelta(inMl, lastIn_);
    samples_[2 * count_ + 1] = takeDelta(outMl, lastOut_);
    // The weight goes up and down. A jump larger than a byte holds (the cup moved) is spread over the next samples.
    int32_t delta = 0;
    if (weightG) {
      delta = (int32_t)(*weightG * 10.0f + (*weightG < 0 ? -0.5f : 0.5f)) - lastWeight_;
      delta = constrain(delta, (int32_t)-127, (int32_t)127);
      lastWeight_ += delta;
    }
    weights_[count_] = (int8_t)delta;
    // The pressure at the end of the sample, tenths of bar (0 .. 25.5: the safety stops at 11)
    pressures_[count_] = bar ? (uint8_t)constrain(*bar * 10.0f + 0.5f, 0.0f, 255.0f) : 0;
    pumps_[count_] = pumpLevel;
    setpoints_[count_] = setpointBar ? (uint8_t)constrain(*setpointBar * 10.0f + 0.5f, 0.0f, 255.0f) : 0;
    temperatures_[count_] = celsius ? curveTemperatureByte(*celsius) : 0;
    heater_[count_] = heaterPercent;
    count_++;
    nextAt_ += CURVE_SAMPLE_MS;
  }
}
