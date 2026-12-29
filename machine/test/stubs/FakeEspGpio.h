// What DistanceTrigEchoXiao.cpp takes from the ESP-IDF, for the PC: one input with its interrupt, and a clock in us that the test moves. Included by the
// headers of the same names as the real ones (driver/gpio.h, esp_timer.h, soc/). For a test that includes that source itself.
#pragma once
#include <stdint.h>
#include "Arduino.h"

#define IRAM_ATTR
#define INPUT_PULLDOWN 9

struct portMUX_TYPE {};
#define portMUX_INITIALIZER_UNLOCKED {}
#define portENTER_CRITICAL(lock)
#define portEXIT_CRITICAL(lock)
#define portENTER_CRITICAL_ISR(lock)
#define portEXIT_CRITICAL_ISR(lock)

static int64_t fakeUs = 0;
inline int64_t esp_timer_get_time() { return fakeUs; }
inline void delayMicroseconds(uint32_t us) { fakeUs += us; }

enum gpio_num_t : int {};
enum gpio_int_type_t { GPIO_INTR_ANYEDGE };
static bool fakeLevel = false;
static unsigned fakeInterrupts = 0;            // how many times the routine ran
static void (*fakeRoutine)(void *) = nullptr;
struct { struct { int int_ena; } pin[32]; } static GPIO;

inline int gpio_get_level(gpio_num_t) { return fakeLevel; }
inline void gpio_set_intr_type(gpio_num_t, gpio_int_type_t) {}
inline void gpio_isr_handler_add(gpio_num_t pin, void (*routine)(void *), void *) { fakeRoutine = routine; GPIO.pin[pin].int_ena = 1; }
inline void gpio_intr_enable(gpio_num_t pin) { GPIO.pin[pin].int_ena = 1; }
inline void gpio_intr_disable(gpio_num_t pin) { GPIO.pin[pin].int_ena = 0; }

enum { GPIO_IN_REG, GPIO_STATUS_W1TC_REG, GPIO_OUT_W1TC_REG, GPIO_ENABLE_W1TC_REG };
#define REG_READ(reg) (fakeLevel ? 0xFFFFFFFFUL : 0UL)
static uint32_t fakeOut = 0;       // the level asked of each pin...
static uint32_t fakeEnable = 0;    // ...which only reaches the pin where it is an output
inline void fakeRegisterWrite(int reg, uint32_t value) {
  if (reg == GPIO_OUT_W1TC_REG) fakeOut &= ~value;
  if (reg == GPIO_ENABLE_W1TC_REG) fakeEnable &= ~value;
}
#define REG_WRITE(reg, value) fakeRegisterWrite(reg, value)

// The input moves
inline void fakeEdge(int pin, bool high) {
  fakeLevel = high;
  if (fakeRoutine && GPIO.pin[pin].int_ena) {
    fakeInterrupts++;
    fakeRoutine(nullptr);
  }
}
