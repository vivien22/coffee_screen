// The pressure on the XIAO: the results of a modelled ADS1115 that converts all the time, through PressureSampler and PressureWindows, and what PressureSensor
// makes of the windows. Two chips are modelled: the module of the carrier, slow to settle (its times were measured on the board, 2027-01-02), and a genuine
// one (its data sheet). Everything is tried with both, each at the slowest and the fastest of its clock.
#include <cmath>
#include <vector>
#include "src/hw/drivers/PressureSensor.h"
#include "src/hw/platform/xiao_s3/PressureSampler.h"
#include "TestSupport.h"

typedef PressureWindows Windows;
static const float PI_F = 3.14159265f;
static float barToRatio(float bar) { return 0.1f + 0.8f * bar / 12.0f; }
static float windowRatio(const PressureWindow &w) { return (float)w.sum / w.count / PRESSURE_ADC_FULL; }
static float windowBar(const PressureWindow &w) { return (windowRatio(w) - 0.1f) * 15.0f; }

// The same numbers for the same seed, on every computer
struct Dice {
  uint32_t state;
  explicit Dice(uint32_t seed) : state(seed * 2654435761u + 1) {}
  double upTo(double max) { state = state * 1664525u + 1013904223u; return (state >> 8) / 16777216.0 * max; }
  double noise() { double sum = -6; for (int i = 0; i < 12; i++) sum += upTo(1); return sum; }
};

struct Chip {
  const char *name;
  double conversionUs;
  bool slow;        // 4 conversions to settle after a change of input, the old result meanwhile; its filter spans 4 conversions
  double noise;     // counts, rms
};
static const Chip CHIPS[] = {{"module, fast", 1170, true, 6},   {"module", 1230, true, 6},   {"module, slow", 1300, true, 6},
                             {"genuine, fast", 1057, false, 0}, {"genuine", 1163, false, 0.5}, {"genuine, slow", 1292, false, 0.5}};

static const double NEVER = 1e18;

// The time, the bus and the ADC. Times in us.
struct Model {
  Chip chip;
  Dice dice;
  double now = 0;
  double driverUs = 60;        // added to each transaction

  // what it measures
  float bar = 5, rise = 0, ripple = 0, phase = 0, volts = 5, railRipple = 0;
  int harmonic = 1;
  double stepAt = NEVER;
  float stepTo = 0;

  // what goes wrong
  bool silent = false;         // nothing is acknowledged
  int failing = -1;            // this transaction, counted from 0, is not
  double frozenAt = NEVER;     // answers, converts no more
  double stuckAt = NEVER;      // its input does not change any more
  double restartAt = NEVER;    // once: its configuration is lost, its result is 0

  // the chip
  uint16_t config = 0;         // 0: at the start, or restarted
  Windows::Channel input = Windows::CHANNEL_PRESSURE, next = Windows::CHANNEL_PRESSURE;
  double endAt = NEVER;        // of the conversion that runs
  int16_t result = 0;

  int transactions = 0, inSlot = 0, failedInSlot = 0, toRail = 0;
  std::vector<PressureWindow> windows;
  std::vector<double> at;      // when each came

  Model(const Chip &c, uint32_t seed) : chip(c), dice(seed) {}

  double barAt(double us) const {
    return (us >= stepAt ? stepTo : bar) + rise * us / 1e6 + (ripple == 0 ? 0 : ripple * sin(2 * PI_F * 50 * harmonic * us / 1e6 + phase));
  }

  // One conversion that ends at `end`. The slow one weighs 4 conversions, as 4 means one after the other; both are 0.6 ms behind (the capacitor of the input)
  double measured(double end) const {
    if (input == Windows::CHANNEL_RAIL) return (volts + railRipple * sin(2 * PI_F * 100 * end / 1e6)) * 12000 / 21970;
    const int POINTS = 6;
    const double to = end - 600, span = chip.conversionUs * (chip.slow ? 4 : 1);
    double value = 0;
    if (rise == 0 && ripple == 0 && (stepAt > to || stepAt < to - span)) {
      value = barAt(to);
    } else {
      static double weights[4 * POINTS];
      if (weights[0] == 0) {
        std::vector<double> w(1, 1.0);
        for (int pass = 0; pass < 4; pass++) {
          std::vector<double> wider(w.size() + POINTS - 1, 0.0);
          for (size_t i = 0; i < w.size(); i++) for (int k = 0; k < POINTS; k++) wider[i + k] += w[i] / POINTS;
          w = wider;
        }
        for (size_t i = 0; i < w.size(); i++) weights[i] = w[i];
      }
      const int points = chip.slow ? 4 * POINTS - 3 : 4 * POINTS;
      for (int i = 0; i < points; i++) value += (chip.slow ? weights[i] : 1.0 / points) * barAt(to - span * (i + 0.5) / points);
    }
    return volts * barToRatio((float)value) * 12000 / 21980;
  }

