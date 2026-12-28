// The pressure on the XIAO: the readings of a modelled ADS1115 (its conversions take their time, its clock is wrong by 10 %) through PressureSampler
// and PressureWindows, and what PressureSensor makes of the windows. Nothing here was compared with a real one.
#include <cmath>
#include <vector>
#include "src/hw/drivers/PressureSensor.h"
#include "src/hw/platform/xiao_s3/PressureSampler.h"
#include "TestSupport.h"

static const float PI_F = 3.14159265f;
static float barToRatio(float bar) { return 0.1f + 0.8f * bar / 12.0f; }
static float windowRatio(const PressureWindow &w) { return (float)w.sum / w.count / PRESSURE_ADC_FULL; }
static float windowBar(const PressureWindow &w) { return (windowRatio(w) - 0.1f) * 15.0f; }

// The time, the bus and the ADC. Times in us.
struct Model {
  double now = 0;
  double clock = 1.0;          // 0.9 to 1.1: the speed of the clock of the ADC
  double driverUs = 60;        // added to each transaction
  double heldUs = 0;           // once: the task is held up between the order and the read
  bool silent = false;         // nothing is acknowledged
  bool frozen = false;         // acknowledges, converts no more
  float bar = 5, rise = 0, ripple = 0, phase = 0, volts = 5, railRipple = 0;
  int harmonic = 1;

  int16_t result = 0;          // the register: the last conversion that ended
  bool busy = false;
  double from = 0, until = 0;
  PressureWindows::Channel channel;
  int orders = 0, railOrders = 0, tooEarly = 0;
  std::vector<PressureWindow> windows;

  double barAt(double us) const { return bar + rise * us / 1e6 + ripple * sin(2 * PI_F * 50 * harmonic * us / 1e6 + phase); }
  void settle(double at) {
    if (!busy || until > at) return;
    busy = false;
    double sum = 0;
    for (int i = 0; i < 20; i++) sum += barToRatio((float)barAt(from + (until - from) * (i + 0.5) / 20));
    const double pin = channel == PressureWindows::CHANNEL_RAIL ? volts + railRipple * sin(2 * PI_F * 100 * from / 1e6) : volts * sum / 20;
    if (!frozen) result = (int16_t)lround(pin * 12 / 22 / 4.096 * 32768);
  }

  bool start(PressureWindows::Channel c) {
    if (silent) { now += 100 + driverUs; return false; }
    now += 380;
    settle(now);
    if (busy) tooEarly++;      // an order during a conversion
    busy = true;
    channel = c;
    from = now;
    until = now + 1e6 / 860 / clock;
    orders++;
    railOrders += c == PressureWindows::CHANNEL_RAIL;
    now += driverUs + heldUs;
    heldUs = 0;
    return true;
  }
  bool read(int16_t &raw) {
    if (silent) { now += 100 + driverUs; return false; }
    settle(now + 270);         // the register is taken after its address, 27 bits
    raw = result;
    now += 480 + driverUs;
    return true;
  }
  uint64_t nowUs() const { return (uint64_t)now; }
  void window(const PressureWindow &w) { windows.push_back(w); }
};

struct Bench {
  Model adc;
  BusSchedule schedule;
  PressureSampler<Model> sampler{adc};
  double tick = 0;
  // the slots, each begun lateUs after its tick
  void run(int slots, double lateUs = 0) {
    for (int i = 0; i < slots; i++) {
      tick += 2500;
      if (adc.now < tick + lateUs) adc.now = tick + lateUs;
      const BusSchedule::Slot slot = schedule.wake((uint64_t)adc.now);
      if (slot.isNew) sampler.slot(slot);
    }
  }
  void away(int slots) { tick += slots * 2500.0; }
};

static void normal() {
  for (double clock : {0.9, 1.0, 1.1}) for (float volts : {4.6f, 5.0f, 5.4f}) for (float bar : {0.0f, 9.0f, 12.0f}) {
    Bench b;
    b.adc.clock = clock; b.adc.volts = volts; b.adc.bar = bar;
    b.run(1 + 8 * 100);
    CHECK(b.adc.windows.size() == 100);                 // one every 20 ms, the first included
    CHECK(b.adc.tooEarly == 0);
    CHECK(b.adc.railOrders >= 9 && b.adc.railOrders <= 11);
    for (const PressureWindow &w : b.adc.windows) CHECK(w.count == PRESSURE_WINDOW_SAMPLES && fabsf(windowBar(w) - bar) < 0.003f);
  }
}

