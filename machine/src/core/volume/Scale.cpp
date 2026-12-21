// Scale.cpp: see Scale.h

#include "Scale.h"
#include "../../common/config/Config.h"

void Scale::sample(float grams, uint32_t now) {
  newest_ = (count_ == 0) ? 0 : (uint8_t)((newest_ + 1) % SAMPLES);
  grams_[newest_] = grams;
  at_[newest_] = now;
  if (count_ < SAMPLES) {
    count_++;
  }
}

bool Scale::fresh(uint32_t now) const {
  return count_ > 0 && (uint32_t)(now - at_[newest_]) < SCALE_TIMEOUT_MS;
}

float Scale::grams() const {
  return count_ > 0 ? grams_[newest_] : 0.0f;
}

uint32_t Scale::sampledAt() const {
  return count_ > 0 ? at_[newest_] : 0;
}

// From the last sample back to the oldest one still in the window: the slope between the two ends. Simple and steady enough: the
// Dot gives tenths of a gram, so over 1 s the flow is good to about 0.1 g/s.
float Scale::rateGramsPerSec() const {
  return rateGramsPerSec(SCALE_RATE_WINDOW_MS);
}

float Scale::rateGramsPerSec(uint32_t windowMs) const {
  if (count_ < 2) {
    return 0.0f;
  }

  uint8_t oldest = newest_;
  for (uint8_t back = 1; back < count_; back++) {
    const uint8_t slot = (uint8_t)((newest_ + SAMPLES - back) % SAMPLES);
    if ((uint32_t)(at_[newest_] - at_[slot]) > windowMs) {
      break;
    }
    oldest = slot;
  }

  const uint32_t span = (uint32_t)(at_[newest_] - at_[oldest]);
  if (span < SCALE_RATE_MIN_SPAN_MS) {
    return 0.0f;
  }
  return (grams_[newest_] - grams_[oldest]) * 1000.0f / (float)span;
}