  void runTo(double t) {
    while (endAt <= t && endAt <= restartAt) {
      if (endAt < frozenAt) result = (int16_t)lround(measured(endAt) / 4.096 * 32768 + chip.noise * dice.noise());
      input = next;
      endAt += chip.conversionUs;
    }
    if (restartAt <= t) {
      config = 0x8583;
      result = 0;
      endAt = restartAt = NEVER;
    }
  }

  bool answers() {
    const bool failed = silent || transactions == failing;
    transactions++;
    inSlot++;
    failedInSlot += failed;
    if (failed) now += 100 + driverUs;
    return !failed;
  }

  bool select(Windows::Channel channel) {
    if (!answers()) return false;
    now += 380;
    runTo(now);
    const bool ran = endAt != NEVER;
    config = channel == Windows::CHANNEL_RAIL ? 1 : 2;
    if (now < stuckAt) next = channel;
    toRail += channel == Windows::CHANNEL_RAIL;
    if (chip.slow) {
      endAt = now + 4 * chip.conversionUs + (ran ? 600 : 1650);   // it starts again; the result stays
      input = next;
    } else if (!ran) {
      endAt = now + 30 + chip.conversionUs;
      input = next;
    }                          // (else the conversion that runs ends on the old input)
    now += driverUs;
    return true;
  }
  bool configured(Windows::Channel channel, bool &same) {
    if (!answers()) return false;
    now += 480;
    runTo(now);
    same = config == (channel == Windows::CHANNEL_RAIL ? 1 : 2);
    now += driverUs;
    return true;
  }
  bool read(int16_t &raw) {
    if (!answers()) return false;
    runTo(now + 270);          // the register is taken after its address, 27 bits
    raw = result;
    now += 480 + driverUs;
    return true;
  }
  uint64_t nowUs() const { return (uint64_t)now; }
  void window(const PressureWindow &w) { windows.push_back(w); at.push_back(now); }
};

struct Bench {
  Model adc;
  BusSchedule schedule;
  PressureSampler<Model> sampler{adc};
  double tick = 0, longest = 0;
  explicit Bench(const Chip &chip, uint32_t seed = 1) : adc(chip, seed) {}
  // the slots, each begun 20 to 50 us after its tick, or lateUs more
  void run(int slots, double lateUs = 0) {
    for (int i = 0; i < slots; i++) {
      tick += 2500;
      const double begins = tick + 20 + adc.dice.upTo(30) + lateUs;
      if (adc.now < begins) adc.now = begins;
      const double from = adc.now;
      const BusSchedule::Slot slot = schedule.wake((uint64_t)adc.now);
      adc.inSlot = adc.failedInSlot = 0;
      if (slot.isNew) sampler.slot(slot);
      CHECK(adc.inSlot <= 2 && adc.failedInSlot <= 1);
      longest = fmax(longest, adc.now - from);
    }
  }
  void runWindows(int n) { run(8 * n); }
  void away(int slots) { tick += slots * 2500.0; }
};

static bool near(const PressureWindow &w, float bar, float within = 0.016f) { return fabsf(windowBar(w) - bar) < within; }
static int zeros(const std::vector<PressureWindow> &w, size_t from) {
  int n = 0;
  for (size_t i = from; i < w.size(); i++) n += w[i].sum == 0;
  return n;
}
static bool allZero(const std::vector<PressureWindow> &w, size_t from) { return zeros(w, from) == (int)(w.size() - from); }
static bool countsGiven(const std::vector<PressureWindow> &w) {
  for (const PressureWindow &one : w) if (one.count != PRESSURE_WINDOW_SAMPLES) return false;
  return true;
}

