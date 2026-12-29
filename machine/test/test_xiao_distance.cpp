// The ESP32-S3, the ultrasonic sensor of the tank: which of its two modes is there (DistanceSearch.h), and its Trig / Echo mode. The sources of the
// firmware, over a false input (stubs/FakeEspGpio.h) and the false I2C sensor of ArduinoStubs.cpp, with drivers/WaterLevel.cpp above them as in the
// machine. A sensor that is not there stays absent, whatever the input picks up, and never gives a level.
#include <deque>   // (before Arduino.h, whose min and max are macros)
#define BOARD_XIAO_S3
#include "src/hw/drivers/WaterLevel.cpp"
#include "src/hw/platform/xiao_s3/DistanceTrigEchoXiao.cpp"
#include "src/hw/platform/xiao_s3/DistanceSensorXiao.cpp"
#include "src/hw/platform/xiao_s3/BusRequest.h"
#include "src/hw/platform/xiao_s3/BusSchedule.h"
#include "TestSupport.h"

static const int16_t FULL = 50, EMPTY = 250;

// What is on the input Echo (J11). The sensor in I2C (J10) is stubWaterSensor.
enum Input { NOTHING, SENSOR, SENSOR_WITHOUT_ECHO, HUM_50_HZ, SPIKES, HELD_HIGH };
static Input input;
static uint32_t distanceMm, pings;
static uint32_t riseUs = 20000;   // from the pulse on Trig to the rise of Echo (RCWL-9610 datasheet V3.0)

struct Edge { int64_t us; bool high; };
static std::deque<Edge> coming;

static uint32_t echoOf(uint32_t mm) { return (mm * 2000 + SOUND_M_S / 2) / SOUND_M_S; }

static void pulse(int64_t at, uint32_t us) {
  coming.push_back({at, true});
  coming.push_back({at + us, false});
}

// The other end of Trig: a pulse of 10 us or less is not seen by the sensor
static void onTrig(uint8_t pin, uint8_t level) {
  static int64_t roseAt = 0;
  CHECK(pin == PIN_LEVEL_TRIG);
  if (level == HIGH) {
    roseAt = fakeUs;
    return;
  }
  if (roseAt == 0) {
    return;   // the pin is set up
  }
  CHECK(fakeUs - roseAt > 10 && fakeUs - roseAt <= 20);
  roseAt = 0;
  pings++;
  const int64_t us = fakeUs + riseUs;
  switch (input) {
    case SENSOR: pulse(us, echoOf(distanceMm)); break;
    case SENSOR_WITHOUT_ECHO: pulse(us, 38000); break;
    case HUM_50_HZ: for (int i = 0; i < 8; i++) { pulse(us + i * 20000, 10000); } break;
    case SPIKES: pulse(us, 12); break;
    default: break;
  }
}

struct Tank {
  WaterLevel level;

  Tank() {
    sensor = DistanceSearch<DistanceI2c, DistanceTrigEcho>();
    stubWaterSensor = StubWaterSensor();
    input = NOTHING;
    meter = EchoMeter();
    begun = false;
    coming.clear();
    fakeLevel = false;
    pings = 0;
    fakeUs += 100000000;
    stubDigitalHook = onTrig;
  }

  // A pass every 10 ms, and the edges at their own time between two passes
  void run(uint32_t ms) {
    for (const int64_t end = fakeUs + ms * 1000LL; fakeUs < end;) {
      if (input == HELD_HIGH && !fakeLevel) { fakeEdge(PIN_LEVEL_ECHO, true); }
      if (input != HELD_HIGH && fakeLevel && coming.empty()) { fakeEdge(PIN_LEVEL_ECHO, false); }
      t = fakeUs / 1000;
      const unsigned interruptsBefore = fakeInterrupts, transactionsBefore = stubWaterSensor.transactions, pingsBefore = pings;
      level.update(t);
      CHECK(fakeInterrupts == interruptsBefore);   // nothing comes while the pulse is sent
      CHECK((stubWaterSensor.transactions - transactionsBefore) + (pings - pingsBefore) <= 1);   // one thing per pass, on one transport

      const int64_t next = fakeUs + 10000;
      while (!coming.empty() && coming.front().us <= next) {
        fakeUs = coming.front().us;
        fakeEdge(PIN_LEVEL_ECHO, coming.front().high);
        coming.pop_front();
      }
      fakeUs = next;
    }
  }

