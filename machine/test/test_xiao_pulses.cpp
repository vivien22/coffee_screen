// The ESP32-S3 (hw/platform/xiao_s3/PulseCounter.h): the pulses taken from a hardware counter that goes back to 0 at its limit
#include "src/hw/platform/xiao_s3/PulseCounter.h"
#include "TestSupport.h"

// The PCNT: the pulse that reaches the limit puts it back to 0
struct Hardware {
  int16_t count = 0;
  void pulses(uint32_t n) { count = (int16_t)((count + n) % PULSE_COUNTER_LIMIT); }
};

// Hundreds of turns of the counter, takes and looks of every size between: the sum is what came
static void noneLostNorTwice() {
  Hardware hardware;
  PulseCounter counter;
  uint32_t came = 0, taken = 0, random = 7;
  for (int i = 0; i < 200000; i++) {
    random = random * 1664525UL + 1013904223UL;
    const uint32_t n = (random >> 16) % ((i % 100) ? 40 : 32767);
    hardware.pulses(n);
    came += n;
    const uint32_t left = came - taken;
    CHECK(counter.waiting(hardware.count) == left);   // twice: a look takes nothing
    CHECK(counter.waiting(hardware.count) == left);
    if (i % 100 == 99 || left > 100) {
      taken += counter.take(hardware.count);
      CHECK(taken == came && counter.waiting(hardware.count) == 0);
    }
  }
  CHECK(came > 100UL * PULSE_COUNTER_LIMIT);
}

static void atTheLimit() {
  Hardware hardware;
  PulseCounter counter;
  hardware.pulses(32766);
  CHECK(counter.take(hardware.count) == 32766);
  hardware.pulses(1);                              // the one that puts it back to 0
  CHECK(hardware.count == 0 && counter.take(hardware.count) == 1);
  hardware.pulses(32766);                          // the most between two takes
  CHECK(counter.take(hardware.count) == 32766);

  // the limit itself, read before the hardware has gone back to 0
  PulseCounter late;
  CHECK(late.take(32766) == 32766 && late.take(32767) == 1 && late.take(0) == 0 && late.take(3) == 3);
}

// A reading that failed is replaced by the last one taken (PulsesXiao.cpp): no pulse, and those that came are given by the next good one
static void readingFailed() {
  PulseCounter counter;
  counter.take(500);
  CHECK(counter.take(counter.taken()) == 0);
  CHECK(counter.take(507) == 7);
}

int main() {
  noneLostNorTwice();
  atTheLimit();
  readingFailed();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
