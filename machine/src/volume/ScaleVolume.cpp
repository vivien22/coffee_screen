// ScaleVolume.cpp: the cup weighed by the scale (see ScaleVolume.h).

#include "ScaleVolume.h"
#include "../config/Config.h"
#include <math.h>

ScaleVolume::ScaleVolume(FlowVolume &flow, Scale &scale) :
  flow_(flow),
  scale_(scale),
  stopDelay_(SCALE_STOP_DELAY_DEFAULT_S, SCALE_STOP_DELAY_MAX_S, SCALE_SETTLE_MS, SCALE_ANTICIPATION_MAX_G) {
  stopDelay_.setGain(SCALE_STOP_GAIN_TENTHS / 10.0f);
}

// The weight at this moment is the zero of the cup: the tare of the scale does not matter (the cup may be on it, tared or not)
void ScaleVolume::begin() {
  flow_.begin();
  stopDelay_.cancel();   // a new extraction ends the measure of the previous one
  tareG_ = scale_.grams();
  cupG_ = cupLiveG_ = rateG_ = 0.0f;
  disturbed_ = lost_ = estimated_ = frozen_ = cleaned_ = gone_ = false;
  goodCupMl_ = flowCupMl();
  // Only the weights since the start count for the lift and the jump (before it, the scale may have been tared); the start is the first
  recentCount_ = 1;
  recentNewest_ = 0;
  recentG_[0] = 0.0f;
  recentWater_[0] = flow_.waterLiveMl();
  recentAt_ = scale_.sampledAt();
}

float ScaleVolume::flowCupMl() {
  const float cup = flow_.cupLiveMl(false);
  return cup > 0.0f ? cup : 0.0f;
}

void ScaleVolume::disturb(uint32_t now, float anchorG) {
  disturbed_ = true;
  anchorG_ = anchorG;
  anchorCupMl_ = goodCupMl_;
  seenG_ = scale_.grams() - tareG_;
  seenAt_ = scale_.sampledAt();
  steadySince_ = now;
}

void ScaleVolume::update(uint32_t now, bool pressurePhase) {
  flow_.update(now, pressurePhase);
  now_ = now;

  if (lost_ || frozen_) {
    cupLiveG_ = cupG_;   // the last good weight stays
    return;
  }

  const bool fresh = scale_.fresh(now);
  const float weight = scale_.grams() - tareG_;
  const bool off = !fresh || weight < -SCALE_DROP_G;
  if (off && !gone_) {
    goneSince_ = now;
  }
  gone_ = off;

  if (!disturbed_) {
    const float water = flow_.waterLiveMl();
    float peak = weight;
    bool jump = false;
    for (uint8_t i = 0; i < recentCount_; i++) {
      peak = recentG_[i] > peak ? recentG_[i] : peak;
      jump = jump || weight - recentG_[i] > SCALE_JUMP_G + (water - recentWater_[i]);
    }
    if (weight < peak - SCALE_LIFT_G) {
      disturb(now, peak > cupG_ ? peak : cupG_);   // never lower while it falls
    } else if (off || jump) {
      disturb(now, cupG_);
    }
  }

  if (disturbed_) {
    updateDisturbed(now);
    return;
  }

  if (scale_.sampledAt() != recentAt_) {
    recentAt_ = scale_.sampledAt();
    recentNewest_ = (uint8_t)((recentNewest_ + 1) % SCALE_LIFT_SAMPLES);
    recentG_[recentNewest_] = weight;
    recentWater_[recentNewest_] = flow_.waterLiveMl();
    if (recentCount_ < SCALE_LIFT_SAMPLES) {
      recentCount_++;
    }
  }

  cupG_ = weight;
  goodCupMl_ = flowCupMl();
  uint32_t window = SCALE_RATE_WINDOW_MS;
  if (cleaned_ && (uint32_t)(scale_.sampledAt() - cleanSince_) < window) {
    window = scale_.sampledAt() - cleanSince_;
  }
  rateG_ = scale_.rateGramsPerSec(window);

  // The sample is a little old (up to 100 ms between two): the cup has gone on filling at that flow meanwhile
  uint32_t age = (uint32_t)(now - scale_.sampledAt());
  if (age > SCALE_EXTRAPOLATE_MAX_MS) {
    age = SCALE_EXTRAPOLATE_MAX_MS;
  }
  const float carried = rateG_ > 0.0f ? rateG_ * (float)age / 1000.0f : 0.0f;
  cupLiveG_ = cupG_ + carried;
}

void ScaleVolume::updateDisturbed(uint32_t now) {
  // After the stop only a result that was already an estimate counts the water: a cup taken then keeps the weight it had
  const bool pumping = !stopDelay_.pending() || estimated_;
  const float since = pumping ? flowCupMl() - anchorCupMl_ : 0.0f;
  cupG_ = cupLiveG_ = anchorG_ + (since > 0.0f ? since : 0.0f);
  rateG_ = flow_.waterRateMlPerSec();

  if (gone_ && (uint32_t)(now - goneSince_) >= SCALE_DISTURB_MAX_MS) {
    lost_ = true;
    return;
  }
  if (!scale_.fresh(now)) {
    steadySince_ = now;
    return;
  }

  const float weight = scale_.grams() - tareG_;
  if (scale_.sampledAt() != seenAt_) {
    if (fabsf(weight - seenG_) > SCALE_STABLE_G || (uint32_t)(scale_.sampledAt() - seenAt_) >= SCALE_TIMEOUT_MS) {
      steadySince_ = scale_.sampledAt();
    }
    seenG_ = weight;
    seenAt_ = scale_.sampledAt();
  }

  const bool steady = (int32_t)(seenAt_ - steadySince_) >= (int32_t)SCALE_STABLE_MS;
  if (steady && weight >= anchorG_ - SCALE_RECOVER_UNDER_G && weight <= cupG_ + SCALE_RECOVER_TOL_G) {
    disturbed_ = estimated_ = false;
    cleaned_ = true;
    cleanSince_ = steadySince_;
    cupG_ = cupLiveG_ = weight;
    rateG_ = scale_.rateGramsPerSec(SCALE_STABLE_MS);
    goodCupMl_ = flowCupMl();
    recentCount_ = 1;
    recentNewest_ = 0;
    recentG_[0] = weight;
    recentWater_[0] = flow_.waterLiveMl();
    recentAt_ = seenAt_;
  }
}

uint16_t ScaleVolume::cupMl(bool manual) {
  (void)manual;
  return cupG_ > 0.0f ? (uint16_t)(cupG_ + 0.5f) : 0;
}

// The measure starts from the weight that decided the stop; only a real flow into the cup can teach the delay
void ScaleVolume::beginSettle(uint32_t now, float waterAtStop, float rateAtStop, bool learn) {
  (void)waterAtStop;
  (void)rateAtStop;
  estimated_ = disturbed_;
  stopDelay_.beginSettle(now, cupLiveG_, rateG_, learn && rateG_ >= SCALE_LEARN_MIN_G_PER_S && !disturbed_);
}

// The weight that came after the stop. A disturbance meanwhile (cup taken or moved, no weight) ends the measure at once, nothing
// learned: the cup keeps its last good weight. A cup disturbed at the stop has the whole measure to come back.
bool ScaleVolume::settle(uint32_t now) {
  if (stopDelay_.pending() && disturbed_ && !estimated_) {
    stopDelay_.cancel();
    frozen_ = true;
    return true;
  }
  return stopDelay_.settle(now, cupG_);
}
