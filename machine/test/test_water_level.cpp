// WaterLevel (test): the driver against the sensor of ArduinoStubs.cpp (stubWaterSensor). Checked: the detection at the start and its end, one
// transaction per pass, the 200 ms before the read, the distances refused, the median, the level and its two ends, the sensor lost,
// a bad first echo.
#include <cstdio>
#include <cstring>
#include "src/common/config/Config.h"
#include "src/hw/drivers/WaterLevel.h"
#include "TestSupport.h"

static const int16_t FULL = 50, EMPTY = 250;

static void passes(WaterLevel &w, uint32_t ms) {
  for (uint32_t end = t + ms; t < end; t += 10) {
    const unsigned before = stubWaterSensor.transactions;
    w.update(t);
    CHECK(stubWaterSensor.transactions - before <= 1);
  }
}

// Long enough for the median to be the distance given
static void settle(WaterLevel &w, uint32_t mm) {
  stubWaterSensor.micrometres = mm * 1000;
  passes(w, 6 * WATER_LEVEL_PERIOD_MS);
}

int main() {
  // 1. no sensor: asked a few times at the start, then never again, even if one comes
  {
    stubWaterSensor = StubWaterSensor();
    t = 1000;
    WaterLevel w;
    passes(w, 60000);
    CHECK(!w.present() && w.distanceMm() == -1 && w.percent(FULL, EMPTY) == -1);
    CHECK(stubWaterSensor.transactions == WATER_LEVEL_DETECT_TRIES);
    stubWaterSensor.present = true;
    passes(w, 60000);
    CHECK(!w.present() && stubWaterSensor.transactions == WATER_LEVEL_DETECT_TRIES);
  }

  // 2. there: the first distance is read 200 ms after it was asked, the level is known at the fifth; one measurement per period
  {
    stubWaterSensor = StubWaterSensor();
    stubWaterSensor.present = true;
    stubWaterSensor.micrometres = 100400;
    t = 1000;
    WaterLevel w;
    w.update(t);
    CHECK(w.present() && stubWaterSensor.transactions == 1 && w.distanceMm() == -1);
    t += WATER_LEVEL_MEASURE_MS - 1; w.update(t); CHECK(stubWaterSensor.transactions == 1);
    t += 1; w.update(t); CHECK(stubWaterSensor.transactions == 2 && w.distanceMm() == -1);
    passes(w, (WATER_LEVEL_MEDIAN - 1) * WATER_LEVEL_PERIOD_MS); CHECK(w.distanceMm() == -1);   // the pass before the fifth is read
    passes(w, 10); CHECK(w.distanceMm() == 100 && w.percent(FULL, EMPTY) == 75);
    const unsigned before = stubWaterSensor.measurements;
    passes(w, 10 * WATER_LEVEL_PERIOD_MS);
    CHECK(stubWaterSensor.measurements - before == 10);

    // the two ends, and beyond them
    settle(w, 50);  CHECK(w.percent(FULL, EMPTY) == 100);
    settle(w, 30);  CHECK(w.percent(FULL, EMPTY) == 100);
    settle(w, 250); CHECK(w.percent(FULL, EMPTY) == 0);
    settle(w, 400); CHECK(w.percent(FULL, EMPTY) == 0);
    CHECK(w.percent(EMPTY, FULL) == -1 && w.percent(FULL, FULL) == -1);   // set the wrong way round

    // one point of difference is ignored, two are not, an end is always reached
    settle(w, 150); CHECK(w.percent(FULL, EMPTY) == 50);
    settle(w, 148); CHECK(w.percent(FULL, EMPTY) == 50);
    settle(w, 146); CHECK(w.percent(FULL, EMPTY) == 52);
    settle(w, 248); CHECK(w.percent(FULL, EMPTY) == 1);
    settle(w, 250); CHECK(w.percent(FULL, EMPTY) == 0);
    settle(w, 248); CHECK(w.percent(FULL, EMPTY) == 0);

    // two bad echoes in a row change nothing
    settle(w, 150);
    stubWaterSensor.micrometres = 400000; passes(w, 2 * WATER_LEVEL_PERIOD_MS); CHECK(w.distanceMm() == 150);
    settle(w, 150);

    // no echo (0, or out of the range): the level stays a moment, then is not known; the sensor is still asked, and comes back
    const uint32_t none[] = {0, 10000, 4600000, 0xFFFFFF};
    for (uint32_t value : none) {
      stubWaterSensor.micrometres = value;
      passes(w, (WATER_LEVEL_LOST - 1) * WATER_LEVEL_PERIOD_MS); CHECK(w.distanceMm() == 150);
      passes(w, 2 * WATER_LEVEL_PERIOD_MS); CHECK(w.distanceMm() == -1 && w.percent(FULL, EMPTY) == -1 && w.present());
      settle(w, 150); CHECK(w.distanceMm() == 150);
    }
    // not acknowledged any more: the same, with one transaction per period
    stubWaterSensor.present = false;
    const unsigned asked = stubWaterSensor.transactions;
    passes(w, 10 * WATER_LEVEL_PERIOD_MS);
    CHECK(w.distanceMm() == -1 && w.present() && stubWaterSensor.transactions - asked <= 11);
    stubWaterSensor.present = true; settle(w, 60); CHECK(w.percent(FULL, EMPTY) == 95);

    // asked, then not called for a while (water ran): that distance is too old, another is measured
    while (!stubWaterSensor.asked) { w.update(t); t += 10; }
    t += 60000; const unsigned measured = stubWaterSensor.measurements;
    w.update(t); CHECK(stubWaterSensor.measurements == measured + 1);

    char line[160];
    w.takeStatus(line, sizeof(line));
    CHECK(strstr(line, "sensor 1 | level 95 % | distance 60 mm, last 60 mm") == line);
  }

  // 3. a bad first echo, or two, is never the level: not known, then the good one, after the power-up and after a sensor lost
  for (int bad = 1; bad <= 2; bad++) {
    stubWaterSensor = StubWaterSensor();
    stubWaterSensor.present = true;
    t = 1000;
    WaterLevel w;

    for (int start = 0; start < 2; start++) {
      stubWaterSensor.micrometres = 400000;
      const unsigned before = stubWaterSensor.measurements;
      bool known = false;

      for (uint32_t end = t + 6 * WATER_LEVEL_PERIOD_MS; t < end; ) {
        passes(w, 10);
        if (stubWaterSensor.measurements - before == (unsigned)bad && !stubWaterSensor.asked) stubWaterSensor.micrometres = 150000;
        const int8_t level = w.percent(FULL, EMPTY);
        CHECK(level == -1 || level == 50);
        known = level == 50;
      }
      CHECK(known);

      stubWaterSensor.present = false;
      passes(w, (WATER_LEVEL_LOST + 1) * WATER_LEVEL_PERIOD_MS); CHECK(w.percent(FULL, EMPTY) == -1);
      stubWaterSensor.present = true;
    }
  }

  if (fails == 0) printf("test_water_level: ALL OK\n");
  return fails ? 1 : 0;
}
