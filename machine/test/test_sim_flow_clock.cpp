// The time of the volumes, from the flow sensor to the level of the pump, through ExtractionController and PumpController as the firmware
// links them, with a clock that moves on inside the passes. The simulated flow is just the one
// asked and each volume agrees with its time, so the level must never move. It does as soon as a time is not the one of the volumes: on
// coffee #10 of 2026-12-29 it went back by 1 ms and the pump jumped by 11 %.
#include <cstdio>
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"
#include "MenuSettings.h"

int main() {
  int moved = 0, steps = 0, oldVolumes = 0;
  // The wait ends anywhere between two counts of the sensor, according to the length of the passes: a phase then starts on volumes that are not new
  for (int length = 3; length <= 23; length++) {
    t = 1000;
    FlowSensor f;
    CupCounter c(f);
    ExtractionController e(PIN_PUMP_RELAY, PIN_VALVE_RELAY, f, c);
    e.begin();
    f.begin();
    e.start(t, menu(10, 3, FLOW_SIM_PUMP_ML_PER_S));
    bool running = false;
    for (int pass = 1; pass < 60000 && e.isActive(); pass++) {
      t += length;
      const uint32_t now = t;          // the pass reads its time once...
      if (pass % 5 == 0) t += 1;       // ...and the clock goes on
      f.update();
      if (pass % 3 == 0) t += 1;
      const uint32_t age = t - f.volumeAt();
      e.update(now, 60);
      if (e.state() != EXTRACTION_RUNNING) continue;
      if (!running && age > 50) oldVolumes++;
      running = true;
      steps++;
      if (e.pumpLevel() != FLOW_LIMIT_START_LEVEL) moved++;
    }
    CHECK(running && e.state() == EXTRACTION_FINISHED);
  }
  printf("the level moved in %d passes of %d; %d phases of 21 started on old volumes\n", moved, steps, oldVolumes);
  CHECK(moved == 0 && steps > 10000 && oldVolumes >= 5);

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
