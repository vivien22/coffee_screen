/*
  ResetCauseXiao: the reasons of a start that ESP-IDF gives, as the ResetCause of Platform.h.
  Tested on the PC (test/test_xiao_platform.cpp, which declares the reasons itself).
*/

#pragma once
#include "../Platform.h"
#ifndef ARDUINO_STUB
#include <esp_system.h>
#endif

// A crash (panic) is none of the causes of the Nano R4, which has no such thing. The number is kept in the log of the starts as it is;
// the command p prints it as "other" until BootLog.cpp has a word for it.
static const uint8_t RESET_CRASH = RESET_OTHER + 1;

inline uint8_t resetCauseOf(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return RESET_POWER_ON;       // the RESET button of the XIAO too: the chip cannot tell them apart
    case ESP_RST_BROWNOUT: return RESET_LOW_VOLTAGE;
    case ESP_RST_TASK_WDT:                             // the loop did not come back (platformWatchdogKick())
    case ESP_RST_INT_WDT:                              // the interrupts were masked for too long
    case ESP_RST_WDT: return RESET_WATCHDOG;           // the last ones, when the panic itself hangs
    case ESP_RST_SW: return RESET_SOFTWARE;
    case ESP_RST_PANIC: return RESET_CRASH;
    default: return RESET_OTHER;                       // the reset of the USB port after an upload...
  }
}
