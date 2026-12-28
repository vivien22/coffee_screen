// Platform.h: what is specific to the board (Nano R4 = RA4M1, Renesas core): the watchdog, the interrupts of the flow
// sensors and of the encoder, the ADC of the pressure. GPIO, SPI, EEPROM and millis() come from the Arduino core. PlatformRenesas.cpp, PinInterrupts.cpp and PressureAdcRenesas.cpp implement the functions below.
// (The Nano R3 had its own PlatformAvr.cpp: it is on the branch r3.) Keep the board specific code (WDT, attachInterrupt...)
// in this folder. (ConsoleOut and Perf are here too: small services that every layer may use.)

#pragma once
#include <Arduino.h>

// ---------- Watchdog (its time is WATCHDOG_MS in Config.h) ----------
// Call platformWatchdogPrepare() first thing in setup(), platformWatchdogStart() at the end of it (the welcome picture
// of several seconds is shown during the setup), and platformWatchdogKick() on every pass of loop().
void platformWatchdogPrepare();
bool platformWatchdogStart();   // false: the watchdog did not start (the setup says it on the serial line)
void platformWatchdogKick();

// ---------- Why the board restarted ----------
enum ResetCause : uint8_t { RESET_POWER_ON = 1, RESET_LOW_VOLTAGE, RESET_WATCHDOG, RESET_SOFTWARE, RESET_OTHER,
                            RESET_CRASH };   // (a crash of the program, on the ESP32 only)

// The cause of this start, from the reset status flags of the microcontroller, which are cleared: call it once, at start-up.
uint8_t platformResetCause();

// Restarts the board and does not return; the cause of that start is RESET_SOFTWARE. The three SSRs must be off, nothing may wait for the flash.
void platformRestart();

// ---------- Trace for a restart by the watchdog ----------
// Where the loop is and the last command of the console, in a register that a reset does not clear: after a restart by the watchdog
// they say where the loop was blocked (storage/BootLog.h). platformTraceRead() gives (command << 4) | step, as they were left.
// Inside the console (platform/ConsoleOut.cpp, SerialConsole.cpp) the step says which call: the room of the USB buffer, the write, the
// flush, or the reading of the journal from the data flash.
enum TraceStep : uint8_t { TRACE_OTHER, TRACE_CONSOLE, TRACE_INPUTS, TRACE_EXTRACTION, TRACE_DIMMER, TRACE_FLASH, TRACE_PROBE, TRACE_HEATER,
                           TRACE_SCREEN, TRACE_USB_ROOM, TRACE_USB_WRITE, TRACE_USB_FLUSH, TRACE_JOURNAL_READ };
enum TraceCommand : uint8_t { TRACE_COMMAND_NONE, TRACE_COMMAND_JOURNAL, TRACE_COMMAND_SETTINGS, TRACE_COMMAND_PERF };
void platformTrace(TraceStep step);
void platformTraceCommand(TraceCommand command);
uint8_t platformTraceRead();

// ---------- Pulses of the flow sensors ----------
// platformPulsesBegin() sets the inputs PIN_FLOW_IN and PIN_FLOW_OUT as inputs with a pull-up and counts their falling edges from then on.
// platformPulsesTake() gives the pulses since the last take and starts again from 0; platformPulsesWaiting() gives them and leaves
// them for the next take. Both counts are of the same instant, and no pulse is lost nor given twice.
struct FlowPulses {
  uint16_t in;
  uint16_t out;
};
void platformPulsesBegin();
FlowPulses platformPulsesTake();
FlowPulses platformPulsesWaiting();

// ---------- The two lines of the encoder (drivers/CJMCU111.h decodes them) ----------
// platformEncoderBegin() sets the two pins as inputs with a pull-up; from then on each of their edges is noted, with the lines and the
// time (millis()) at that moment. platformEncoderTake() gives the oldest edge not taken yet and returns true; with none left it returns false and gives
// the lines as they are now: no edge came between the last one given and that look. Take until false, in every pass.
struct EncoderLook {
  uint8_t lines;       // 2 bits, HIGH = 1: Ga then Gb
  unsigned long ms;
  bool edgesLost;      // only with false: the loop was away so long that edges after the last one given were dropped
};
void platformEncoderBegin(uint8_t pinGa, uint8_t pinGb);
bool platformEncoderTake(EncoderLook &look);

// ---------- The ADC of the pressure transducer (PressureAdcRenesas.cpp) ----------
// platformPressureBegin() starts a timer whose interrupt reads PIN_PRESSURE PRESSURE_SAMPLE_HZ times a second. Every
// PRESSURE_WINDOW_SAMPLES readings their sum goes into a small queue; platformPressureTake() gives the oldest window of the queue
// (false when it is empty). The sampling does not depend on the loop: a slow pass of the loop only delays the windows, which are
// all taken afterwards (unless the queue was full: they are counted by platformPressureLost()).
struct PressureWindow {
  uint32_t sum;       // the sum of the readings (14 bits each: 0..16383 for 0..5 V)
  uint16_t count;     // the number of readings in it (PRESSURE_WINDOW_SAMPLES)
};
static const float PRESSURE_ADC_FULL = 16384.0f;   // the readings are 14 bits: a reading / this = the ratio of the 5 V
bool platformPressureBegin();   // false: no timer was free (nothing will be read)
bool platformPressureTake(PressureWindow &window);
uint32_t platformPressureLost();
