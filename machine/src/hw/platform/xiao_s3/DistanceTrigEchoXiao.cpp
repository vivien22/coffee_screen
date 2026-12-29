// DistanceTrigEchoXiao.cpp: see DistanceTrigEcho.h. NOT TRIED ON A BOARD YET.
//
// What "true" means for ask() here: an echo has been seen once. Before that it returns false, the measurement being made all the same,
// and its echo is looked at by the next call. drivers/WaterLevel.cpp asks WATER_LEVEL_DETECT_TRIES times (3) at the start: two measurements
// can prove the sensor, one good echo is enough. Without one the sensor is absent for the whole run: no level, which refuses nothing.
#include "../../../common/config/Config.h"
#include "../DistanceTrigEcho.h"
#include "EchoMeter.h"
#include <driver/gpio.h>
#include <esp_timer.h>
#include <soc/gpio_reg.h>
#include <soc/gpio_struct.h>

static const uint32_t TRIG_US = 20;       // the sensor wants MORE than 10 us (RCWL-9610 datasheet V3.0): 10 would be the limit itself
static const uint32_t TRIG_OVER_US = 2;   // the wires of Trig and Echo run side by side: the edge of Trig must be over before Echo is heard

static const uint32_t ECHO_DOWN_US = 10;  // the pull-down brings a floating line to 0

static const gpio_num_t ECHO_GPIO = (gpio_num_t)PIN_LEVEL_ECHO;
static_assert(PIN_LEVEL_ECHO < 32, "GPIO_IN_REG holds the GPIOs 0 to 31");

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static EchoMeter meter;
static bool begun = false;

// It runs while the flash is written too (GpioInterruptsXiao.h). Three times per measurement at most: a line that moves without end is
// not listened to any more.
static void IRAM_ATTR onEchoEdge(void *) {
  portENTER_CRITICAL_ISR(&lock);
  const int64_t now = esp_timer_get_time();
  if (meter.edge((REG_READ(GPIO_IN_REG) & (1UL << PIN_LEVEL_ECHO)) != 0, now)) {
    GPIO.pin[PIN_LEVEL_ECHO].int_ena = 0;
  }
  portEXIT_CRITICAL_ISR(&lock);
}

// At the first measurement. The pull-down of the chip (about 45 k) holds Echo low with nothing plugged in. The sensor drives the line through 11 k
// (R14, R63): its high level is then about 2.6 V, to be measured (2.5 V is the least the data sheet takes for sure).
static void begin() {
  digitalWrite(PIN_LEVEL_TRIG, LOW);
  pinMode(PIN_LEVEL_TRIG, OUTPUT);
  pinMode(PIN_LEVEL_ECHO, INPUT_PULLDOWN);
  delayMicroseconds(ECHO_DOWN_US);
  gpio_set_intr_type(ECHO_GPIO, GPIO_INTR_ANYEDGE);
  gpio_isr_handler_add(ECHO_GPIO, onEchoEdge, nullptr);
  begun = true;
}

bool DistanceTrigEcho::ask() {
  if (!begun) {
    begin();
  }
  gpio_intr_disable(ECHO_GPIO);

  portENTER_CRITICAL(&lock);
  const bool mayTrig = meter.ask(gpio_get_level(ECHO_GPIO) != 0);
  const bool proven = meter.proven();
  portEXIT_CRITICAL(&lock);

  if (mayTrig) {
    digitalWrite(PIN_LEVEL_TRIG, HIGH);
    delayMicroseconds(TRIG_US);
    digitalWrite(PIN_LEVEL_TRIG, LOW);
    delayMicroseconds(TRIG_OVER_US);
    REG_WRITE(GPIO_STATUS_W1TC_REG, 1UL << PIN_LEVEL_ECHO);   // what came on Echo until now is not an echo
    gpio_intr_enable(ECHO_GPIO);
  }
  return proven;
}

bool DistanceTrigEcho::take(uint32_t &mm) {
  portENTER_CRITICAL(&lock);
  const bool measured = meter.distance(mm);
  portEXIT_CRITICAL(&lock);
  return measured;
}