// One window every 20 ms, good from the second one on (the rail is read in the first), the rail twice a second
static void normal() {
  for (const Chip &chip : CHIPS) for (float volts : {4.6f, 5.0f, 5.4f}) for (float bar : {0.0f, 9.0f, 12.0f}) {
    Bench b(chip);
    b.adc.volts = volts; b.adc.bar = bar;
    b.runWindows(200);
    CHECK(b.adc.windows.size() == 200 && countsGiven(b.adc.windows));
    CHECK(b.adc.windows[0].sum == 0 && zeros(b.adc.windows, 1) == 0);
    for (size_t i = 1; i < 200; i++) CHECK(near(b.adc.windows[i], bar));
    if (chip.noise > 1) CHECK(b.adc.toRail >= 8 && b.adc.toRail <= 10);
    CHECK(b.adc.toRail <= 20);                          // (a quiet chip repeats its values at rest: one more excursion every 200 ms)
    CHECK(b.longest < 1200);                            // what is left of a slot of 2.5 ms begun LATE_MAX_US late: the other thing (0.3 ms)
  }
  for (const Chip &chip : CHIPS) {                      // a minute: nothing is taken for a fault
    Bench b(chip, 7);
    b.runWindows(3000);
    CHECK(zeros(b.adc.windows, 1) == 0);
  }
}

// What is left of a ripple of 1 bar, in the windows with an excursion too, whatever its phase. It does not cancel as well as with conversions started by the
// slots: the age of a value slides by up to one conversion.
struct Left { float worst, rms; };
static Left rippleLeft(const Chip &chip, int harmonic) {
  Left left = {0, 0};
  int n = 0;
  for (int p = 0; p < 16; p++) {
    Bench b(chip, p + 1);
    b.adc.chip.noise = 0;
    b.adc.ripple = 1; b.adc.harmonic = harmonic; b.adc.phase = p * PI_F / 8;
    b.runWindows(120);
    CHECK(zeros(b.adc.windows, 1) == 0);
    for (size_t i = 2; i < b.adc.windows.size(); i++, n++) {
      const float off = fabsf(windowBar(b.adc.windows[i]) - 5);
      left.worst = fmaxf(left.worst, off);
      left.rms += off * off;
    }
  }
  left.rms = sqrtf(left.rms / n);
  return left;
}
static void ripple() {
  for (const Chip &chip : CHIPS) {
    printf("ripple left, %-13s:", chip.name);
    for (int harmonic = 1; harmonic <= 3; harmonic++) {
      const Left left = rippleLeft(chip, harmonic);
      printf("  %d Hz %.0f %% at worst, %.1f %% rms", 50 * harmonic, 100 * left.worst, 100 * left.rms);
      // (150 Hz and a genuine chip at the fast end of its clock: the two beat)
      CHECK(left.worst < (chip.slow ? 0.16f : harmonic == 3 ? 0.30f : 0.25f));
      CHECK(left.rms < (chip.slow ? 0.055f : harmonic == 3 ? 0.14f : 0.06f));
    }
    printf("\n");
  }
  for (const Chip &chip : CHIPS) CHECK(chip.slow || rippleLeft(chip, 8).worst > 0.3f);   // 400 Hz is not cancelled: the known limit
}

// A ramp: what an excursion costs, against the windows without one
static void ramp() {
  for (const Chip &chip : CHIPS) for (float rise : {5.0f, 20.0f}) {
    Bench b(chip);
    b.adc.bar = 0; b.adc.rise = rise;
    b.runWindows(28);
    float least = 1e9f, most = -1e9f;
    for (size_t i = 2; i < b.adc.windows.size(); i++) {
      const float behind = rise * (float)((i * 8 + 1 + 3.5) * 2500) / 1e6f - windowBar(b.adc.windows[i]);
      least = fminf(least, behind); most = fmaxf(most, behind);
    }
    CHECK(zeros(b.adc.windows, 1) == 0);
    CHECK(most - least < 0.006f + rise * 0.002f);       // the age of the values slides by 1.3 ms at most
    CHECK(most / rise < 0.005f && least > 0);           // behind by less than 5 ms
  }
}

// ---------- The detections: how long, from any moment on, until PressureSensor knows ----------
enum Trouble { FROZEN, STUCK, RESTARTED, SILENT, OVER, OVER_RANGE };
struct Range { double least, most; };

