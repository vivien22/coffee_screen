// FlowRecorder.cpp: see FlowRecorder.h

#include "FlowRecorder.h"
#include <string.h>   // memmove

void FlowRecorder::begin(uint32_t now) {
  count_ = 0;
  version_ = newCurveVersion();
  recording_ = true;
  pressureRead_ = false;
  setpointSeen_ = false;
  pressuresAt_ = (uint16_t)(place(PRESSURE) - samples_);
  setpointsAt_ = (uint16_t)(place(SETPOINT) - samples_);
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
  const bool kept[EXTRAS] = {pressure, weighed, pump, setpoint, heat, heat};   // in the order of Extra
  uint16_t end = (uint16_t)(2 * count_);
  for (uint8_t extra = 0; extra < EXTRAS; extra++) {
    if (kept[extra]) {
      // Always towards the start, and never over a place not yet moved: count_ is at most CURVE_SAMPLES
      memmove(samples_ + end, place((Extra)extra), count_);
      if (extra == PRESSURE) {
        pressuresAt_ = end;
      } else if (extra == SETPOINT) {
        setpointsAt_ = end;
      }
      end = (uint16_t)(end + count_);
    }
  }

  // Not kept: other values may now be where these were
  pressureRead_ = pressureRead_ && pressure;
  setpointSeen_ = setpointSeen_ && setpoint;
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
    place(WEIGHT)[count_] = (uint8_t)(int8_t)delta;
    // The pressure at the end of the sample, tenths of bar (0 .. 25.5: the safety stops at 11)
    place(PRESSURE)[count_] = bar ? (uint8_t)constrain(*bar * 10.0f + 0.5f, 0.0f, 255.0f) : 0;
    pressureRead_ = pressureRead_ || place(PRESSURE)[count_] > 0;
    place(PUMP)[count_] = pumpLevel;
    place(SETPOINT)[count_] = setpointBar ? (uint8_t)constrain(*setpointBar * 10.0f + 0.5f, 0.0f, 255.0f) : 0;
    setpointSeen_ = setpointSeen_ || place(SETPOINT)[count_] > 0;
    place(TEMPERATURE)[count_] = celsius ? curveTemperatureByte(*celsius) : 0;
    place(HEATER)[count_] = heaterPercent;
    count_++;
    version_ = newCurveVersion();
    nextAt_ += CURVE_SAMPLE_MS;
  }
}
