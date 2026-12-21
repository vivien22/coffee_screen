// PressureControl: the level of the pump that holds a pressure, on a simulated pump and puck (made up, no transducer yet: the point
// is that the controller settles without oscillating and without wind-up, with a dimmer that applies a level late).
//
// The simulation: the pump gives a flow that falls with the pressure, pumpFlow = K x drive x (1 - p / P_MAX); the puck lets
// p / R through; the volume between them is compliant, dp/dt = (pumpFlow - p / R) / C. The level of the dimmer is applied
// DIMMER_DELAY_MS after it was given, a new level at most every PUMP_LEVEL_HOLD_MS (as ExtractionController does: each write to the
// dimmer is read back), and the pump does not pump under PUMP_START_LEVEL.

#include "TestSupport.h"
#include "src/common/config/Config.h"
#include "src/core/pump/PressureControl.h"
#include <math.h>

static const float K = 12.0f;        // ml/s at full drive, no pressure
static const float P_MAX = 15.0f;    // bar: the pump gives nothing more above
static const float C = 0.8f;         // ml per bar
static const uint32_t DIMMER_DELAY_MS = 20;   // the write of a level reaches the module (one pass and a bus transaction)

struct Rig {
  float p = 0.0f;           // bar
  float r = 4.5f;           // bar per ml/s (2 ml/s at 9 bar)
  float k = K;              // ml/s at full drive, no pressure
  float pMax = P_MAX;       // bar: the pump gives nothing more above
  float c = C;              // ml per bar
  uint8_t applied = 0;      // the level the pump has
  uint8_t asked = 0;
  uint32_t askedAt = 0;
  float rate = 0.0f;

  void step(uint32_t now, float dt) {
    if (now - askedAt >= DIMMER_DELAY_MS) {
      applied = asked;
    }
    const float drive = driveOfPumpLevel(applied);
    const float pumpFlow = k * drive / 100.0f * (1.0f - p / pMax);
    const float dp = (pumpFlow - p / r) / c * dt;
    p += dp;
    if (p < 0.0f) p = 0.0f;
    rate = dp / dt;
  }
};

// Runs the controller for `ms` on the rig with a setpoint function, reports the worst error after settleMs and the peak
template <typename F>
static void run(Rig &rig, PressureControl &control, uint32_t &now, uint32_t ms, F setpoint, uint32_t settleMs, float &worst, float &peak) {
  worst = 0.0f;
  peak = 0.0f;
  const uint32_t start = now;
  uint32_t lastControl = now;
  for (; now - start < ms; now += 5) {
    rig.step(now, 0.005f);
    if (now - lastControl >= PRESSURE_CONTROL_PERIOD_MS) {
      const float dt = (now - lastControl) / 1000.0f;
      lastControl = now;
      const uint8_t level = pumpLevelOfDrive(control.step(setpoint(now - start), rig.p, rig.rate, dt));
      if (level != rig.asked && (now - rig.askedAt >= PUMP_LEVEL_HOLD_MS || level == 0)) {
        rig.asked = level;
        rig.askedAt = now;
      }
    }
    peak = rig.p > peak ? rig.p : peak;
    if (now - start >= settleMs) {
      const float e = fabsf(rig.p - setpoint(now - start));
      worst = e > worst ? e : worst;
    }
  }
}