// until known(sensor), in ms; -1: not in 1 s. shown: the highest error of a window taken as good meanwhile
template <class Known>
static double timeTo(Bench &b, double from, Known known) {
  PressureSensor p;
  for (size_t i = 0;;) {
    for (; i < b.adc.windows.size(); i++) {
      p.addWindow(windowRatio(b.adc.windows[i]), 0.020f);
      if (b.adc.at[i] < from) {
        CHECK(!p.faulty() && !p.overLimit() && !p.saturated());
      } else if (known(p)) {
        return (b.adc.at[i] - from) / 1000;
      }
    }
    if (b.adc.now > from + 1e6) return -1;
    b.run(1);
  }
}

#ifndef MOMENTS
#define MOMENTS 300   // for each chip and each trouble (5000 were tried once, with -DMOMENTS=5000: the limits below hold)
#endif

template <class Known>
static Range detect(const Chip &chip, Trouble what, Known known) {
  Range range = {1e9, -1};
  for (int k = 0; k < MOMENTS; k++) {
    Bench b(chip, k + 1);
    Dice dice(k + 1000);
    const double from = 300000 + dice.upTo(600000);
    b.adc.bar = 9;
    if (what == FROZEN) b.adc.frozenAt = from;
    if (what == STUCK) b.adc.stuckAt = from;
    if (what == OVER || what == OVER_RANGE) { b.adc.stepAt = from; b.adc.stepTo = what == OVER ? 12.3f : 13.4f; }
    while (b.adc.now < from) b.run(1);
    b.adc.silent = what == SILENT;
    const double ms = timeTo(b, from, known);
    CHECK(ms >= 0);
    range.least = fmin(range.least, ms); range.most = fmax(range.most, ms);
  }
  return range;
}

static void detections() {
  // (a chip that freezes, or whose input sticks, on the rail reads as a pressure over the range: the pump stops by the overpressure)
  const auto fault = [](const PressureSensor &p) { return p.faulty() || p.saturated(); };
  for (const Chip &chip : CHIPS) {
    const Range over = detect(chip, OVER, [](const PressureSensor &p) { return p.overLimit(); });
    const Range range = detect(chip, OVER_RANGE, [](const PressureSensor &p) { return p.overLimit() || p.saturated(); });
    const Range frozen = detect(chip, FROZEN, fault);
    const Range stuck = detect(chip, STUCK, fault);
    const Range silent = detect(chip, SILENT, fault);
    printf("%-13s: overpressure %.0f to %.0f ms, over the range %.0f to %.0f, frozen %.0f to %.0f, input stuck %.0f to %.0f, silent %.0f to %.0f\n", chip.name,
           over.least, over.most, range.least, range.most, frozen.least, frozen.most, stuck.least, stuck.most, silent.least, silent.most);
    CHECK(over.most <= 142 && range.most <= 142);       // as with conversions started by the slots (100 to 139 ms, without the capacitor of the input)
    CHECK(frozen.most <= (chip.noise > 1 ? 160 : 320));
    CHECK(stuck.most <= 650);
    CHECK(silent.most <= 125);
  }
}

// It restarts: no fault, one window lost at most, and none that is wrong
static void restarted() {
  for (const Chip &chip : CHIPS) {
    int most = 0;
    for (int k = 0; k < MOMENTS; k++) {
      Bench b(chip, k + 1);
      Dice dice(k + 1000);
      b.adc.bar = 9;
      b.adc.restartAt = 300000 + dice.upTo(600000);
      b.runWindows(60);
      const int lost = zeros(b.adc.windows, 1);
      most = lost > most ? lost : most;
      for (size_t i = 1; i < 60; i++) CHECK(b.adc.windows[i].sum == 0 || near(b.adc.windows[i], 9));
      CHECK(b.adc.config != 0x8583 && near(b.adc.windows[59], 9));
    }
    printf("%-13s: restarted, %d window(s) lost at most\n", chip.name, most);
    CHECK(most <= 1);
  }
}

// The transducer unplugged: its input falls to 0. And a chip a little slower than every measure: nothing of the rail passes for a pressure.
static void unpluggedAndSlow() {
  for (const Chip &chip : CHIPS) for (int moment = 0; moment < 40; moment++) {
    Bench b(chip, moment + 1);
    b.run(8 * 30 + moment);
    b.adc.bar = -1.5f;                                  // 0 V
    PressureSensor p;
    b.runWindows(7);
    for (const PressureWindow &w : b.adc.windows) p.addWindow(windowRatio(w), 0.020f);
    CHECK(p.faulty() && p.lost());
    b.adc.bar = 3;
    b.runWindows(4);
    CHECK(near(b.adc.windows.back(), 3));
  }
  for (double conversion = 1300; conversion <= 2000; conversion += 50) {
    const Chip slower = {"slower", conversion, true, 6};
    Bench b(slower);
    b.runWindows(500);
    for (size_t i = 1; i < 500; i++) CHECK(b.adc.windows[i].sum == 0 || near(b.adc.windows[i], 5));
    if (conversion <= 1600) CHECK(zeros(b.adc.windows, 1) == 0);
    CHECK(zeros(b.adc.windows, 1) <= 20);               // one per excursion, the pressure is never a fault
  }
}

