// StopDelay.cpp: see StopDelay.h

#include "StopDelay.h"
#include "../../common/config/Config.h"

StopDelay::StopDelay() :
  StopDelay(STOP_DELAY_DEFAULT_S, STOP_DELAY_MAX_S, STOP_SETTLE_MS, STOP_ANTICIPATION_MAX_ML) {
}

StopDelay::StopDelay(float defaultSeconds, float maxSeconds, uint32_t settleMs, float maxAnticipation) :
  seconds_(defaultSeconds),
  maxSeconds_(maxSeconds),
  settleMs_(settleMs),
  maxAnticipation_(maxAnticipation),
  gain_(STOP_DELAY_GAIN) {
}

float StopDelay::anticipationMl(float netRateMlPerS) const {
  const float ml = seconds_ * netRateMlPerS;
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
      const float wanted = constrain(came / stopNetRate_, 0.0f, maxSeconds_);
      const float next = seconds_ + gain_ * (wanted - seconds_);
      if (fabsf(next - seconds_) >= 0.005f) {   // not worth a write of the EEPROM below
        seconds_ = next;
        changed_ = true;
      }
    }
  }
  return true;
}