// The ripple of 50 Hz and its harmonics is not seen, also in the windows with a reading of the rail, whatever its phase
static float worstRipple(int harmonic, double clock, int from, int step) {
  float worst = 0;
  for (int p = 0; p < 16; p++) {
    Bench b;
    b.adc.clock = clock; b.adc.ripple = 1; b.adc.harmonic = harmonic; b.adc.phase = p * PI_F / 8;
    b.run(1 + 8 * 120);
    for (size_t i = from; i < b.adc.windows.size(); i += step) worst = fmaxf(worst, fabsf(windowBar(b.adc.windows[i]) - 5));
  }
  return worst;
}
static void ripple() {
  for (int harmonic = 1; harmonic <= 7; harmonic++) for (double clock : {0.9, 1.1}) CHECK(worstRipple(harmonic, clock, 1, 1) < 0.004f);
  CHECK(worstRipple(8, 1.0, 1, 1) > 0.3f);              // 400 Hz is not cancelled: the known limit
  CHECK(worstRipple(1, 1.0, 0, 1000) > 0.1f);           // the very first window has nothing to put in the place of the rail: 1/7 of it
}

// A ramp: what the reading of the rail costs
static void ramp() {
  Bench b;
  b.adc.bar = 0; b.adc.rise = 20;                       // bar/s
  b.run(1 + 8 * 25);
  float worst = 0;
  for (int i = 1; i < 25; i++) {
    const float middle = 20 * (i * 20 + 2.5f + 0.38f + 0.58f + 8.75f) / 1000;
    worst = fmaxf(worst, fabsf(windowBar(b.adc.windows[i]) - middle));
  }
  CHECK(worst < 0.055f);
}

static bool allZero(const std::vector<PressureWindow> &w, size_t from) {
  for (size_t i = from; i < w.size(); i++) if (w[i].sum != 0 || w[i].count == 0) return false;
  return true;
}

static void adcSilent() {
  Bench never;                                          // from the start
  never.adc.silent = true;
  never.run(1 + 80);
  CHECK(never.adc.windows.size() == 10 && allZero(never.adc.windows, 0));

  Bench b;
  b.run(1 + 80 + 3);                                    // in the middle of a window
  b.adc.silent = true;
  b.run(80);
  CHECK(b.adc.windows.size() == 20 && allZero(b.adc.windows, 11));
  b.adc.silent = false;
  b.run(80);
  CHECK(b.adc.windows.size() == 30);
  for (size_t i = 22; i < 30; i++) CHECK(fabsf(windowBar(b.adc.windows[i]) - 5) < 0.003f);
}

// It acknowledges but gives the same result for ever: the rail then reads as the pressure did. Seen at the next readings of the rail.
static void adcFrozen() {
  Bench b;
  b.run(1 + 80);
  b.adc.frozen = true;
  b.adc.result = (int16_t)lround(barToRatio(5) * 5.0 * 12 / 22 / 4.096 * 32768);
  b.run(8 * 20);
  CHECK(allZero(b.adc.windows, 21) && b.adc.windows.size() == 30);
}

static void badRail() {
  for (float volts : {4.3f, 5.7f, 0.0f}) {
    Bench b;
    b.run(1 + 80);
    b.adc.volts = volts;
    b.run(8 * 20);
    CHECK(b.adc.windows.size() == 30 && allZero(b.adc.windows, 21));
    b.adc.volts = 5;
    b.run(8 * 5);
    for (size_t i = 32; i < 35; i++) CHECK(fabsf(windowBar(b.adc.windows[i]) - 5) < 0.003f);   // read again in each window until it is good
  }
}

// One reading or two that fail: replaced, the ripple still cancels out. Four in a window, or the same place twice: it is not trusted, or has fewer.
static void railRipple() {
  // 100 Hz on the 5 V, read at one instant each time: the mean of 8 readings, each one place further, is the mean of the rail
  Bench b;
  b.adc.railRipple = 0.05f;
  b.run(1 + 8 * 200);
  for (size_t i = 80; i < 200; i++) CHECK(fabsf(windowBar(b.adc.windows[i]) - 5) < 0.003f);
}

// The readings of the rail alone fail: the last mean stands for two of them, not for ever
static void railMissed() {
  PressureWindows w;
  PressureWindow out;
  int zeros = 0, count = 0, failed = 0;
  for (int i = 0; i < 8 * 40; i++) {
    const PressureWindows::Channel c = w.nextChannel();
    const bool rail = c == PressureWindows::CHANNEL_RAIL, good = !rail || i < 8 * 5;
    failed += !good;
    if (w.add(c, good, rail ? 21818 : 10000, out)) {
      count++;
      zeros += out.sum == 0;
      CHECK((out.sum == 0) == (failed >= 3));
    }
  }
  CHECK(count == 40 && zeros > 20);
}

