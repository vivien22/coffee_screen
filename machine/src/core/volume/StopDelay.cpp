// StopDelay.cpp: see StopDelay.h

#include "StopDelay.h"
#include "../../common/config/Config.h"
#include <math.h>

StopDelay::StopDelay() :
  StopDelay(STOP_DELAY_DEFAULT_S, STOP_DELAY_MAX_S, STOP_SETTLE_MS, STOP_ANTICIPATION_MAX_ML) {
}

StopDelay::StopDelay(float defaultSeconds, float maxSeconds, uint32_t settleMs, float maxAnticipation, float referenceRate) :
  seconds_(defaultSeconds),
  maxSeconds_(maxSeconds),
  settleMs_(settleMs),
  maxAnticipation_(maxAnticipation),
  referenceRate_(referenceRate),
  gain_(STOP_DELAY_GAIN) {
}

float StopDelay::waterPerSecond(float rate) const {
  if (referenceRate_ <= 0.0f || rate <= 0.0f) {
    return rate;
  }
  return referenceRate_ * powf(rate / referenceRate_, SCALE_STOP_FLOW_EXPONENT);
}

float StopDelay::anticipationMl(float netRateMlPerS) const {
  const float ml = seconds_ * waterPerSecond(netRateMlPerS);
  return constrain(ml, 0.0f, maxAnticipation_);
}

void StopDelay::beginSettle(uint32_t now, float netMl, float netRateMlPerS, bool learn) {
  pending_ = true;
  learning_ = learn;
  stoppedAt_ = now;
  stopNetMl_ = netMl;
  stopNetRate_ = netRateMlPerS;
}

void StopDelay::cancel() {
  pending_ = false;
  learning_ = false;
}

bool StopDelay::settle(uint32_t now, float netMl) {
  if (!pending_ || (uint32_t)(now - stoppedAt_) < settleMs_) {
    return false;
  }
  pending_ = false;

  if (learning_) {
    learning_ = false;
    const float came = netMl - stopNetMl_;   // the water that came after the stop
    if (came >= 0.0f) {
      const float wanted = constrain(came / waterPerSecond(stopNetRate_), 0.0f, maxSeconds_);
      const float next = seconds_ + gain_ * (wanted - seconds_);
      if (fabsf(next - seconds_) >= 0.005f) {   // not worth a write of the EEPROM below
        seconds_ = next;
        changed_ = true;
      }
    }
  }
  return true;
}
