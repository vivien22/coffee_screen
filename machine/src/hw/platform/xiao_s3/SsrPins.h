/*
  SsrPins: the three SSRs (pump, heater, valve) put off by hand, whatever the program is doing (PlatformXiao.cpp). One write of a register each: they need
  neither the flash, nor the driver, nor a lock, and leave the other pins alone.

  A crash, a watchdog of a task or of the interrupts and esp_restart() restart the two CPUs only: the pins keep their level through the core dump,
  the bootloader and the start of the program. An SSR that was on would stay on all that time (review of 2026-12-28, F1).
  (A brownout and the last watchdogs reset the pins too.)

  Tested on the PC with false registers: test/test_xiao_platform.cpp.
*/

#pragma once
#include <esp_attr.h>
#include <soc/gpio_reg.h>
#include "../../../common/config/Config.h"

static const uint32_t SSR_MASK = (1UL << PIN_PUMP_RELAY) | (1UL << PIN_HEATER_RELAY) | (1UL << PIN_VALVE_RELAY);
static_assert(PIN_PUMP_RELAY < 32 && PIN_HEATER_RELAY < 32 && PIN_VALVE_RELAY < 32, "these registers hold the GPIOs 0 to 31");

static inline void IRAM_ATTR ssrOff() {
  REG_WRITE(GPIO_OUT_W1TC_REG, SSR_MASK);
}

// Off until the next setup(): the pins are no longer outputs, so a digitalWrite() of a task that still runs changes nothing. The pull-downs of
// the board hold the SSRs off, as at a power-up.
static inline void IRAM_ATTR ssrOffForGood() {
  ssrOff();
  REG_WRITE(GPIO_ENABLE_W1TC_REG, SSR_MASK);
}