static void missedReadings() {
  Bench b;
  b.adc.ripple = 0.5f;
  b.run(1 + 8 * 3 + 2);
  b.adc.silent = true;
  b.run(1);                                             // the order and the read of the one before are lost: 2 readings
  b.adc.silent = false;
  b.run(8 * 4 - 3);
  CHECK(b.adc.windows.size() == 7);
  for (size_t i = 1; i < b.adc.windows.size(); i++) CHECK(fabsf(windowBar(b.adc.windows[i]) - 5) < 0.004f);

  Bench c;
  c.run(1 + 8 * 3);
  c.adc.silent = true;
  c.run(3);
  c.adc.silent = false;
  c.run(8 * 2 - 3);
  CHECK(c.adc.windows.size() == 5 && c.adc.windows[3].sum == 0 && c.adc.windows[4].sum != 0);
}

// The task held up between the order and the read: the register holds the new conversion, of another channel maybe. Not used.
static void heldUp() {
  Bench b;
  b.run(1 + 8 * 10 - 1);
  for (int i = 0; i < 400; i++) {                       // at every place of the window, the one of the rail too
    b.adc.heldUs = 900;
    b.run(1);
    b.run(10);
  }
  for (const PressureWindow &w : b.adc.windows) CHECK(w.sum == 0 || fabsf(windowBar(w) - 5) < 0.003f);
  int zeros = 0;
  for (const PressureWindow &w : b.adc.windows) zeros += w.sum == 0;
  CHECK(zeros == 0);
}

// Late slots: started if it can end before the next order, else left out. Never an order during a conversion.
static void lateSlots() {
  for (double clock : {0.9, 1.1}) for (double late = 0; late < 2500; late += 50) {
    Bench b;
    b.adc.clock = clock;
    b.run(20);
    b.run(1, late);
    b.run(40);
    CHECK(b.adc.tooEarly == 0);
    CHECK(b.adc.windows.size() == 7);
    for (const PressureWindow &w : b.adc.windows) CHECK(fabsf(windowBar(w) - 5) < 0.003f);
  }
}

// The task away: the windows of that time come at its return, not trusted (40 slots at most)
static void away() {
  Bench b;
  b.run(1 + 8 * 4);
  b.away(16);
  b.run(8);
  CHECK(b.adc.windows.size() == 7);
  CHECK(b.adc.windows[4].sum == 0 && b.adc.windows[5].sum == 0 && fabsf(windowBar(b.adc.windows[6]) - 5) < 0.003f);
  b.away(400);                                          // the 1 s of a call of the driver that does not come back
  b.run(8);
  CHECK(b.adc.windows.size() == 7 + 5 + 1);
  CHECK(allZero(std::vector<PressureWindow>(b.adc.windows.begin() + 7, b.adc.windows.begin() + 12), 0));
}

static void silence() {
  WindowSilence s;
  CHECK(!s.due(1000, 1000) && !s.due(1039, 1000));
  uint32_t fifth = 0;
  int given = 0;
  for (uint32_t now = 1040; now < 1200; now++) while (s.due(now, 1000)) if (++given == 5) fifth = now;
  CHECK(fifth == 1120 && given == 8);
  CHECK(!s.due(1200, 1190) && !s.due(1229, 1190) && s.due(1230, 1190) && !s.due(1230, 1190));   // windows came again, then not
  WindowSilence wrap;                                   // over the wrap of millis()
  CHECK(!wrap.due(10, 0xFFFFFFF0u) && wrap.due(30, 0xFFFFFFF0u));
}

// What the driver makes of it: the fault, the overpressure, the return
static void sensor() {
  Bench b;
  PressureSensor p;
  size_t taken = 0;
  auto feed = [&](int windows) {
    b.run(8 * windows);
    for (; taken < b.adc.windows.size(); taken++) p.addWindow(windowRatio(b.adc.windows[taken]), 0.020f);
  };
  b.run(1);
  feed(30);
  CHECK(!p.faulty() && fabsf(p.bar() - 5) < 0.01f);
  b.adc.silent = true;
  feed(4); CHECK(!p.faulty());                          // (the window begun counts among the good ones or not: 5 or 6)
  feed(2); CHECK(p.faulty() && p.bar() == 0 && !p.overLimit() && !p.saturated());
  b.adc.silent = false;
  feed(3); CHECK(!p.faulty() && fabsf(p.bar() - 5) < 0.01f);
  b.adc.bar = 12.3f;
  feed(4); CHECK(!p.overLimit());
  feed(2); CHECK(p.overLimit());                        // the same 100 ms as on the R4

  PressureSensor q;                                     // the signal shorted to the 5 V: over the range, not over the limit
  Bench s;
  s.adc.bar = 13.4f;
  s.run(1 + 8 * 6);
  for (const PressureWindow &w : s.adc.windows) q.addWindow(windowRatio(w), 0.020f);
  CHECK(q.saturated() && q.faulty() && !q.overLimit());
}

int main() {
  normal();
  ripple();
  ramp();
  adcSilent();
  adcFrozen();
  badRail();
  railRipple();
  railMissed();
  missedReadings();
  heldUp();
  lateSlots();
  away();
  silence();
  sensor();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
