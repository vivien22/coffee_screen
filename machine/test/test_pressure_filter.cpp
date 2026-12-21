// PressureFilter: the two-state Kalman filter of the pressure transducer (drivers/PressureFilter.h), with the values of Config.h
// and windows of 20 ms. A noisy hold, a ramp of the pump, a step, the end of a ramp (no overshoot), a reset.
#include <cstdio>
#include <cmath>
#include "src/common/config/Config.h"
#include "src/hw/drivers/PressureFilter.h"
#include "TestSupport.h"

static const float DT = 0.020f;

// A repeatable noise of +/- amplitude (no rand(): the same numbers on every machine)
static uint32_t seed = 12345;
static float noise(float amplitude) {
  seed = seed * 1103515245u + 12345u;
  return amplitude * (((float)((seed >> 8) & 0xFFFF) / 65535.0f) * 2.0f - 1.0f);
}

static PressureFilter makeFilter() {
  PressureFilter f(PRESSURE_KF_MEASUREMENT_NOISE, PRESSURE_KF_ACCEL_NOISE);
  f.setRateLeak(powf(PRESSURE_KF_RATE_LEAK, DT / 0.030f));   // as PressureSensor sets it
  return f;
}

int main() {
  // ---- the first measurement is taken as it is
  {
    PressureFilter f = makeFilter();
    CHECK(fabsf(f.update(3.0f, DT) - 3.0f) < 1e-6f);
    CHECK(f.rate() == 0.0f);
  }

  // ---- a hold at 9 bar with +/- 0.3 bar of noise: the output stays close and calm
  {
    PressureFilter f = makeFilter();
    float sum = 0.0f, sumSquares = 0.0f, worst = 0.0f;
    int n = 0;
    for (int i = 0; i < 500; i++) {   // 10 s
      const float out = f.update(9.0f + noise(0.3f), DT);
      if (i >= 100) {   // after 2 s
        sum += out;
        sumSquares += out * out;
        worst = fmaxf(worst, fabsf(out - 9.0f));
        n++;
      }
    }
    const float mean = sum / n;
    const float deviation = sqrtf(sumSquares / n - mean * mean);
    printf("hold 9 bar +/-0.3: mean %.3f, deviation %.3f, worst %.3f bar\n", mean, deviation, worst);
    CHECK(fabsf(mean - 9.0f) < 0.03f);
    CHECK(deviation < 0.07f);    // the noise in: 0.17 bar of deviation
    CHECK(worst < 0.25f);
  }

  // ---- a ramp of 3 bar/s (the pump filling the basket), then a hold: it follows the ramp and does not overshoot its end
  {
    PressureFilter f = makeFilter();
    float worstLag = 0.0f, overshoot = 0.0f, rateAtEnd = 0.0f;
    for (int i = 0; i < 400; i++) {   // 8 s: 3 s of ramp from 0 to 9 bar, then 9 bar
      const float time = i * DT;
      const float truth = time < 3.0f ? 3.0f * time : 9.0f;
      const float out = f.update(truth + noise(0.2f), DT);
      if (time > 1.0f && time < 3.0f) {
        worstLag = fmaxf(worstLag, fabsf(out - truth));
        rateAtEnd = f.rate();
      }
      if (time >= 3.0f) {
        overshoot = fmaxf(overshoot, out - 9.0f);
      }
    }
    printf("ramp 3 bar/s: worst error %.3f bar, rate %.2f bar/s, overshoot after it %.3f bar\n", worstLag, rateAtEnd, overshoot);
    CHECK(worstLag < 0.3f);    // R 0.001 / Q 5 (Config.h, 2026-12-11): 0.16; the values of GaggiMate (0.01 / 0.5) lagged by 0.53
    CHECK(fabsf(rateAtEnd - 3.0f) < 1.2f);   // the leak keeps the rate a little under the real one (2.1 of 3)
    CHECK(overshoot < 0.3f);
  }

  // ---- a step of 6 bar (the valve opens on a full boiler): it gets there
  {
    PressureFilter f = makeFilter();
    for (int i = 0; i < 50; i++) {
      f.update(0.0f, DT);
    }
    float reachedAt = -1.0f, peak = 0.0f;
    for (int i = 0; i < 150; i++) {   // 3 s
      const float out = f.update(6.0f, DT);
      peak = fmaxf(peak, out);
      if (reachedAt < 0.0f && out >= 5.7f) {
        reachedAt = (i + 1) * DT;
      }
    }
    printf("step 0 -> 6 bar: 95 %% after %.2f s, peak %.2f bar\n", reachedAt, peak);
    CHECK(reachedAt > 0.0f && reachedAt < 0.4f);   // 0.18 s (0.5 s with the values of GaggiMate)
    CHECK(peak < 6.7f);                            // a step of 6 bar at once does not happen: 6.49
    CHECK(fabsf(f.pressure() - 6.0f) < 0.05f);
  }

  // ---- reset: the next measurement starts it again
  {
    PressureFilter f = makeFilter();
    for (int i = 0; i < 20; i++) {
      f.update(9.0f, DT);
    }
    f.reset();
    CHECK(fabsf(f.update(1.0f, DT) - 1.0f) < 1e-6f);
  }

  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
