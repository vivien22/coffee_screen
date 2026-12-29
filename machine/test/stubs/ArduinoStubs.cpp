// The Arduino API of the host tests (and of tools/display/render_screens): a clock, the pins and the few library objects
// the code uses. The tests drive it through stubNow and stubPins (declared in Arduino.h, see TestSupport.h).
// Link it with every test program.
#include <stdio.h>
#include "Arduino.h"
#include "EEPROM.h"
#include "SPI.h"
#include "src/common/config/Pins.h"   // the addresses of the I2C bus

unsigned long stubNow = 0;   // what millis() returns
bool stubNoPsram = false;
int stubPins[32];            // the last level written to each pin; digitalRead() gives it back

unsigned long stubMillisStep = 0;   // a test that wants a clock that moves during one pass of the machine (a real one does) sets it
unsigned long millis() { unsigned long now = stubNow; stubNow += stubMillisStep; return now; }
unsigned long micros() { return stubNow * 1000UL; }   // the clock of the tests has a resolution of 1 ms

// The "flash" of the stub: the strings of F() (see Arduino.h)
static uint8_t stubFlash[4096];
static size_t stubFlashUsed = 0;
static const char *stubFlashSources[128];
static const char *stubFlashCopies[128];
static int stubFlashCount = 0;

const char *stubFlashString(const char *literal) {
  for (int i = 0; i < stubFlashCount; i++) {
    if (stubFlashSources[i] == literal) return stubFlashCopies[i];
  }
  const size_t n = strlen(literal) + 1;
  if (stubFlashUsed + n > sizeof(stubFlash) || stubFlashCount >= 128) { fprintf(stderr, "stub flash full\n"); abort(); }
  for (size_t i = 0; i < n; i++) stubFlash[stubFlashUsed + i] = (uint8_t)literal[i] ^ 0x80;
  stubFlashSources[stubFlashCount] = literal;
  stubFlashCopies[stubFlashCount] = (const char *)&stubFlash[stubFlashUsed];
  stubFlashCount++;
  stubFlashUsed += n;
  return stubFlashCopies[stubFlashCount - 1];
}

uint8_t stubPgmReadByte(const void *address) {
  const uint8_t *p = (const uint8_t *)address;
  return (p >= stubFlash && p < stubFlash + sizeof(stubFlash)) ? (uint8_t)(*p ^ 0x80) : *p;
}
void (*stubDelayHook)(unsigned long) = nullptr;
void delay(unsigned long ms) { if (stubDelayHook) stubDelayHook(ms); }
void pinMode(uint8_t, uint8_t) {}
void (*stubDigitalHook)(uint8_t pin, uint8_t level) = 0;
void digitalWrite(uint8_t pin, uint8_t level) { stubPins[pin] = level; if (stubDigitalHook) stubDigitalHook(pin, level); }
void (*stubAnalogHook)(uint8_t, int) = nullptr;
void analogWrite(uint8_t pin, int value) { stubPins[pin] = value; if (stubAnalogHook) stubAnalogHook(pin, value); }
int digitalRead(uint8_t pin) { return stubPins[pin]; }
static void (*stubInterruptRoutines[32])();   // the routine attached to each pin
void attachInterrupt(uint8_t pin, void (*routine)(), int) { stubInterruptRoutines[pin] = routine; }
void stubInterrupt(uint8_t pin) { if (stubInterruptRoutines[pin]) stubInterruptRoutines[pin](); }
void noInterrupts() {}
void (*stubUnmaskedHook)() = nullptr;
void interrupts() { if (stubUnmaskedHook) stubUnmaskedHook(); }
char *itoa(int value, char *text, int) { sprintf(text, "%d", value); return text; }

SerialT Serial;

