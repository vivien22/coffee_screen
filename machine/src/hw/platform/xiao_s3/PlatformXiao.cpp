// PlatformXiao.cpp: Platform.h for the Seeed XIAO ESP32-S3 Plus on its carrier (Arduino core 2.0.17, ESP-IDF 4.4): the outputs at a start and at a
// crash, the watchdog, the cause of a start and the trace. NOT TRIED ON A BOARD YET.
#include "../../../common/config/Config.h"
#include "../ConsoleOut.h"
#include "../Platform.h"
#include "GpioInterruptsXiao.h"
#include "ResetCauseXiao.h"
#include "TraceWord.h"
#include "UsbConsoleXiao.h"
#include <SPI.h>
#include <driver/gpio.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <soc/gpio_reg.h>

// ---------- The three SSRs, off ----------
// A crash, a watchdog of a task or of the interrupts and esp_restart() restart the two CPUs only: the pins keep their level through the core dump,
// the bootloader and the start of the program. An SSR that was on would stay on all that time (review of 2026-12-28, F1). So they are put
// off by hand, at the crash itself and again as early as the program can. (A brownout and the last watchdogs reset the pins too.)
static const uint32_t SSR_MASK = (1UL << PIN_PUMP_RELAY) | (1UL << PIN_HEATER_RELAY) | (1UL << PIN_VALVE_RELAY);
static_assert(PIN_PUMP_RELAY < 32 && PIN_HEATER_RELAY < 32 && PIN_VALVE_RELAY < 32, "GPIO_OUT_W1TC_REG holds the GPIOs 0 to 31");

// One write of a register: it needs neither the flash nor the driver, and leaves the other pins alone
static void IRAM_ATTR ssrOff() {
  REG_WRITE(GPIO_OUT_W1TC_REG, SSR_MASK);
}

// The first thing of a panic, before the core dump. The system has already stopped the other core. Linked in place of the original by
// -Wl,--wrap=esp_panic_handler (platformio.ini).
extern "C" void __real_esp_panic_handler(void *info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(void *info) {
  ssrOff();
  __real_esp_panic_handler(info);
}

// Before setup(): with the constructors, before the system starts its tasks and reads its settings from the flash. It only matters if the pins
// were left on by something that the two others did not see; the ROM and the bootloader have run by then, nothing can be done during them.
__attribute__((constructor(101))) static void ssrOffEarly() {
  ssrOff();
}

// The level is set before the direction: no pulse. The pull-downs of the board hold the SSRs off until then.
static void outputLow(uint8_t pin) {
  digitalWrite(pin, LOW);
  pinMode(pin, OUTPUT);
}

static void outputHigh(uint8_t pin) {
  digitalWrite(pin, HIGH);
  pinMode(pin, OUTPUT);
}

// ---------- Watchdog ----------
// The first hook of setup(): what must be so before anything else runs
void platformWatchdogPrepare() {
  outputLow(PIN_PUMP_RELAY);
  outputLow(PIN_HEATER_RELAY);
  outputLow(PIN_VALVE_RELAY);
  esp_register_shutdown_handler(ssrOff);   // esp_restart(), which is no panic

  // Neither the probe nor the screen may listen to what is sent to the other
  outputHigh(PIN_MAX31865_CS);
  outputHigh(PIN_TFT_CS);

  // SPI.begin() without pins would take those of the XIAO variant: 7, 8 and 9, which are HERE the SSR of the heater, the one of the valve and a line of
  // the screen. The first call decides: the later ones, without pins (TemperatureSensor::begin(), Adafruit_SPITFT::initSPI()), return at once
  // while the bus is open. So nothing may call SPI.end().
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, -1);

  usbConsoleBegin();
  gpioInterruptsBegin();   // false: the encoder is then followed by the looks of the loop only, and the tank has no level
}

// The watchdog of the tasks of ESP-IDF. It counts in seconds: WATCHDOG_MS rounded up, 6 s. It is the system that starts it, for its own idle
// task (5 s): its time is changed here, and the loop is added. A loop that does not come back is a panic: the SSRs go off, and the board restarts.
static const uint32_t WATCHDOG_S = (WATCHDOG_MS + 999UL) / 1000UL;

bool platformWatchdogStart() {
  return esp_task_wdt_init(WATCHDOG_S, true) == ESP_OK && esp_task_wdt_add(nullptr) == ESP_OK;   // nullptr: the task that calls
}

void platformWatchdogKick() {
  esp_task_wdt_reset();
}

bool gpioInterruptsBegin() {
  return gpio_install_isr_service(ESP_INTR_FLAG_IRAM) == ESP_OK;
}

// ---------- Why the board restarted ----------
uint8_t platformResetCause() {
  return resetCauseOf(esp_reset_reason());
}

void platformRestart() {
  esp_restart();   // (ssrOff() first: the shutdown handler)
}

// ---------- Trace for a restart by the watchdog ----------
// In the RTC memory, which a reset leaves alone and a power cut does not keep (TraceWord.h)
static RTC_NOINIT_ATTR volatile uint32_t keptTrace;
static uint8_t trace = 0;

void platformTrace(TraceStep step) {
  trace = (uint8_t)((trace & 0xF0) | step);
  keptTrace = traceWord(trace);
}

void platformTraceCommand(TraceCommand command) {
  trace = (uint8_t)((trace & 0x0F) | (command << 4));
  keptTrace = traceWord(trace);
}

uint8_t platformTraceRead() {
  return traceOf(keptTrace);
}
