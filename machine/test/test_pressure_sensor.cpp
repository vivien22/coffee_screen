// PressureSensor: the conversion of a window (ratio of the 5 V) into bar, the zero, the fault of the sensor (out of range), the
// windows taken from the queue of the interrupt (stub of ArduinoStubs.cpp), and the line of the console command b.
#include <cstdio>
#include <cmath>
#include <cstring>
#include "src/common/config/Config.h"
#include "src/hw/drivers/PressureSensor.h"
#include "src/hw/platform/Platform.h"
#include "TestSupport.h"

extern PressureWindow stubPressureWindows[16];
extern int stubPressureCount;

static const float DT = 0.020f;

// Feeds the same ratio for a while (the filter settles on it)
static void hold(PressureSensor &s, float ratio, int windows = 250) {
  for (int i = 0; i < windows; i++) {
    s.addWindow(ratio, DT);
  }
}

int main() {
  // ---- conversion: 0.5 V = 0 bar, 2.5 V = 6 bar, 4.5 V = 12 bar (ratios of the 5 V)
  {
    PressureSensor s;
    hold(s, 0.1f);
    CHECK(fabsf(s.bar()) < 0.01f);
    hold(s, 0.5f);
    CHECK(fabsf(s.bar() - 6.0f) < 0.01f);
    CHECK(fabsf(s.windowBar() - 6.0f) < 1e-4f);
    hold(s, 0.9f);
    CHECK(fabsf(s.bar() - 12.0f) < 0.01f);
    CHECK(!s.faulty());
  }

  // ---- the zero: a sensor that gives 0.51 V at 0 bar
  {
    PressureSensor s;
    s.setZeroRatio(0.102f);
    hold(s, 0.102f);
    CHECK(fabsf(s.bar()) < 0.01f);
    hold(s, 0.502f);
    CHECK(fabsf(s.bar() - 6.0f) < 0.01f);
  }

  // ---- out of range: a few windows are forgiven, PRESSURE_FAULT_WINDOWS in a row make a fault (0 bar), a good one ends it
  {
    PressureSensor s;
    hold(s, 0.5f);   // 6 bar
    for (int i = 0; i < PRESSURE_FAULT_WINDOWS - 1; i++) {
      s.addWindow(0.0f, DT);   // unplugged: the input goes to 0
    }
    CHECK(!s.faulty());
    CHECK(fabsf(s.bar() - 6.0f) < 0.01f);   // the windows out of range are not filtered in
    s.addWindow(0.0f, DT);
    CHECK(s.faulty());
    CHECK(s.bar() == 0.0f);
    CHECK(!s.valid());   // (not started either: addWindow() is called by the test)
    s.addWindow(0.99f, DT);   // a short to the 5 V: still faulty
    CHECK(s.faulty());

    s.addWindow(0.3f, DT);   // plugged again: 3 bar at once (the filter starts again, without the old 6 bar)
    CHECK(!s.faulty());
    CHECK(fabsf(s.bar() - 3.0f) < 1e-4f);
  }

  // ---- lost() and neverGood(): one good window makes the difference, for good
  {
    PressureSensor s;
    CHECK(!s.lost() && !s.neverGood() && !s.gone());   // nothing known yet
    hold(s, 0.0f, PRESSURE_FAULT_WINDOWS - 1);
    CHECK(!s.neverGood());
    hold(s, 0.0f, 1);
    CHECK(s.neverGood() && !s.lost() && s.gone());
    hold(s, PRESSURE_ZERO_RATIO, 1);
    CHECK(!s.neverGood() && !s.lost() && !s.gone());
    hold(s, 0.0f, PRESSURE_FAULT_WINDOWS);
    CHECK(!s.neverGood() && s.lost() && s.gone());

    extern bool stubPressureBegins;
    stubPressureBegins = false;   // nothing to read it with
    PressureSensor unread;
    CHECK(!unread.begin() && unread.neverGood());
    stubPressureBegins = true;
  }

  // ---- overpressure: PRESSURE_MAX_WINDOWS windows in a row at or over PRESSURE_MAX_BAR, then kept; a fault never counts
  {
    const float over = PRESSURE_ZERO_RATIO + (PRESSURE_MAX_BAR + 0.2f) * PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR;
    const float exact = PRESSURE_ZERO_RATIO + PRESSURE_MAX_BAR * PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR + 1e-5f;
    PressureSensor s;
    hold(s, 0.6f);   // 7.5 bar
    for (int i = 0; i < PRESSURE_MAX_WINDOWS - 1; i++) {
      s.addWindow(over, DT);
    }
    s.addWindow(0.6f, DT);   // a spike: forgotten
    CHECK(!s.overLimit());
    for (int i = 0; i < PRESSURE_MAX_WINDOWS - 1; i++) {
      s.addWindow(over, DT);
    }
    CHECK(!s.overLimit());
    s.addWindow(exact, DT);   // exactly the limit counts
    CHECK(s.overLimit());
    hold(s, 0.5f, 10);   // back down: still kept (only a reboot clears it)
    CHECK(s.overLimit());
    CHECK(s.peakBar() >= PRESSURE_MAX_BAR);

    PressureSensor shorted;
    hold(shorted, 0.99f, 20);   // a short to the 5 V reads "13.4 bar": a fault, not an overpressure
    CHECK(shorted.faulty() && !shorted.overLimit());
    CHECK(shorted.saturated());   // over the range: the machine decides (an overpressure while the pump runs)
    shorted.addWindow(0.5f, DT);
    CHECK(!shorted.saturated() && !shorted.faulty());
    PressureSensor low;
    hold(low, 0.01f, 20);   // under the range (a cut wire): never "saturated"
    CHECK(low.faulty() && !low.saturated());
  }

  // ---- the windows of the interrupt: sum and count of 14-bit readings
  {
    PressureSensor s;
    CHECK(s.begin());
    CHECK(!s.valid());   // started, nothing read yet
    stubPressureCount = 3;
    for (int i = 0; i < 3; i++) {
      stubPressureWindows[i].count = PRESSURE_WINDOW_SAMPLES;
      stubPressureWindows[i].sum = (uint32_t)(8192 * PRESSURE_WINDOW_SAMPLES);   // half of the 5 V: 6 bar
    }
    CHECK(s.update() == 3);
    CHECK(s.valid());
    CHECK(s.update() == 0);
    CHECK(s.windows() == 3);
    CHECK(fabsf(s.ratio() - 0.5f) < 1e-6f);
    CHECK(fabsf(s.windowBar() - 6.0f) < 1e-4f);
  }

  // ---- the line of the command b
  {
    PressureSensor s;
    s.begin();
    hold(s, 0.5f);
    s.addWindow(0.5025f, DT);   // 6.0375 bar
    char line[220];
    s.takeStatus(line, sizeof(line));
    printf("%s\n", line);
    CHECK(strncmp(line, "PRESSURE 6.0", 12) == 0);
    CHECK(strstr(line, "window 6.04 bar (0.5025 = 2513 mV)") != 0);
    CHECK(strstr(line, "min 6.00 max 6.04 bar") != 0);
    CHECK(strstr(line, "zero 0.1000") != 0);
    CHECK(strstr(line, "now no") != 0);
  }

  printf("%s\n", fails ? "FAILED" : "all passed");
  return fails ? 1 : 0;
}