static void adcSilent() {
  for (const Chip &chip : CHIPS) {
    Bench never(chip);                                  // from the start
    never.adc.silent = true;
    never.runWindows(10);
    CHECK(never.adc.windows.size() == 10 && allZero(never.adc.windows, 0));
    never.adc.silent = false;
    never.runWindows(10);
    CHECK(zeros(never.adc.windows, 12) == 0);

    for (int place = 0; place < 8 * 26; place++) for (int length : {80, 800}) {   // at every place, an excursion too; 800: 2 s, the rail is too old
      Bench b(chip);
      b.run(8 * 10 + place);
      b.adc.silent = true;
      b.run(length);
      const size_t from = b.adc.windows.size();
      CHECK(allZero(std::vector<PressureWindow>(b.adc.windows.end() - 8, b.adc.windows.end()), 0));
      b.adc.silent = false;
      b.runWindows(10);
      CHECK(zeros(b.adc.windows, from + 3) == 0);
      for (size_t i = from; i < b.adc.windows.size(); i++) CHECK(b.adc.windows[i].sum == 0 || near(b.adc.windows[i], 5));
    }
  }
}

// One transaction fails, each of them in its turn, over more than two excursions: one window lost at most, and none that is wrong
static void oneFails() {
  for (const Chip &chip : CHIPS) for (int which = 0; which < 560; which++) {
    Bench b(chip);
    b.adc.failing = which;
    b.runWindows(70);
    CHECK(zeros(b.adc.windows, which < 8 ? 3 : 1) <= 1);
    for (size_t i = 1; i < 70; i++) CHECK(b.adc.windows[i].sum == 0 || near(b.adc.windows[i], 5));
  }
}

// The rail out of its range, seen at its next reading (in 500 ms), then read in each window until it is good
static void badRail() {
  for (const Chip &chip : CHIPS) for (float volts : {4.3f, 5.7f, 0.0f}) {
    Bench b(chip);
    b.adc.bar = 2;
    b.runWindows(10);
    b.adc.volts = volts;
    b.runWindows(40);
    CHECK(allZero(b.adc.windows, 38));
    b.adc.volts = 5;
    b.runWindows(5);
    CHECK(near(b.adc.windows[53], 2) && near(b.adc.windows[54], 2));
  }
}

// The rail moves: followed in 2 s. And its ripple: always read at the same place, so it does not cancel out, 1 % of it is 0.1 bar at 9 bar at worst
static void railMoves() {
  for (const Chip &chip : CHIPS) {
    Bench b(chip);
    b.adc.bar = 9;
    b.runWindows(50);
    b.adc.volts = 4.9f;
    b.runWindows(110);
    CHECK(near(b.adc.windows[159], 9));
    for (const PressureWindow &w : b.adc.windows) CHECK(w.sum == 0 || near(w, 9, 0.30f));
  }
}

// PressureWindows alone: a rail that cannot be read any more is not trusted for ever, whatever is tried
static void railMissed() {
  for (const bool tried : {false, true}) {
    Windows w;
    PressureWindow out;
    int count = 0, good = 0;
    w.addRail(true, 21845);
    for (int i = 0; i < 8 * 100; i++) {
      if (tried && i % 8 == 4 && w.railDue()) w.addRail(false, 0);
      if (w.add(true, 10000, out)) { count++; good += out.sum != 0; }
    }
    CHECK(count == 100 && !w.railGood());
    CHECK(good == (tried ? Windows::RAIL_PERIOD_WINDOWS + Windows::RAIL_MISSED_MAX - 1 : Windows::RAIL_OLD_WINDOWS));
  }
}

