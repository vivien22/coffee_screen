// PumpDimmer (test): the driver against the DimmerLink of ArduinoStubs.cpp (stubDimmer: registers, and a read that answers the register
// asked the time before, as the real one). Checked: one transaction per pass, the level set and read back, the shifted reads, the
// frequency and readiness, the level set again after a restart, the reset on 0 Hz, the silence and its end.
#include <cstdio>
#include "src/common/config/Config.h"
#include "src/hw/drivers/PumpDimmer.h"
#include "TestSupport.h"

static unsigned maxPerPass = 0;

// The passes of the loop (one every stepMs) for ms milliseconds
static void passes(PumpDimmer &d, uint32_t ms, uint32_t stepMs = 2) {
  for (uint32_t end = t + ms; t < end; t += stepMs) {
    const unsigned before = stubDimmer.transactions;
    d.update(t);
    const unsigned made = stubDimmer.transactions - before;
    if (made > maxPerPass) maxPerPass = made;
  }
}

int main() {
  // 1. at start: the level 0 is set (the module had 100), then confirmed by its read back; then the frequency: ready
  {
    stubDimmer = StubDimmer();
    stubDimmer.regs[0x10] = 100;
    t = 1000;
    PumpDimmer d;
    d.begin();
    CHECK(d.level() == -1 && !d.ready(t));
    d.update(t);
    CHECK(stubDimmer.regs[0x10] == 0 && d.level() == -1);   // written at once, not confirmed yet
    passes(d, DIMMER_SET_WAIT_MS + 100);
    CHECK(d.level() == 0);
    CHECK(d.frequency() == 50 && d.ready(t));

    // 2. a new level is written in a few passes, whatever the check in progress, and confirmed; nothing more is written
    for (int offset = 0; offset < 30; offset += 3) {
      passes(d, DIMMER_CHECK_MS + offset);
      const uint8_t level = stubDimmer.regs[0x10] == 100 ? 80 : 100;
      d.setLevel(level);
      passes(d, 40);
      CHECK(stubDimmer.regs[0x10] == level);
      passes(d, DIMMER_SET_WAIT_MS + 60);
      CHECK(d.level() == level);
    }
    const unsigned writes = stubDimmer.levelWrites;
    passes(d, 10000);
    CHECK(stubDimmer.levelWrites == writes && d.ready(t));

    // 3. a new level while the one before waits for its read back: sent at once (the stop of the pump)
    d.setLevel(60);
    passes(d, 40);
    CHECK(stubDimmer.regs[0x10] == 60 && d.level() == -1);
    d.setLevel(0);
    d.update(t);
    CHECK(stubDimmer.regs[0x10] == 0);
    t += 2;
    passes(d, DIMMER_SET_WAIT_MS + 100);
    CHECK(d.level() == 0);

    // 4. the real module reads 49 for 50: confirmed, and not set again at each check
    stubDimmer.readLess = 1;
    d.setLevel(50);
    passes(d, DIMMER_SET_WAIT_MS + 100);
    CHECK(d.level() == 50);
    const unsigned writes50 = stubDimmer.levelWrites;
    passes(d, 10000);
    CHECK(stubDimmer.levelWrites == writes50);
    stubDimmer.readLess = 0;

    // 5. the module restarted (level 0): the level is set again within two checks
    d.setLevel(80);
    passes(d, 1000);
    stubDimmer.regs[0x10] = 0;
    passes(d, 2 * DIMMER_CHECK_MS + DIMMER_RETRY_MS + 500);
    CHECK(stubDimmer.regs[0x10] == 80 && d.level() == 80);

    // 6. one lost transaction in four: never silent, the level still follows
    stubDimmer.failEvery = 4;
    const uint32_t lossy = t;
    while (t - lossy < 20000) {
      passes(d, 100);
      stubDimmer.failEvery = 4 + (t / 100) % 5;   // (not always the same step of the operation)
      CHECK(!d.silent());
    }
    stubDimmer.failEvery = 0;
    passes(d, 3000);
    CHECK(d.level() == 80 && d.ready(t));
  }

  // 7. the module started before the mains: 0 Hz and a level that is never confirmed (100 read back): the 0 Hz is seen all the same,
  //    the reset is sent once, nothing for DIMMER_RESET_WAIT_MS, then everything is normal
  {
    stubDimmer = StubDimmer();
    stubDimmer.calibrated = false;
    t = 100000;
    PumpDimmer d;
    d.begin();
    while (stubDimmer.resets == 0 && t < 110000) passes(d, 2);
    printf("reset after %lu ms\n", (unsigned long)(t - 100000));
    CHECK(stubDimmer.resets == 1 && t - 100000 < 3000);
    const unsigned before = stubDimmer.transactions;
    passes(d, DIMMER_RESET_WAIT_MS - 20);
    CHECK(stubDimmer.transactions == before && !d.silent());
    passes(d, 2500);
    CHECK(d.frequency() == 50 && d.ready(t) && d.level() == 0 && stubDimmer.resets == 1);
  }

  // 8. the mains never comes: reset again, at most every DIMMER_RESET_EVERY_MS; it answers, so it is not silent, only not ready
  {
    stubDimmer = StubDimmer();
    stubDimmer.calibrated = false;
    stubDimmer.mains = false;
    t = 200000;
    PumpDimmer d;
    d.begin();
    for (int i = 0; i < 35; i++) {
      passes(d, 1000);
      CHECK(!d.silent() && !d.ready(t));
    }
    CHECK(stubDimmer.resets >= 2 && stubDimmer.resets <= 4);
  }

  // 9. the module hangs: silent after DIMMER_SILENT_MS, still asked (slowly); back again: the level is set, ready
  {
    stubDimmer = StubDimmer();
    t = 300000;
    PumpDimmer d;
    d.begin();
    d.setLevel(100);
    passes(d, 3000);
    CHECK(d.level() == 100 && d.ready(t) && !d.silent());
    stubDimmer.present = false;
    const uint32_t hungAt = t;
    while (!d.silent() && t - hungAt < 10000) passes(d, 2);
    printf("silent after %lu ms\n", (unsigned long)(t - hungAt));
    CHECK(d.silent() && t - hungAt <= DIMMER_SILENT_MS + 500);
    CHECK(!d.ready(t) && d.level() == -1);
    const unsigned asked = stubDimmer.transactions;
    passes(d, 10000);
    CHECK(d.silent());
    CHECK(stubDimmer.transactions - asked >= 5 && stubDimmer.transactions - asked <= 10000 / DIMMER_SILENT_RETRY_MS + 2);
    stubDimmer.present = true;
    stubDimmer.regs[0x10] = 0;
    passes(d, DIMMER_SILENT_RETRY_MS + 2 * DIMMER_CHECK_MS + 500);
    CHECK(!d.silent() && d.level() == 100 && stubDimmer.regs[0x10] == 100 && d.ready(t));
  }

  // 10. values that make no sense (all 255: noise, or a module that is not awake) are failures: silent, never ready
  {
    stubDimmer = StubDimmer();
    stubDimmer.garbage = true;
    t = 400000;
    PumpDimmer d;
    d.begin();
    passes(d, DIMMER_SILENT_MS + 1000);
    CHECK(d.silent() && !d.ready(t) && d.level() == -1);
  }

  // 11. a pass of the loop that comes 5 s late is not a silence
  {
    stubDimmer = StubDimmer();
    t = 500000;
    PumpDimmer d;
    d.begin();
    passes(d, 3000);
    t += 5000;
    passes(d, 2000);
    CHECK(!d.silent() && d.ready(t) && d.level() == 0);
  }

  // 11b. one 0 Hz between good readings, the pump running: nothing is reset, the level stays. 0 Hz that lasts (the module restarted
  //      without the mains): reset, then everything is normal again
  {
    stubDimmer = StubDimmer();
    t = 600000;
    PumpDimmer d;
    d.begin();
    d.setLevel(100);
    passes(d, 3000);
    CHECK(d.level() == 100 && d.frequency() == 50);

    for (int i = 0; i < 3; i++) {   // (each one is forgotten after a good reading: they do not add up)
      stubDimmer.calibrated = false;
      while (d.frequency() != 0 && t < 700000) passes(d, 1);
      stubDimmer.calibrated = true;
      passes(d, 5000);
      CHECK(stubDimmer.resets == 0 && stubDimmer.regs[0x10] == 100 && d.level() == 100 && d.frequency() == 50 && d.ready(t));
    }

    stubDimmer.calibrated = false;
    const uint32_t zeroFrom = t;
    while (stubDimmer.resets == 0 && t - zeroFrom < 10000) passes(d, 1);
    printf("reset after %lu ms of 0 Hz\n", (unsigned long)(t - zeroFrom));
    CHECK(stubDimmer.resets == 1 && t - zeroFrom < 5000);
    passes(d, DIMMER_RESET_WAIT_MS + 2500);
    CHECK(stubDimmer.resets == 1 && d.level() == 100 && d.ready(t));
  }

  // 12. across the wrap of millis()
  {
    stubDimmer = StubDimmer();
    uint32_t now = 0xFFFFFFFFu - 2000;
    t = now;
    PumpDimmer d;
    d.begin();
    d.setLevel(100);
    for (int i = 0; i < 4000; i++, now += 2) d.update(now);
    CHECK(d.level() == 100 && d.ready(now) && !d.silent());
  }

  CHECK(maxPerPass == 1);   // never two transactions in a pass: the loop is not held up

  if (fails == 0) printf("test_pump_dimmer: ALL OK\n");
  return fails ? 1 : 0;
}
