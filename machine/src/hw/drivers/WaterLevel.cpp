// WaterLevel.cpp: see WaterLevel.h

#include "WaterLevel.h"
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "../../common/config/Config.h"
#include "../platform/DistanceSensor.h"

void WaterLevel::update(uint32_t now) {
  const uint32_t since = now - askedAt_;

  // The distance of a measurement asked. One left there while water ran is too old: another is asked.
  if (waiting_ && since < WATER_LEVEL_MEASURE_MS) {
    return;
  }
  if (waiting_ && since < WATER_LEVEL_PERIOD_MS) {
    waiting_ = false;
    uint32_t mm = 0;
    const bool answered = platformDistanceTake(mm);
    if (answered && mm >= WATER_LEVEL_MIN_MM && mm <= WATER_LEVEL_MAX_MM) {
      measured((int16_t)mm);
    } else {
      missed();
    }
    return;
  }

  if ((asked_ && since < WATER_LEVEL_PERIOD_MS) || (DISTANCE_SEARCH_ENDS && !present_ && tries_ >= WATER_LEVEL_DETECT_TRIES)) {
    return;
  }
  asked_ = true;
  askedAt_ = now;
  waiting_ = platformDistanceAsk();
  if (waiting_) {
    present_ = true;
  } else if (present_) {
    missed();
  } else {
    tries_++;
  }
}

void WaterLevel::measured(int16_t mm) {
  readings_++;
  missedInRow_ = 0;
  lastMm_ = mm;

  window_[next_] = mm;
  next_ = (uint8_t)((next_ + 1) % WATER_LEVEL_MEDIAN);

  // No level before the window is full: with fewer distances a bad echo could be the level, and a false 0 % refuses every start
  if (held_ < WATER_LEVEL_MEDIAN && ++held_ < WATER_LEVEL_MEDIAN) {
    return;
  }

  int16_t sorted[WATER_LEVEL_MEDIAN];
  memcpy(sorted, window_, sizeof(sorted));
  for (uint8_t i = 1; i < WATER_LEVEL_MEDIAN; i++) {
    for (uint8_t j = i; j > 0 && sorted[j] < sorted[j - 1]; j--) {
      const int16_t swapped = sorted[j];
      sorted[j] = sorted[j - 1];
      sorted[j - 1] = swapped;
    }
  }
  distanceMm_ = sorted[WATER_LEVEL_MEDIAN / 2];
}

void WaterLevel::missed() {
  lost_++;
  if (missedInRow_ < WATER_LEVEL_LOST && ++missedInRow_ == WATER_LEVEL_LOST) {
    distanceMm_ = -1;
    held_ = 0;   // the distances from before the loss say nothing of the water now
  }
}

int8_t WaterLevel::percent(int16_t fullMm, int16_t emptyMm) {
  if (distanceMm_ < 0 || emptyMm <= fullMm) {   // (two distances set the wrong way round: no level)
    percent_ = -1;
    return percent_;
  }
  const int32_t left = (int32_t)(emptyMm - distanceMm_) * 100 / (emptyMm - fullMm);
  const int8_t level = (int8_t)constrain(left, (int32_t)0, (int32_t)100);
  if (percent_ < 0 || level == 0 || level == 100 || abs(level - percent_) > WATER_LEVEL_STEP_PERCENT) {
    percent_ = level;
  }
  return percent_;
}

void WaterLevel::takeStatus(char *line, uint16_t size) const {
  const int length = snprintf(line, size, "sensor %d | level %d %% | distance %d mm, last %d mm | readings %lu lost %lu", (int)present_, (int)percent_,
           (int)distanceMm_, (int)lastMm_, (unsigned long)readings_, (unsigned long)lost_);
  if (length > 0 && length < size) {
    platformDistanceStatus(line + length, size - length);
  }
}
