/*
 * coffee_screen.ino
 * Arduino Nano R4 (RA4M1, 256 KB Flash / 32 KB SRAM). What is specific to the board (flow interrupts, watchdog) is in
 * src/hw/platform/. The Nano R3 version is on the branch r3.
 *
 * Cooperative loop, no RTOS and no delay(). Everything is in CoffeeMachine (src/app/CoffeeMachine.h), the application: it owns
 * the control (src/core/control/MachineControl.h: every module that measures, decides or drives), the user interface
 * (src/user/ui/UserInterface.h) and the serial console, and calls their steps in the order of a pass. The independent modules:
 *
 *   Config.h               pins, limits, timings, tuning constants
 *   Debug.h                serial traces (off)
 *   Settings, Flash        saved values, in the data flash of the R4 (blocks of 1 KB)
 *   TemperatureSensor      MAX31865: reading, validity, filter
 *   HeaterController       heater relay, power from BoilerControl (model of the boiler)
 *   ExtractionController   extraction state machine, pump SSR and valve relay (ShotProfile, FlowLimit, PressureControl)
 *   PumpDimmer             level of the pump through the I2C dimmer
 *   FlowSensor, Scale      flow sensors (one external interrupt per input), weight of the scale (through the USB line)
 *   PressureSensor         pressure transducer (PRESSURE_SENSOR)
 *   ParameterEditor        the settings being edited (owned by UserInterface; ParameterPanel tells the screen what changed)
 *   ScreenController       what is shown and when (reads the editor)
 *   Display                drawing on the GC9A01 (Layout.h, Fonts.h)
 *   CJMCU111               rotary encoder + push button
 *   PushButton, SteamSwitch  the start / stop and select buttons, and the steam switch
 *   SerialConsole, Journal the USB serial line (phone, ESP32 bridge) and the journal of the last extractions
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

CoffeeMachine machine;

// The backlight goes off as early as the program can act: the constructor of a static object runs before main(), so before the
// core starts the USB and the serial line (Serial.begin, __USBStart) and before setup(). Until then the pin is in its state after
// the reset, so the screen may show a flash. Only GPIO here: analogWrite() needs the PWM objects of the core, not built yet at
// this point. LOW is the backlight off; the PWM takes the pin over later (setBacklight() in beginDisplay()).
struct BacklightOffAtBoot {
  BacklightOffAtBoot() {
    pinMode(PIN_TFT_BL, OUTPUT);
    digitalWrite(PIN_TFT_BL, LOW);
  }
};
static BacklightOffAtBoot backlightOffAtBoot;

void setup()
{
  platformWatchdogPrepare();   // nothing on the R4 (its watchdog does not run after a reset): kept as the hook of the board

  // The watchdog starts at the end of the setup (about 2.5 s with the welcome picture). If something hangs before, the outputs were
  // already set off by machine.begin() (heater, pump and valve first): nothing heats or pumps until the machine is switched off.
  machine.begin();

  if (!platformWatchdogStart()) {   // if WATCHDOG_MS is defined: from here the loop has to run
    consoleStart(true);
    consolePrintln("ERR watchdog not started");
  }
}

void loop()
{
  platformWatchdogKick();      // if loop() is blocked longer than the watchdog timeout, the board resets
  machine.update();
}