// PressureWindows alone: what replaces the readings that are lost
static void replaced() {
  const auto window = [](Windows &w, int from, unsigned lost) {   // 8 readings that rise by 10 each; those of the mask are lost
    PressureWindow out = {};
    for (int i = 0; i < 8; i++) w.add(!(lost >> i & 1), (int16_t)(from + 10 * i), out);
    return out.sum;
  };
  for (unsigned lost = 0; lost < 256; lost++) {
    int n = 0;
    for (int i = 0; i < 8; i++) n += lost >> i & 1;
    Windows w, whole;
    w.addRail(true, 21845); whole.addRail(true, 21845);
    window(w, 10000, 0); window(whole, 10000, 0);
    const long is = window(w, 10080, lost), expected = window(whole, 10080, 0);
    CHECK(n > 8 - Windows::READINGS_MIN ? is == 0 : labs(is - expected) <= 2);   // the rise is added
    // the same places again: nothing replaces them twice, they are left out
    const long again = window(w, 10160, lost), whole3 = window(whole, 10160, 0);
    CHECK(n > 8 - Windows::READINGS_MIN ? again == 0 : labs(again - whole3) < 32768L * 10 / 100);
  }
}

// Late slots, and slots missed: the grid and the windows hold
static void lateSlots() {
  for (const Chip &chip : CHIPS) for (int place = 0; place < 8 * 26; place++) for (double late : {500.0, 950.0, 1100.0, 2400.0, 5100.0}) {
    Bench b(chip);
    b.run(8 * 10 + place);
    b.run(1, late);
    b.runWindows(6);
    b.run(8 - place % 8);
    CHECK(b.adc.windows.size() == (size_t)(10 + place / 8 + 7));
    CHECK(zeros(b.adc.windows, 1) <= (late > 1000 ? 1 : 0));
    for (size_t i = 1; i < b.adc.windows.size(); i++) CHECK(b.adc.windows[i].sum == 0 || near(b.adc.windows[i], 5));
  }
}

// The task away: the windows of that time come at its return, not trusted (40 slots at most)
static void away() {
  for (const Chip &chip : CHIPS) {
    Bench b(chip);
    b.runWindows(4);
    b.away(16);
    b.runWindows(1);
    CHECK(b.adc.windows.size() == 7);
    CHECK(b.adc.windows[4].sum == 0 && b.adc.windows[5].sum == 0 && near(b.adc.windows[6], 5));
    b.away(400);                                        // the 1 s of a call of the driver that does not come back
    b.runWindows(1);
    CHECK(b.adc.windows.size() == 7 + 5 + 1);
    CHECK(allZero(std::vector<PressureWindow>(b.adc.windows.begin() + 7, b.adc.windows.begin() + 12), 0));
  }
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
  for (const Chip &chip : CHIPS) {
    Bench b(chip);
    PressureSensor p;
    size_t taken = 0;
    auto feed = [&](int windows) {
      b.runWindows(windows);
      for (; taken < b.adc.windows.size(); taken++) p.addWindow(windowRatio(b.adc.windows[taken]), 0.020f);
    };
    feed(1); CHECK(p.bar() == 0 && !p.faulty() && !p.neverGood());
    feed(1); CHECK(!p.faulty() && fabsf(p.bar() - 5) < 0.02f);   // 40 ms after the start: long before a fault
    feed(28);
    CHECK(!p.faulty() && fabsf(p.bar() - 5) < 0.02f);
    b.adc.silent = true;
    feed(4); CHECK(!p.faulty());                        // (the window begun counts among the good ones or not: 5 or 6)
    feed(2); CHECK(p.faulty() && p.lost() && p.bar() == 0 && !p.overLimit() && !p.saturated());
    b.adc.silent = false;
    feed(3); CHECK(!p.faulty() && fabsf(p.bar() - 5) < 0.02f);
    b.adc.bar = 12.3f;
    feed(4); CHECK(!p.overLimit());
    feed(2); CHECK(p.overLimit());                      // the same 100 ms as on the R4

    PressureSensor q;                                   // the signal shorted to the 5 V: over the range, not over the limit
    Bench s(chip);
    s.adc.bar = 13.4f;
    s.runWindows(7);
    for (const PressureWindow &w : s.adc.windows) q.addWindow(windowRatio(w), 0.020f);
    CHECK(q.saturated() && q.faulty() && !q.overLimit());
  }
}

int main() {
  normal();
  ripple();
  ramp();
  detections();
  restarted();
  unpluggedAndSlow();
  adcSilent();
  oneFails();
  badRail();
  railMoves();
  railMissed();
  replaced();
  lateSlots();
  away();
  silence();
  sensor();
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails != 0;
}