  void measurements(uint32_t count) { run(count * WATER_LEVEL_PERIOD_MS); }

  bool says(const char *mode) {
    char line[140];
    level.takeStatus(line, sizeof(line));
    return strstr(line, mode) != nullptr;
  }

  int8_t percent() { return level.percent(FULL, EMPTY); }
};

static void onePulse() {
  EchoMeter echo;
  uint32_t mm = 7;
  CHECK(!echo.distance(mm) && !echo.proven());          // nothing asked
  CHECK(echo.ask(false) && !echo.distance(mm));         // no echo yet
  CHECK(!echo.edge(true, 1000) && !echo.distance(mm));  // the echo is still running
  CHECK(!echo.edge(false, 1000 + 1000) && echo.distance(mm) && mm == 172);   // 171.5
  CHECK(!echo.proven());                                // the next measurement looks at it
  CHECK(echo.ask(false) && echo.proven() && !echo.distance(mm));             // the old distance is not given again

  // both sides of the two limits
  const struct { uint32_t us; bool good; } CASES[] = {{ECHO_MIN_US - 1, false}, {ECHO_MIN_US, true}, {ECHO_MAX_US, true}, {ECHO_MAX_US + 1, false}};
  for (const auto &c : CASES) {
    echo.ask(false);
    echo.edge(true, 1LL << 40);
    echo.edge(false, (1LL << 40) + c.us);
    CHECK(echo.distance(mm) == c.good);
  }
}

static void notAPulse() {
  EchoMeter echo;
  uint32_t mm;
  echo.ask(false);
  CHECK(echo.edge(false, 100) && echo.edge(true, 200) && echo.edge(false, 1200) && !echo.distance(mm));   // the rise was missed
  echo.ask(false);
  CHECK(!echo.edge(true, 100) && echo.edge(true, 200) && !echo.distance(mm));                             // the fall was missed
  echo.ask(false);
  CHECK(!echo.edge(true, 100) && !echo.edge(false, 1100) && echo.distance(mm));
  CHECK(echo.edge(true, 5000) && !echo.distance(mm));                                                     // a good pulse, then another
  for (int i = 0; i < 1000; i++) { CHECK(echo.edge(i & 1, 6000 + i)); }                                    // (the count does not turn)
  CHECK(!echo.distance(mm));
  CHECK(!echo.ask(true) && !echo.proven() && !echo.distance(mm));                                         // Echo is high: no Trig
}

// No sensor on either connector: the two are tried in turn for ever, and that is all it costs
static void absent() {
  const Input INPUTS[] = {NOTHING, SENSOR_WITHOUT_ECHO, HUM_50_HZ, SPIKES, HELD_HIGH};
  for (Input i : INPUTS) {
    Tank tank;
    input = i;
    const unsigned interruptsBefore = fakeInterrupts;
    tank.measurements(30);
    CHECK(!tank.level.present() && tank.percent() == -1 && tank.says("sensor 0") && tank.says("searching"));
    CHECK(stubWaterSensor.transactions == 15);              // an order each, never a read
    CHECK(pings == (i == HELD_HIGH ? 0u : 15u));
    CHECK(fakeInterrupts - interruptsBefore <= 3 * 15 + 1);   // a line that never stops is not listened to
  }
}