// The I2C bus (src/hw/platform/I2cBus.h) with the pump dimmer and the water level sensor of Arduino.h on it
StubDimmer stubDimmer;
StubWaterSensor stubWaterSensor;
static bool stubDimmerAcknowledges() {
  stubDimmer.transactions++;
  return stubDimmer.present && !(stubDimmer.failEvery && stubDimmer.transactions % stubDimmer.failEvery == 0);
}
void i2cBusBegin() {}
uint16_t i2cBusRecoveries() { return 0; }
bool i2cBusWrite(uint8_t address, const uint8_t *data, uint8_t length) {
  if (address == I2C_ADDRESS_WATER_LEVEL) {
    stubWaterSensor.transactions++;
    if (!stubWaterSensor.present || length != 1 || data[0] != 0x01) return false;
    stubWaterSensor.asked = true;
    stubWaterSensor.measurements++;
    return true;
  }
  if (!stubDimmerAcknowledges()) return false;
  if (length == 1) {
    stubDimmer.asked = data[0];
  } else if (length == 2) {
    stubDimmer.regs[data[0]] = data[1];
    if (data[0] == 0x10) stubDimmer.levelWrites++;
    if (data[0] == 0x01 && data[1] == 0x01) {
      stubDimmer.resets++;
      stubDimmer.regs[0x10] = 0;
      stubDimmer.calibrated = stubDimmer.mains;
    }
  }
  return true;
}
static uint8_t stubDimmerByte() {
  const uint8_t reg = stubDimmer.askedBefore;
  stubDimmer.askedBefore = stubDimmer.asked;
  if (stubDimmer.garbage) return 255;
  if (reg == 0x20) return stubDimmer.calibrated ? 50 : 0;
  if (reg == 0x10) return stubDimmer.calibrated ? stubDimmer.regs[0x10] - (stubDimmer.regs[0x10] ? stubDimmer.readLess : 0) : 100;
  return stubDimmer.regs[reg];
}
bool i2cBusRead(uint8_t address, uint8_t *data, uint8_t length) {
  if (address == I2C_ADDRESS_WATER_LEVEL) {
    stubWaterSensor.transactions++;
    if (!stubWaterSensor.present || !stubWaterSensor.asked || length != 3) return false;
    stubWaterSensor.asked = false;
    data[0] = stubWaterSensor.micrometres >> 16;
    data[1] = stubWaterSensor.micrometres >> 8;
    data[2] = stubWaterSensor.micrometres;
    return true;
  }
  if (length != 1 || !stubDimmerAcknowledges()) return false;
  data[0] = stubDimmerByte();
  return true;
}
SPIClass SPI;
EEPROMClass EEPROM;

// the watchdog of the board (platform/Platform.h): nothing to feed on the host, the calls are counted
unsigned long watchdogKicks = 0;
void platformWatchdogKick() { watchdogKicks++; }
unsigned char resetCause = 1;   // what the board says about its start (platform/Platform.h)
unsigned char platformResetCause() { return resetCause; }
int stubRestarts = 0;   // platformRestart(): counted, the test goes on
void platformRestart() { stubRestarts++; }
unsigned char traceRegister = 0;   // the register that a reset does not clear
#include "src/hw/platform/Platform.h"
void platformTrace(TraceStep step) { traceRegister = (unsigned char)((traceRegister & 0xF0) | step); }
void platformTraceCommand(TraceCommand command) { traceRegister = (unsigned char)((traceRegister & 0x0F) | (command << 4)); }
uint8_t platformTraceRead() { return traceRegister; }
#include "src/hw/platform/MemoryUse.h"
MemoryUse stubMemory = {};   // not measured on the host: the command p has no line STACK, unless a test fills this
void platformMemoryPaint() {}
MemoryUse platformMemoryUse() { return stubMemory; }
// the ADC of the pressure transducer (platform/Platform.h): a queue of windows that a test may fill (stubPressureWindows)
PressureWindow stubPressureWindows[16];
int stubPressureCount = 0;
bool stubContactsLost = false;   // platform/Contacts.h
bool stubMachineOff = false;
bool platformPressureBegin() { return true; }
bool platformPressureTake(PressureWindow &window) {
  if (stubPressureCount == 0) return false;
  window = stubPressureWindows[0];
  for (int i = 1; i < stubPressureCount; i++) stubPressureWindows[i - 1] = stubPressureWindows[i];
  stubPressureCount--;
  return true;
}
uint32_t platformPressureLost() { return 0; }
int SerialT::availableForWrite() {
  if (room == -1) {   // the slow reader: a byte now and then
    if (stubNow >= slowByteAt) { slowByteAt = stubNow + 900; return 1; }
    stubNow += 10;
    return 0;
  }
  if (room == 0) stubNow += 10;
  return room;
}
