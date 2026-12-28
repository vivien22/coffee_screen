/*
 * coffee_screen.ino
 * Arduino Nano R4 (RA4M1, 256 KB Flash / 32 KB SRAM). What is specific to the board (flow interrupts, watchdog) is in
 * src/hw/platform/. The Nano R3 version is on the branch r3.
 *
 * Cooperative loop, no RTOS and no delay(). Everything is in CoffeeMachine (src/app/CoffeeMachine.h).
 * How the code is organised: docs/ARCHITECTURE.md.
 *
 * Safeties: the heater is switched off on MAX31865 fault, implausible temperature or standby (the phone setting "standby",
 * STANDBY_MINUTES by default); the pump stops when no water flows (no-flow safety), on overpressure (locked until the reboot) and
 * when the dimmer does not answer; the watchdog resets the board if the loop is blocked.
 * None of this replaces an independent thermal fuse / thermostat.
 */

#include "src/common/config/Config.h"
#include "src/hw/platform/Platform.h"
#include "src/app/CoffeeMachine.h"
#include "src/hw/platform/ConsoleOut.h"
#include "src/hw/platform/MemoryUse.h"

#ifdef BOARD_XIAO_S3
#include "src/core/storage/ProfileFilesXiao.h"
#include "src/link/LinkXiao.h"
static LinkXiao outside;             // the Bluetooth scale, held by this board itself
CoffeeMachine machine(&outside, &profileFiles());   // its profiles are files, over those of the firmware
#else
CoffeeMachine machine;               // its scale is the one of the bridge, behind the USB console
#endif

void setup()
{
  platformMemoryPaint();       // first: what the stack and the heap use from here is seen by the command p
  platformWatchdogPrepare();   // nothing on the R4 (its watchdog does not run after a reset): kept as the hook of the board

  // The watchdog starts at the end of the setup (about 2.5 s with the welcome picture). If something hangs before, the outputs were
  // already set off by machine.begin() (heater, pump and valve first): nothing heats or pumps until the machine is switched off.
  machine.begin();

  if (!platformWatchdogStart()) {   // from here the loop has to run
    consoleStart(true);
    consolePrintln("ERR watchdog not started");
  }
}

void loop()
{
  platformWatchdogKick();      // if loop() is blocked longer than the watchdog timeout, the board resets
  machine.update();
}
