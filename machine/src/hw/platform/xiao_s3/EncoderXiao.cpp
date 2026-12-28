// EncoderXiao.cpp: the edges of the encoder on the ESP32-S3 (see Platform.h). NOT TRIED ON A BOARD YET.
//
// As PinInterrupts.cpp for the Nano R4, with two differences: a spinlock in place of noInterrupts(), which masks one core only, and an interrupt
// that goes on while the flash is written (GpioInterruptsXiao.h): the routine, what it calls and its data are in the internal RAM.
//
// The GPIO service of ESP-IDF 4.4 clears the flag of a pin AFTER its routine: a second edge of the SAME line within that microsecond or two is
// not seen. It is a bounce, and the look that ends every pass (platformEncoderTake() that returns false) finds the lines as they are.
#include "../../../common/config/Config.h"
#include "../Platform.h"
#include "EdgeQueue.h"
#include <driver/gpio.h>
#include <esp_timer.h>
#include <soc/gpio_reg.h>

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static EdgeQueue edges;
static uint32_t gaMask = 0;
static uint32_t gbMask = 0;

static_assert(PIN_ENCODER_GA < 32 && PIN_ENCODER_GB < 32, "GPIO_IN_REG holds the GPIOs 0 to 31");

// Both lines in one reading: they are of the same instant
__attribute__((always_inline)) static inline uint8_t readLines() {
  const uint32_t levels = REG_READ(GPIO_IN_REG);
  return (uint8_t)(((levels & gaMask) ? 0b10 : 0) | ((levels & gbMask) ? 0b01 : 0));
}

static void IRAM_ATTR onEncoderEdge(void *) {
  portENTER_CRITICAL_ISR(&lock);
  const int64_t now = esp_timer_get_time();   // with the lock held: the edges are in the order of their times
  edges.note(readLines(), now);
  portEXIT_CRITICAL_ISR(&lock);
}

static void beginLine(uint8_t pin) {
  const gpio_num_t gpio = (gpio_num_t)pin;
  gpio_set_intr_type(gpio, GPIO_INTR_ANYEDGE);
  gpio_isr_handler_add(gpio, onEncoderEdge, nullptr);
}

void platformEncoderBegin(uint8_t pinGa, uint8_t pinGb) {
  pinMode(pinGa, INPUT_PULLUP);
  pinMode(pinGb, INPUT_PULLUP);

  portENTER_CRITICAL(&lock);
  gaMask = 1UL << pinGa;
  gbMask = 1UL << pinGb;
  edges.clear();
  portEXIT_CRITICAL(&lock);

  beginLine(pinGa);
  beginLine(pinGb);
}

bool platformEncoderTake(EncoderLook &look) {
  int64_t us;
  look.edgesLost = false;

  portENTER_CRITICAL(&lock);
  const int64_t now = esp_timer_get_time();
  const bool edge = edges.take(now, look.lines, us);
  if (!edge) {
    us = now;
    look.lines = readLines();
    look.edgesLost = edges.takeLost();
  }
  portEXIT_CRITICAL(&lock);

  look.ms = (unsigned long)(us / 1000);   // as millis() of this core
  return edge;
}