static void byTrigEcho() {
  Tank tank;
  input = SENSOR;
  distanceMm = 150;
  tank.measurements(3);
  CHECK(!tank.level.present());
  tank.run(WATER_LEVEL_MEASURE_MS + 10);       // I2C, Trig, I2C, Trig: the first echo is seen by the second pulse
  CHECK(tank.level.present() && tank.percent() == -1 && tank.says("by Trig / Echo"));
  tank.measurements(4);
  CHECK(tank.level.distanceMm() == 150 && tank.percent() == 50);
  CHECK(stubWaterSensor.transactions == 2);    // the bus is left alone from then on

  // no more echo: no level (-1 refuses nothing), and never 0 %; then it comes back
  const Input LOST[] = {NOTHING, HUM_50_HZ, SPIKES, HELD_HIGH, SENSOR_WITHOUT_ECHO};
  for (Input i : LOST) {
    input = i;
    for (int n = 0; n < 100; n++) { tank.run(100); CHECK(tank.percent() != 0); }
    CHECK(tank.level.present() && tank.percent() == -1 && tank.says("by Trig / Echo"));
    input = SENSOR;
    tank.measurements(6);
    CHECK(tank.percent() == 50);
  }

  distanceMm = 260;
  tank.measurements(6);
  CHECK(tank.percent() == 0);                  // really empty
  CHECK(stubWaterSensor.transactions == 2);
}

static void byI2c() {
  Tank tank;
  stubWaterSensor.present = true;
  tank.run(10);
  CHECK(tank.level.present());                 // the first order is acknowledged
  tank.run(WATER_LEVEL_MEASURE_MS);
  CHECK(tank.says("by I2C"));
  tank.measurements(5);
  CHECK(tank.level.distanceMm() == 150 && tank.percent() == 50);
  CHECK(pings == 0);

  // a tank out of range is an answer: neither a level nor a reason to look elsewhere
  stubWaterSensor.micrometres = 0;
  tank.measurements(3 * sensor.SILENT_MAX);
  CHECK(tank.percent() == -1 && tank.says("by I2C") && pings == 0);
}

// Plugged after the start, on either connector; or there, and slow to answer
static void later() {
  Tank tank;
  tank.measurements(20);
  stubWaterSensor.present = true;
  tank.measurements(8);
  CHECK(tank.says("by I2C") && tank.percent() == 50);

  Tank other;
  other.measurements(21);
  input = SENSOR;
  distanceMm = 100;
  other.measurements(10);
  CHECK(other.says("by Trig / Echo") && other.percent() == 75);

  Tank slow;   // it misses the first order only
  slow.run(10);
  stubWaterSensor.present = true;
  slow.measurements(8);
  CHECK(slow.says("by I2C") && slow.percent() == 50);
}

// One failure, or nearly SILENT_MAX of them, changes nothing; a distance starts the count again
static void missed() {
  Tank tank;
  input = SENSOR;
  distanceMm = 150;
  tank.measurements(10);
  const unsigned transactions = stubWaterSensor.transactions;
  const uint32_t SILENCES[] = {1, 1, sensor.SILENT_MAX - 1, sensor.SILENT_MAX - 1};
  for (uint32_t silence : SILENCES) {
    input = NOTHING;
    tank.measurements(silence);
    CHECK(tank.says("by Trig / Echo"));
    input = SENSOR;
    tank.measurements(1);
  }
  CHECK(stubWaterSensor.transactions == transactions);

  // one more: the search starts again, and finds the same sensor again
  input = NOTHING;
  tank.measurements(sensor.SILENT_MAX);
  CHECK(tank.says("searching") && stubWaterSensor.transactions == transactions);
  tank.measurements(1);
  CHECK(stubWaterSensor.transactions == transactions + 1);   // the other one first
  input = SENSOR;
  tank.measurements(8);
  CHECK(tank.says("by Trig / Echo") && tank.percent() == 50);
}

