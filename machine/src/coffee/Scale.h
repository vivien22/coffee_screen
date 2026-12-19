/*
  Scale: the weights of the Bluetooth scale (a Timemore Dot), as the phone app sends them on the serial line ("w <grams>", see
  drivers/SerialConsole.h). The machine has no Bluetooth: the app reads the scale and gives each weight as it comes (~10 a second).

  It keeps the last samples, tells whether the scale is there (a weight came less than SCALE_TIMEOUT_MS ago) and gives the flow into
  the cup: the slope of the weight over the last SCALE_RATE_WINDOW_MS. The time of a sample is the time it was received: the delay
  of the scale and of the phone is not known here, the stop before the target learns it (ScaleVolume.h).

  Pure logic (no Arduino): the time is given by the caller (test/test_scale_volume.cpp).
*/

#pragma once
#include <stdint.h>

class Scale {
  public:
    // A weight received now (grams, can be negative after a tare)
    void sample(float grams, uint32_t now);

    // A weight came less than SCALE_TIMEOUT_MS ago
    bool fresh(uint32_t now) const;
    // A weight came less than ageMs ago
    bool recent(uint32_t now, uint32_t ageMs) const { return count_ > 0 && (uint32_t)(now - sampledAt()) < ageMs; }

    // The last weight (g) and when it came; 0 before the first one
    float grams() const;
    uint32_t sampledAt() const;

    // The flow into the cup (g/s): the slope of the weight over the last windowMs, 0 with less than SCALE_RATE_MIN_SPAN_MS of samples
    float rateGramsPerSec(uint32_t windowMs) const;
    float rateGramsPerSec() const;   // over SCALE_RATE_WINDOW_MS

    // Forget everything (no scale)
    void clear() { count_ = 0; }

  private:
    static const uint8_t SAMPLES = 16;   // 1.6 s at 10 a second: more than the window
    float grams_[SAMPLES] = {};
    uint32_t at_[SAMPLES] = {};
    uint8_t newest_ = 0;   // the slot of the last sample
    uint8_t count_ = 0;    // samples kept (SAMPLES at most)
};
