// The ESP32-S3 with LEVEL_SENSOR_I2C: the ultrasonic sensor of the tank on the I2C bus, with drivers/WaterLevel.cpp above it. The protocol and the level are those
// of the R4 (test_water_level.cpp); here: the choice, an absent sensor, one that is lost and comes back, and the room its transactions take in a slot of the bus.
// The source of the Trig / Echo mode is NOT linked: that this program builds proves that its pins and its interrupt are left alone in this mode.
#define BOARD_XIAO_S3
#define LEVEL_SENSOR_I2C 1
#include "src/hw/drivers/WaterLevel.cpp"
#include "src/hw/platform/xiao_s3/BusRequest.h"
#include "src/hw/platform/xiao_s3/BusSchedule.h"
#include "TestSupport.h"

static_assert(std::is_same<DistanceTransport, DistanceI2c>::value, "the constant chooses the transport");

static const int16_t FULL = 50, EMPTY = 250;

static void run(WaterLevel &level, uint32_t ms) {
  for (const uint32_t end = t + ms; t < end; t += 10) {
    const unsigned before = stubWaterSensor.transactions;
    level.update(t);
    CHECK(stubWaterSensor.transactions - before <= 1);
  }
}

// Nothing acknowledges: three short transactions in all, then the bus is left to the others
static void absent() {
  stubWaterSensor = StubWaterSensor();
  t = 1000;
  WaterLevel level;
  run(level, 60000);
  CHECK(!level.present() && level.percent(FULL, EMPTY) == -1);
  CHECK(stubWaterSensor.transactions == WATER_LEVEL_DETECT_TRIES);
}

static void present() {
  stubWaterSensor = StubWaterSensor();
  stubWaterSensor.present = true;
  t = 1000;
  WaterLevel level;
  level.update(t);
  CHECK(level.present());   // from the first order: it is acknowledged
  run(level, 6 * WATER_LEVEL_PERIOD_MS);
  CHECK(level.distanceMm() == 150 && level.percent(FULL, EMPTY) == 50);

  stubWaterSensor.present = false;
  run(level, 5 * WATER_LEVEL_PERIOD_MS);
  CHECK(level.present() && level.percent(FULL, EMPTY) == -1);
  stubWaterSensor.present = true;
  run(level, 6 * WATER_LEVEL_PERIOD_MS);
  CHECK(level.percent(FULL, EMPTY) == 50);
  CHECK(pins[PIN_LEVEL_TRIG] == 0 && pins[PIN_LEVEL_ECHO] == 0);
}

// The task of the bus takes them as it takes those of the dimmer: one request, inside the time the schedule keeps for it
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

int main() {
  absent();
  present();
  onTheBus();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