int main() {
  // ---- the mapping of the drive to the level of the dimmer
  {
    CHECK(pumpLevelOfDrive(0.0f) == 0 && pumpLevelOfDrive(0.4f) == 0);
    CHECK(pumpLevelOfDrive(1.0f) >= PUMP_START_LEVEL && pumpLevelOfDrive(100.0f) == PUMP_LEVEL_FULL);
    CHECK(pumpLevelOfDrive(150.0f) == PUMP_LEVEL_FULL);
    CHECK(driveOfPumpLevel(0) == 0.0f && driveOfPumpLevel(PUMP_START_LEVEL) == 0.0f && driveOfPumpLevel(100) == 100.0f);
    CHECK(fabsf(driveOfPumpLevel(pumpLevelOfDrive(50.0f)) - 50.0f) < 1.5f);
  }

  // ---- a step to 9 bar from a stopped pump, then the puck gives way (its resistance drops by a third)
  {
    Rig rig;
    PressureControl control;
    uint32_t now = 0;
    float worst, peak;
    control.begin(PRESSURE_FF_PERCENT_PER_BAR * 9.0f);
    run(rig, control, now, 8000, [](uint32_t) { return 9.0f; }, 4000, worst, peak);
    printf("step 0 -> 9 bar: error after 4 s %.2f bar, peak %.2f bar\n", worst, peak);
    CHECK(worst < 0.4f);   // (one level of the dimmer is about 0.3 bar here)
    CHECK(peak < 9.5f);

    rig.r = 3.0f;
    run(rig, control, now, 8000, [](uint32_t) { return 9.0f; }, 4000, worst, peak);
    printf("puck gives way: error after 4 s %.2f bar\n", worst);
    CHECK(worst < 0.4f);
    CHECK(control.drive() < 100.0f);
  }

  // ---- a ramp of 3 s from 2 to 9 bar (the transition of "Ramp 9 bar" of Adaptive), from a pump that already runs
  {
    Rig rig;
    PressureControl control;
    uint32_t now = 0;
    float worst, peak;
    control.begin(PRESSURE_FF_PERCENT_PER_BAR * 2.0f);
    run(rig, control, now, 6000, [](uint32_t) { return 2.0f; }, 4000, worst, peak);
    CHECK(worst < 0.4f);
    control.begin(control.drive());   // a new phase: the drive goes on, no jump
    const float before = control.drive();
    run(rig, control, now, 6000, [](uint32_t t) { return t < 3000 ? 2.0f + 7.0f * t / 3000.0f : 9.0f; }, 0, worst, peak);
    printf("ramp 2 -> 9 bar in 3 s: worst error %.2f bar, peak %.2f bar\n", worst, peak);
    CHECK(worst < 1.4f);   // the integral waits during the ramp: the pressure lags it a little more than with an integral that runs
    CHECK(peak < 9.5f);    // but goes less over the setpoint
    (void)before;
  }

  // ---- the journal #181 (blind basket, the first coffee of Adaptive on the new transducer): the soak leaves the pressure at 3.5 bar with
  // the pump low, the ramp of the setpoint (3 s, from the measure) runs away from the pressure, the integral fills and the pressure goes
  // to 10.4 bar for a setpoint of 9. The plant is fitted on that journal (6 ml/s at full drive, 20 bar of pump head, 6 bar per ml/s
  // of leak, 0.8 ml/bar: 1.5 ml/s at 9 bar, the pump at 69 %)
  {
    Rig rig;
    rig.k = 6.0f;
    rig.pMax = 20.0f;
    rig.r = 6.0f;
    rig.c = 0.8f;
    rig.p = 3.5f;
    PressureControl control;
    uint32_t now = 0;
    float worst, peak;
    const float startDrive = driveOfPumpLevel(59);
    rig.asked = rig.applied = 59;
    control.begin(startDrive);
    run(rig, control, now, 12000, [](uint32_t t) { return t < 3000 ? 3.5f + 5.5f * t / 3000.0f : 9.0f; }, 8000, worst, peak);
    printf("slow start, ramp 3.5 -> 9 bar in 3 s: error after 8 s %.2f bar, peak %.2f bar\n", worst, peak);
    CHECK(worst < 0.3f);
    CHECK(peak < 9.7f);   // 9.95 bar with the integral filling during the ramp (the journal: 10.4)
  }

  // ---- no wind-up: a setpoint the pump cannot reach (a blocked pump), then a reachable one is reached soon
  {
    Rig rig;
    PressureControl control;
    uint32_t now = 0;
    float worst, peak;
    control.begin(0.0f);
    rig.r = 0.5f;   // almost no puck: 12 ml/s gives about 5 bar at most
    run(rig, control, now, 10000, [](uint32_t) { return 9.0f; }, 0, worst, peak);
    CHECK(control.drive() == 100.0f);
    rig.r = 4.5f;
    run(rig, control, now, 6000, [](uint32_t) { return 6.0f; }, 3000, worst, peak);
    printf("after 10 s at full drive: error on 6 bar after 3 s %.2f bar, peak %.2f bar\n", worst, peak);
    CHECK(worst < 0.4f);
    CHECK(peak < 7.0f);
  }

  // ---- a setpoint of 0: the pump stops
  {
    Rig rig;
    rig.p = 5.0f;
    PressureControl control;
    control.begin(50.0f);
    for (int i = 0; i < 40; i++) {
      control.step(0.0f, rig.p, 0.0f, 0.05f);
    }
    CHECK(pumpLevelOfDrive(control.drive()) == 0);
  }

  if (fails == 0) {
    printf("test_pressure_control: ALL OK\n");
  }
  return fails;
}