// From one connector to the other, both ways, the machine left on
static void moved() {
  Tank tank;
  input = SENSOR;
  distanceMm = 100;
  tank.measurements(10);
  CHECK(tank.says("by Trig / Echo") && tank.percent() == 75);

  input = NOTHING;
  stubWaterSensor.present = true;
  tank.measurements(sensor.SILENT_MAX + 7);
  CHECK(tank.says("by I2C") && tank.percent() == 50);

  input = SENSOR;
  stubWaterSensor.present = false;
  tank.measurements(sensor.SILENT_MAX + 10);
  CHECK(tank.says("by Trig / Echo") && tank.percent() == 75);
}

// A distance is read from the transport that was asked, never from the other one: here both are plugged, and say different things
template <int N> struct Fake {
  static bool answers;
  static int asked, taken;
  static bool ask() { asked++; return answers; }
  static bool take(uint32_t &mm) { taken++; mm = N; return answers; }
};
template <int N> bool Fake<N>::answers = false;
template <int N> int Fake<N>::asked = 0;
template <int N> int Fake<N>::taken = 0;

static void neverTheOther() {
  typedef Fake<111> A;
  typedef Fake<222> B;
  DistanceSearch<A, B> search;
  uint32_t mm = 0;
  A::answers = B::answers = true;
  CHECK(search.ask() && A::asked == 1 && B::asked == 0);
  CHECK(search.take(mm) && mm == 111 && B::taken == 0 && search.mode() == search.FIRST);

  A::answers = false;
  for (int i = 0; i < search.SILENT_MAX; i++) { CHECK(!search.ask()); }
  CHECK(search.mode() == search.SEARCHING && B::asked == 0);
  CHECK(search.ask() && B::asked == 1);
  CHECK(search.take(mm) && mm == 222 && A::taken == 1 && search.mode() == search.SECOND);

  // distances left there while water ran are neither answers nor failures
  A::answers = true;
  for (int i = 0; i < 100; i++) { CHECK(search.ask()); }
  CHECK(search.mode() == search.SECOND && A::asked == 1 + search.SILENT_MAX);
}

// The task of the bus takes the transactions of the sensor as it takes those of the dimmer: one request, inside the time the schedule keeps for it
static void onTheBus() {
  const uint8_t order = 0x01;
  uint8_t bytes[3];
  BusRequest request;
  CHECK(request.post(I2C_ADDRESS_WATER_LEVEL, false, &order, 1) != 0);
  request.giveUp();
  CHECK(request.post(I2C_ADDRESS_WATER_LEVEL, true, bytes, sizeof(bytes)) != 0);

  const uint32_t readUs = ((1 + sizeof(bytes)) * 9 + 2) * 10;   // the address and the bytes, 9 bits each, the start and the stop, at 100 kHz
  CHECK(readUs < BusSchedule::REQUEST_US);

  const uint8_t OTHERS[] = {I2C_ADDRESS_ADC, I2C_ADDRESS_DIMMER, I2C_ADDRESS_EXPANDER};
  for (uint8_t other : OTHERS) { CHECK(other != I2C_ADDRESS_WATER_LEVEL); }
}

// When Echo rises after Trig does not count, only how long it stays high: at once (an HC-SR04), 20 ms after (RCWL-9610 datasheet V3.0), or so late that
// the measurement takes its 120 ms
static void riseAfterTrig() {
  const uint32_t RISES[] = {500, 20000, 93000};
  for (uint32_t rise : RISES) {
    riseUs = rise;
    Tank tank;
    input = SENSOR;
    distanceMm = 4400;
    tank.measurements(9);
    CHECK(tank.level.distanceMm() == 4400);
    distanceMm = 150;
    tank.measurements(6);
    CHECK(tank.level.distanceMm() == 150 && tank.percent() == 50);
  }
  riseUs = 20000;
}

int main() {
  onePulse();
  notAPulse();
  absent();
  byTrigEcho();
  byI2c();
  later();
  missed();
  moved();
  neverTheOther();
  onTheBus();
  riseAfterTrig();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
