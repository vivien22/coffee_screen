// ScaleVolume.cpp: the cup weighed by the scale (see ScaleVolume.h).

#include "ScaleVolume.h"
#include "../Config.h"

ScaleVolume::ScaleVolume(FlowVolume &flow, Scale &scale) :
  flow_(flow),
  scale_(scale),
  stopDelay_(SCALE_STOP_DELAY_DEFAULT_S, SCALE_STOP_DELAY_MAX_S, SCALE_SETTLE_MS, SCALE_ANTICIPATION_MAX_G) {
  stopDelay_.setGain(SCALE_STOP_GAIN_TENTHS / 10.0f);
}

bool ScaleVolume::healthy(uint32_t now) const {
  return scale_.fresh(now) && scale_.grams() - tareG_ >= -SCALE_DROP_G;
}

// The weight at this moment is the zero of the cup: the tare of the scale does not matter (the cup may be on it, tared or not)
void ScaleVolume::begin() {
  flow_.begin();
  stopDelay_.cancel();   // a new extraction ends the measure of the previous one
  tareG_ = scale_.grams();
  cupG_ = cupLiveG_ = rateG_ = 0.0f;
  recentCount_ = recentNewest_ = 0;   // only the weights since the start count for the lift (before it, the scale may have been tared)
  recentAt_ = scale_.sampledAt();
}

void ScaleVolume::update(uint32_t now, bool pressurePhase) {
  flow_.update(now, pressurePhase);
  now_ = now;

  if (!healthy(now)) {
    cupLiveG_ = cupG_;   // the last good weight stays, without going on at the flow
    return;
  }

  const float weight = scale_.grams() - tareG_;

  // The highest of the last weights (this one too): a weight far under it is a cup being lifted, not followed (see the top of ScaleVolume.h)
  if (scale_.sampledAt() != recentAt_ || recentCount_ == 0) {
    recentAt_ = scale_.sampledAt();
    recentNewest_ = recentCount_ == 0 ? 0 : (uint8_t)((recentNewest_ + 1) % SCALE_LIFT_SAMPLES);
    recentG_[recentNewest_] = weight;
    if (recentCount_ < SCALE_LIFT_SAMPLES) {
      recentCount_++;
    }
  }
  float peak = weight;
  for (uint8_t i = 0; i < recentCount_; i++) {
    peak = recentG_[i] > peak ? recentG_[i] : peak;
  }
  if (weight < peak - SCALE_LIFT_G) {
    cupG_ = peak > cupG_ ? peak : cupG_;   // never lower while it falls
    cupLiveG_ = cupG_;
    return;
  }

  cupG_ = weight;
  rateG_ = scale_.rateGramsPerSec();

  // The sample is a little old (up to 100 ms between two): the cup has gone on filling at that flow meanwhile
  uint32_t age = (uint32_t)(now - scale_.sampledAt());
  if (age > SCALE_EXTRAPOLATE_MAX_MS) {
    age = SCALE_EXTRAPOLATE_MAX_MS;
  }
  const float carried = rateG_ > 0.0f ? rateG_ * (float)age / 1000.0f : 0.0f;
  cupLiveG_ = cupG_ + carried;
}

uint16_t ScaleVolume::cupMl(bool manual) {
  (void)manual;
  return cupG_ > 0.0f ? (uint16_t)(cupG_ + 0.5f) : 0;
}

// The measure starts from the weight that decided the stop; only a real flow into the cup can teach the delay
void ScaleVolume::beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool learn) {
  (void)waterAtStop;
  (void)rateAtStop;
  stopDelay_.beginSettle(now, cupLiveG_, rateG_, learn && rateG_ >= SCALE_LEARN_MIN_G_PER_S && healthy(now));
}

// The weight that came after the stop. A scale lost meanwhile (cup taken, no weight) ends the measure at once, nothing learned: the
// cup keeps its last good weight.
bool ScaleVolume::settle(uint32_t now) {
  if (stopDelay_.pending() && !healthy(now)) {
    stopDelay_.cancel();
    return true;
  }
  return stopDelay_.settle(now, cupG_);
}
