// PlatformRenesas.cpp: Platform.h for the Arduino Nano R4 (RA4M1, Renesas core).
#include "../../common/config/Config.h"
#include "Platform.h"
#include <WDT.h>

// ---------- Watchdog ----------
// The watchdog of the R4 is not running during the setup: nothing to prepare, it starts at the end of it.
void platformWatchdogPrepare() {
}

#ifdef WATCHDOG_MS
static_assert(WATCHDOG_MS <= 5592UL, "WATCHDOG_MS: the watchdog of the R4 cannot wait longer (WDT.begin() would not start it)");
#endif

bool platformWatchdogStart() {
#ifdef WATCHDOG_MS
  return WDT.begin(WATCHDOG_MS) != 0;   // rounded up to the next step of the prescaler and the reload (Config.h)
#else
  return true;
#endif
}

void platformWatchdogKick() {
#ifdef WATCHDOG_MS
  WDT.refresh();
#endif
}

// ---------- Why the board restarted ----------
// RSTSR0: bit 0 power-on, bits 1 to 3 the voltage monitors. RSTSR1: bit 0 independent watchdog, bit 1 watchdog, bit 2 software.
// A flag stays until it is written 0 (the registers are protected: PRC1).
uint8_t platformResetCause() {
  const uint8_t power = R_SYSTEM->RSTSR0;
  const uint16_t other = R_SYSTEM->RSTSR1;

  R_BSP_RegisterProtectDisable(BSP_REG_PROTECT_OM_LPC_BATT);
  R_SYSTEM->RSTSR0 = 0;
  R_SYSTEM->RSTSR1 = 0;
  R_BSP_RegisterProtectEnable(BSP_REG_PROTECT_OM_LPC_BATT);

  if (other & 0x0003) return RESET_WATCHDOG;
  if (power & 0x0E) return RESET_LOW_VOLTAGE;
  if (power & 0x01) return RESET_POWER_ON;
  if (other & 0x0004) return RESET_SOFTWARE;
  return RESET_OTHER;
}

// ---------- Trace for a restart by the watchdog ----------
// One byte of the backup registers (VBTBKR): kept through a reset while the board is powered. The first ones are used by the
// bootloader (BOOT_DOUBLE_TAP_DATA), this one is far from them.
static const int TRACE_REGISTER = 500;
static uint8_t trace = 0;

static void writeTrace() {
  R_BSP_RegisterProtectDisable(BSP_REG_PROTECT_OM_LPC_BATT);
  R_SYSTEM->VBTBKR[TRACE_REGISTER] = trace;
  R_BSP_RegisterProtectEnable(BSP_REG_PROTECT_OM_LPC_BATT);
}

void platformTrace(TraceStep step) {
  trace = (uint8_t)((trace & 0xF0) | step);
  writeTrace();
}

void platformTraceCommand(TraceCommand command) {
  trace = (uint8_t)((trace & 0x0F) | (command << 4));
  writeTrace();
}

uint8_t platformTraceRead() {
  return R_SYSTEM->VBTBKR[TRACE_REGISTER];
}

// ---------- Pulses of the flow sensors ----------
// One external interrupt per input, on the falling edge (the inputs have a pull-up). The pins need an interrupt channel:
// A1 and A2 have one (6 and 7), A0 has none (see PIN_FLOW_IN in Config.h). The pin has to be set as an input BEFORE
// attachInterrupt() on this core.
void platformPulsesBegin() {
  pinMode(PIN_FLOW_IN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_IN), flowPulseIn, FALLING);
#ifdef FLOW_OUT_SENSOR
  pinMode(PIN_FLOW_OUT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_FLOW_OUT), flowPulseOut, FALLING);
#endif
}

