// PressureSensor.cpp: see PressureSensor.h

#include "PressureSensor.h"
#include "../../common/config/Config.h"
#include "../platform/Platform.h"
#include <math.h>
#include <stdio.h>

// The length of a window (s): the timer is exact, so it is a constant
static const float WINDOW_SECONDS = (float)PRESSURE_WINDOW_SAMPLES / (float)PRESSURE_SAMPLE_HZ;

PressureSensor::PressureSensor()
    : filter_(PRESSURE_KF_MEASUREMENT_NOISE, PRESSURE_KF_ACCEL_NOISE), zeroRatio_(PRESSURE_ZERO_RATIO) {
}

bool PressureSensor::begin() {
#ifdef PRESSURE_SENSOR
  started_ = platformPressureBegin();
  unread_ = !started_;
#else
  started_ = false;   // not fitted (Config.h): nothing is read
#endif
  return started_;
}

uint8_t PressureSensor::update() {
  if (!started_) {
    return 0;
  }
  uint8_t taken = 0;
  PressureWindow window;
  while (platformPressureTake(window)) {
    if (window.count > 0) {
      addWindow((float)window.sum / (float)window.count / PRESSURE_ADC_FULL, WINDOW_SECONDS);
      taken++;
    }
  }
  return taken;
}

// The filter starts again with the next window: what it holds has the offset of the old zero, which a second "c zero" would add twice.
// The overpressure is counted on the windows, not on the filter: it does not wait.
void PressureSensor::setZeroRatio(float ratio) {
  zeroRatio_ = ratio;
  filter_.reset();
  filtered_ = false;
}

float PressureSensor::toBar(float ratio) const {
  return (ratio - zeroRatio_) * (PRESSURE_FULL_SCALE_BAR / PRESSURE_SPAN_RATIO);
}

void PressureSensor::addWindow(float ratio, float dt) {
  windows_++;
  ratio_ = ratio;

  // ----- Out of range: unplugged, cut or short. Faulty after a few windows in a row, good again at the first good one -----
  if (ratio > PRESSURE_FAULT_HIGH_RATIO) {
    if (highWindows_ < 255) {
      highWindows_++;   // over the top: maybe a pressure the transducer cannot read (see saturated())
    }
  } else {
    highWindows_ = 0;
  }
  if (ratio < PRESSURE_FAULT_LOW_RATIO || ratio > PRESSURE_FAULT_HIGH_RATIO) {
    if (outOfRange_ < 255) {
      outOfRange_++;
    }
    if (outOfRange_ >= PRESSURE_FAULT_WINDOWS && !faulty_) {
      faulty_ = true;
      faults_++;
      filter_.reset();   // the next good window starts the filter again, without the wrong values
      filtered_ = false;
    }
    return;
  }
  outOfRange_ = 0;
  faulty_ = false;
  wasGood_ = true;

  // ----- The pressure of this window, then the filter -----
  windowBar_ = toBar(ratio);
  peakBar_ = windowBar_ > peakBar_ ? windowBar_ : peakBar_;

  // Overpressure: counted on the windows (see PRESSURE_MAX_BAR); kept once reached (the machine stops for good)
  if (windowBar_ >= PRESSURE_MAX_BAR) {
    if (overWindows_ < 255) {
      overWindows_++;
    }
  } else if (overWindows_ < PRESSURE_MAX_WINDOWS) {
    overWindows_ = 0;
  }
  if (!minMaxSet_) {
    minBar_ = maxBar_ = windowBar_;
    minMaxSet_ = true;
  } else {
    minBar_ = windowBar_ < minBar_ ? windowBar_ : minBar_;
    maxBar_ = windowBar_ > maxBar_ ? windowBar_ : maxBar_;
  }

  // The leak of the rate is given per 30 ms: scaled to the length of the window
  filter_.setRateLeak(powf(PRESSURE_KF_RATE_LEAK, dt / 0.030f));
  filter_.update(windowBar_, dt);
  filtered_ = true;
}

void PressureSensor::takeStatus(char *text, size_t size) {
  // Whole numbers only (the printf of the board may not print floats): hundredths of bar, tenths of bar/s, ten-thousandths of ratio
  const long barHundredths = lroundf(bar() * 100.0f);
  const long rateTenths = lroundf(rate() * 10.0f);
  const long windowHundredths = lroundf(windowBar() * 100.0f);
  const long ratio10000 = lroundf(ratio_ * 10000.0f);
  const long millivolts = lroundf(ratio_ * 5000.0f);
  const long minHundredths = lroundf(minBar_ * 100.0f);
  const long maxHundredths = lroundf(maxBar_ * 100.0f);
  const long zero10000 = lroundf(zeroRatio_ * 10000.0f);

  // a signed value in hundredths, as "-0.05" or "9.12"
  char barText[12] = "", windowText[12] = "", minText[12] = "", maxText[12] = "", peakText[12] = "";
  const long values[5] = { barHundredths, windowHundredths, minHundredths, maxHundredths, lroundf(peakBar_ * 100.0f) };
  char *texts[5] = { barText, windowText, minText, maxText, peakText };
  for (uint8_t i = 0; i < 5; i++) {
    const long v = values[i];
    const long a = v < 0 ? -v : v;
    snprintf(texts[i], 12, "%s%ld.%02ld", v < 0 ? "-" : "", a / 100, a % 100);
  }
  const long rateAbs = rateTenths < 0 ? -rateTenths : rateTenths;

  snprintf(text, size,
           "PRESSURE %s bar | rate %s%ld.%ld bar/s | window %s bar (0.%04ld = %ld mV) | min %s max %s bar | zero 0.%04ld | "
           "windows %lu lost %lu | faults %u now %s | peak %s bar%s%s",
           barText, rateTenths < 0 ? "-" : "", rateAbs / 10, rateAbs % 10, windowText, ratio10000, millivolts, minText, maxText,
           zero10000, (unsigned long)windows_, (unsigned long)platformPressureLost(), (unsigned)faults_, faulty_ ? "yes" : "no",
           peakText, overLimit() ? " | OVERPRESSURE" : "", started_ ? "" : " | NOT READ (PRESSURE_SENSOR off, or no timer)");
  minMaxSet_ = false;
}
