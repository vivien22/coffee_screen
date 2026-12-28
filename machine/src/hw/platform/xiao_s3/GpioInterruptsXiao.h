/*
  GpioInterruptsXiao: the interrupts of the GPIOs of the ESP32-S3, that go on while the internal flash is written.

  During such a write nothing can be read from the flash: only an interrupt registered as IRAM-safe runs, and its routine, all it calls and
  its data must be in the internal RAM (a call of code in the flash at that moment is a crash). There is ONE registration for all the GPIOs, and
  the first caller chooses. attachInterrupt() of the Arduino core registers it without that flag, and its own routine is in the flash.
  So platformWatchdogPrepare() registers it first, and NOTHING on this board uses attachInterrupt(): gpio_set_intr_type() and
  gpio_isr_handler_add() of the driver instead, with a routine IRAM_ATTR that calls neither digitalRead() nor millis() (both are in the flash).

  The routines run on the core that called this one (the one of the loop).
*/

#pragma once

// false: no interrupt was free, or attachInterrupt() was called before
bool gpioInterruptsBegin();
