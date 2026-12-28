// The ESP32-S3 (hw/platform/xiao_s3/EchoMeter.h): the ultrasonic sensor in its Trig / Echo mode, with drivers/WaterLevel.cpp above it as in the
// machine: a sensor that is not there stays absent, whatever its input picks up, and never gives a level.
#define BOARD_XIAO_S3
#include "src/hw/drivers/WaterLevel.cpp"
#include "src/hw/platform/xiao_s3/EchoMeter.h"
#include "TestSupport.h"

static const int16_t FULL = 50, EMPTY = 250;

// What is on the input
enum Input { NOTHING, SENSOR, SENSOR_WITHOUT_ECHO, HUM_50_HZ, SPIKES, HELD_HIGH };
static Input input;
static uint32_t distanceMm, pings;
static EchoMeter *meter;

static uint32_t echoOf(uint32_t mm) { return (mm * 2000 + SOUND_M_S / 2) / SOUND_M_S; }

static void pulse(int64_t at, uint32_t us) {
  meter->edge(true, at);
  meter->edge(false, at + us);
}

// As DistanceXiao.cpp; what the input does until the next call is made at once
bool platformDistanceAsk() {
  const bool trig = meter->ask(input == HELD_HIGH);
  if (trig) {
    pings++;
    const int64_t us = (int64_t)t * 1000 + 500;
    switch (input) {
      case SENSOR: pulse(us, echoOf(distanceMm)); break;
      case SENSOR_WITHOUT_ECHO: pulse(us, 38000); break;
      case HUM_50_HZ: for (int i = 0; i < 10; i++) { pulse(us + i * 20000, 10000); } break;
      case SPIKES: pulse(us, 12); break;
      default: break;
    }
  }
  return meter->proven();
}
bool platformDistanceTake(uint32_t &mm) { return meter->distance(mm); }

struct Tank {
  EchoMeter echo;
  WaterLevel level;
  Tank() { meter = &echo; pings = 0; t += 100000; }
  void run(uint32_t ms) { for (const uint32_t end = t + ms; t < end; t += 10) { level.update(t); } }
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

static void absent() {
  const Input INPUTS[] = {NOTHING, SENSOR_WITHOUT_ECHO, HUM_50_HZ, SPIKES, HELD_HIGH};
  for (Input i : INPUTS) {
    Tank tank;
    input = i;
    tank.run(60000);
    CHECK(!tank.level.present() && tank.percent() == -1);
    CHECK(pings == (i == HELD_HIGH ? 0u : (uint32_t)WATER_LEVEL_DETECT_TRIES));   // asked at the start only
  }
}

static void present() {
  Tank tank;
  input = SENSOR;
  distanceMm = 150;
  tank.run(WATER_LEVEL_PERIOD_MS + 10);        // the first echo is seen by the second measurement
  CHECK(tank.level.present() && tank.percent() == -1);
  tank.run(5 * WATER_LEVEL_PERIOD_MS);
  CHECK(tank.level.distanceMm() == 150 && tank.percent() == 50);

  // unplugged: no level (-1 refuses nothing), and never 0 %; then it comes back
  const Input LOST[] = {NOTHING, HUM_50_HZ, SPIKES, HELD_HIGH, SENSOR_WITHOUT_ECHO};
  for (Input i : LOST) {
    input = i;
    for (int n = 0; n < 100; n++) { tank.run(100); CHECK(tank.percent() != 0); }
    CHECK(tank.level.present() && tank.percent() == -1);
    input = SENSOR;
    tank.run(6 * WATER_LEVEL_PERIOD_MS);
    CHECK(tank.percent() == 50);
  }

  distanceMm = 260;
  tank.run(6 * WATER_LEVEL_PERIOD_MS);
  CHECK(tank.percent() == 0);                  // really empty
}

// The first measurement alone fails: the second one is enough
static void lateEcho() {
  Tank tank;
  input = NOTHING;
  tank.run(10);
  input = SENSOR;
  distanceMm = 100;
  tank.run(2 * WATER_LEVEL_PERIOD_MS + 10);
  CHECK(tank.level.present());
}

int main() {
  onePulse();
  notAPulse();
  absent();
  present();
  lateEcho();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
