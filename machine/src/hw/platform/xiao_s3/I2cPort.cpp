// I2cPort.cpp: see I2cPort.h

#include "I2cPort.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/i2c.h>
#include <esp32-hal-i2c.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <soc/i2c_struct.h>
#include "../../../common/config/Config.h"
#include "BusWatch.h"

static const uint8_t PORT = 0;
static const gpio_num_t SDA_GPIO = (gpio_num_t)PIN_I2C_SDA;
static const gpio_num_t SCL_GPIO = (gpio_num_t)PIN_I2C_SCL;
static const uint32_t CLOCK_HZ = 100000;
static const uint32_t DRIVER_TIMEOUT_MS = 5;       // (not kept under 1 s: see I2cPort.h)
static const int SCL_TIMEOUT_EXPONENT = 17;        // 2^17 periods of the 40 MHz crystal = 3.3 ms
static const uint32_t HALF_US = 5;                 // half a clock period of the recovery, made by hand
static const uint32_t RETRY_MS = 100;              // between two recoveries, or two openings: a line held for good is not worth more

static bool opened = false;
static uint32_t triedAt = 0;
static bool tried = false;
static std::atomic<uint16_t> recoveries{0};   // (by the task and by the loop)
static BusWatch watch;

static bool isHigh(gpio_num_t pin) { return gpio_get_level(pin) != 0; }

static bool retryDue() {
  const uint32_t now = millis();
  if (tried && (uint32_t)(now - triedAt) < RETRY_MS) {
    return false;
  }
  tried = true;
  triedAt = now;
  return true;
}

// The pin taken from the peripheral, or not given to it yet: open drain, released
static void takeByHand(gpio_num_t pin) {
  gpio_set_level(pin, 1);
  gpio_set_direction(pin, GPIO_MODE_INPUT_OUTPUT_OD);
  esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
}

static void drive(gpio_num_t pin, uint32_t level) {
  gpio_set_level(pin, level);
  delayMicroseconds(HALF_US);
}

// A module holds SDA (a clock lost in the middle of a byte): 9 clocks, then a stop. About 0.1 ms.
static void freeBus() {
  recoveries++;
  takeByHand(SDA_GPIO);
  takeByHand(SCL_GPIO);
  for (uint8_t i = 0; i < 9; i++) {
    drive(SCL_GPIO, 0);
    drive(SCL_GPIO, 1);
  }
  drive(SCL_GPIO, 0);
  drive(SDA_GPIO, 0);
  drive(SCL_GPIO, 1);
  drive(SDA_GPIO, 1);
}

// The pins to the peripheral, WITHOUT the internal pull-ups that the core turns on: the modules have their own supply, which these would feed when
// it is off. The real ones are on the board (4.7 k).
static void givePins() { i2c_set_pin((i2c_port_t)PORT, SDA_GPIO, SCL_GPIO, false, false, I2C_MODE_MASTER); }

void i2cPortOpen() {
  triedAt = millis();
  tried = true;

  gpio_reset_pin(SDA_GPIO);
  gpio_reset_pin(SCL_GPIO);
  takeByHand(SDA_GPIO);
  takeByHand(SCL_GPIO);
  gpio_pullup_dis(SDA_GPIO);
  gpio_pullup_dis(SCL_GPIO);
  delayMicroseconds(HALF_US);
  if (!isHigh(SDA_GPIO) && isHigh(SCL_GPIO)) {
    freeBus();   // the ESP32 restarted in the middle of a read
  }

  // Never called again once it has succeeded: i2cInit() of this core keeps its lock for good on a bus already open
  opened = i2cInit(PORT, PIN_I2C_SDA, PIN_I2C_SCL, CLOCK_HZ) == ESP_OK;
  if (opened) {
    i2c_set_timeout((i2c_port_t)PORT, SCL_TIMEOUT_EXPONENT);
    givePins();
  }
}

// Before each transaction: the time limit on SCL is on. After any timeout, and after a sleep ended by the loop, the driver resets the peripheral and gives it
// back the value of the limit but not the bit that turns it on (i2c_hw_fsm_reset(), ESP-IDF 4.4.7), which is 0 after a reset: without this line, the first timeout would be
// the last. (i2c_set_timeout() does not write it either; the driver makes the peripheral take it at each start.)
static void begins() {
  I2C0.to.time_out_en = 1;
  watch.begins();
}

// False if a line stays at 0 (a module that holds it, or no 3.3 V on the pull-ups): nothing is sent then
static bool busIsFree() {
  if (!opened) {
    if (retryDue()) {
      i2cPortOpen();
    }
    return false;
  }
  if (isHigh(SDA_GPIO) && isHigh(SCL_GPIO)) {
    return true;
  }
  delayMicroseconds(HALF_US);   // the end of the last stop, on a slow line
  if (isHigh(SDA_GPIO) && isHigh(SCL_GPIO)) {
    return true;
  }
  if (isHigh(SCL_GPIO) && retryDue()) {   // (SCL held at 0: no clock can be given)
    freeBus();
    givePins();
  }
  return isHigh(SDA_GPIO) && isHigh(SCL_GPIO);
}

bool i2cPortWrite(uint8_t address, const uint8_t *data, uint8_t length) {
  if (!busIsFree()) {
    return false;
  }
  begins();
  const bool ok = i2cWrite(PORT, address, data, length, DRIVER_TIMEOUT_MS) == ESP_OK;
  watch.ends();
  return ok;
}

bool i2cPortRead(uint8_t address, uint8_t *data, uint8_t length) {
  if (!busIsFree()) {
    return false;
  }
  size_t count = 0;
  begins();
  const bool ok = i2cRead(PORT, address, data, length, DRIVER_TIMEOUT_MS, &count) == ESP_OK;
  watch.ends();
  return ok && count == length;
}

bool i2cPortReadRegister(uint8_t address, uint8_t reg, uint8_t *data, uint8_t length) {
  if (!busIsFree()) {
    return false;
  }
  size_t count = 0;
  begins();
  const bool ok = i2cWriteReadNonStop(PORT, address, &reg, 1, data, length, DRIVER_TIMEOUT_MS, &count) == ESP_OK;
  watch.ends();
  return ok && count == length;
}

bool i2cPortStuck(uint32_t now) {
  const bool stuck = watch.stuck(now);
  if (stuck) {
    recoveries++;
  }
  return stuck;
}

uint16_t i2cPortRecoveries() { return recoveries.load(); }
