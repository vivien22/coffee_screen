// PlatformXiao.cpp: Platform.h for the Seeed XIAO ESP32-S3 Plus on its carrier (Arduino core 2.0.17, ESP-IDF 4.4): the outputs at a start and at a
// crash, the watchdog, the cause of a start and the trace. NOT TRIED ON A BOARD YET.
#include "../../../common/config/Config.h"
#include "../ConsoleOut.h"
#include "../Platform.h"
#include "GpioInterruptsXiao.h"
#include "ResetCauseXiao.h"
#include "SsrPins.h"
#include "TraceWord.h"
#include "UsbConsoleXiao.h"
#include <SPI.h>
#include <driver/gpio.h>
#include <esp_ipc.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// ---------- The three SSRs, off ----------
// By hand (SsrPins.h: why, and how), at a crash and at a restart, and again as early as the program can.

// The first thing of a panic, before the core dump. The system has already stopped the other core. Linked in place of the original by
// -Wl,--wrap=esp_panic_handler (platformio.ini).
extern "C" void __real_esp_panic_handler(void *info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(void *info) {
  ssrOff();
  __real_esp_panic_handler(info);
}

// The first thing of a restart by the program, whoever asks for it. esp_restart() runs the shutdown handlers before it stops the other tasks, the last one
// registered first: the check of a new firmware (link/UpdatesXiao.cpp), then the end of the Wi-Fi. A handler of ours would come after them, the heater still on.
// Linked in place of the original by -Wl,--wrap=esp_restart (platformio.ini), so also for a library that restarts the board by itself, from any task.
extern "C" void __real_esp_restart();
extern "C" void IRAM_ATTR __wrap_esp_restart() {
  ssrOffForGood();
  __real_esp_restart();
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

// gpio_install_isr_service() registers its interrupt through the IPC task of the core, whose stack is 1 KB in the libraries of the Arduino core (it is not a
// setting of ours): GaggiMate had it overflow there, now and then, at a start (its GM-324). A task that asks for its own core, and cannot leave it, runs the
// function itself, on its own stack; the other core still goes through the IPC task.
// Linked in place of the original by -Wl,--wrap=esp_ipc_call_blocking (platformio.ini), so for every library.
extern "C" esp_err_t __real_esp_ipc_call_blocking(uint32_t core, esp_ipc_func_t function, void *argument);
extern "C" esp_err_t __wrap_esp_ipc_call_blocking(uint32_t core, esp_ipc_func_t function, void *argument) {
  if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING && xTaskGetAffinity(nullptr) == (BaseType_t)core) {
    function(argument);
    return ESP_OK;
  }
  return __real_esp_ipc_call_blocking(core, function, argument);
}

bool gpioInterruptsBegin() {
  return gpio_install_isr_service(ESP_INTR_FLAG_IRAM) == ESP_OK;
}

// ---------- Why the board restarted ----------
uint8_t platformResetCause() {
  return resetCauseOf(esp_reset_reason());
}

void platformRestart() {
  esp_restart();   // (the SSRs go off first: __wrap_esp_restart())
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
