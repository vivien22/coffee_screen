// The ESP32-S3 (hw/platform/xiao_s3): the trace kept through a reset, and the cause of a start. The hardware is not there: only the decisions.
#include "src/hw/platform/Platform.h"
#include "TestSupport.h"

// The reasons of esp_system.h (ESP-IDF 4.4), in its order
enum esp_reset_reason_t { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT,
                          ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO };
#include "src/hw/platform/xiao_s3/ResetCauseXiao.h"
#include "src/hw/platform/xiao_s3/TraceWord.h"

static void traceKept() {
  for (int trace = 0; trace < 256; trace++) {
    CHECK(traceOf(traceWord((uint8_t)trace)) == trace);
  }
}

// After a power cut the memory holds anything
static void garbageIsNoTrace() {
  CHECK(traceOf(0) == 0);
  CHECK(traceOf(0xFFFFFFFFUL) == 0);
  const uint32_t good = traceWord((TRACE_COMMAND_JOURNAL << 4) | TRACE_SCREEN);
  for (int bit = 0; bit < 32; bit++) {
    CHECK(traceOf(good ^ (1UL << bit)) == 0);   // one bit lost
  }
  uint32_t random = 1, taken = 0;
  for (int i = 0; i < 1000000; i++) {
    random = random * 1664525UL + 1013904223UL;
    taken += traceOf(random) != 0;
  }
  CHECK(taken <= 2);
}

static void causes() {
  CHECK(resetCauseOf(ESP_RST_POWERON) == RESET_POWER_ON);
  CHECK(resetCauseOf(ESP_RST_BROWNOUT) == RESET_LOW_VOLTAGE);
  CHECK(resetCauseOf(ESP_RST_TASK_WDT) == RESET_WATCHDOG);
  CHECK(resetCauseOf(ESP_RST_INT_WDT) == RESET_WATCHDOG);
  CHECK(resetCauseOf(ESP_RST_WDT) == RESET_WATCHDOG);
  CHECK(resetCauseOf(ESP_RST_SW) == RESET_SOFTWARE);
  CHECK(resetCauseOf(ESP_RST_UNKNOWN) == RESET_OTHER);

  // A crash is told from every cause of the R4, and from an empty place of the log (0, 0xFF)
  const uint8_t crash = resetCauseOf(ESP_RST_PANIC);
  CHECK(crash > RESET_OTHER && crash != 0xFF);
}

int main() {
  traceKept();
  garbageIsNoTrace();
  causes();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
