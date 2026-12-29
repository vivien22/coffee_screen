// The ESP32-S3 (hw/platform/xiao_s3): the trace kept through a reset, and the cause of a start. The hardware is not there: only the decisions.
#include "src/hw/platform/Platform.h"
#include "TestSupport.h"

// The reasons of esp_system.h (ESP-IDF 4.4), in its order
enum esp_reset_reason_t { ESP_RST_UNKNOWN, ESP_RST_POWERON, ESP_RST_EXT, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT,
                          ESP_RST_WDT, ESP_RST_DEEPSLEEP, ESP_RST_BROWNOUT, ESP_RST_SDIO };
#include "src/hw/platform/xiao_s3/ResetCauseXiao.h"
#include "src/hw/platform/xiao_s3/SsrPins.h"
#include "src/hw/platform/xiao_s3/TraceWord.h"
#include "src/hw/platform/CrashTrial.h"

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

// The trial build: what it takes out of the characters typed, and what is left to the console
static CrashTrialLine::Word typed(CrashTrialLine &line, const char *text, std::string &left, uint32_t now = 1000) {
  CrashTrialLine::Word last = CrashTrialLine::NOTHING, word;
  bool lineStart = true;
  for (; *text != '\0'; text++) {
    if (!line.take(*text, lineStart, now, word)) {
      left += *text;
      lineStart = *text == '\n';
    }
    if (word != CrashTrialLine::NOTHING) {
      last = word;
    }
  }
  return last;
}

static void crashTrialWords() {
  CrashTrialLine line;
  std::string left;
  CHECK(typed(line, "x crash\n", left) == CrashTrialLine::CRASH && left.empty());
  CHECK(typed(line, "x block\r\n", left) == CrashTrialLine::BLOCK && left == "\n");
  left.clear();
  CHECK(typed(line, "x bus\n", left) == CrashTrialLine::BUS && left.empty());
  for (const char *wrong : {"x\n", "x cras\n", "x crash now\n", "x blockblockblock\n", "xcrash\n"}) {
    CHECK(typed(line, wrong, left) == CrashTrialLine::UNKNOWN && left.empty());
  }
  // in the middle of another line it is none
  CHECK(typed(line, "s x crash\ng flush\n", left) == CrashTrialLine::NOTHING && left == "s x crash\ng flush\n");
  // begun and left there: forgotten, what comes later is for the console
  left.clear();
  CHECK(typed(line, "x cra", left, 1000) == CrashTrialLine::NOTHING);
  CHECK(typed(line, "v\n", left, 6000) == CrashTrialLine::NOTHING && left == "v\n");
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

// Every pin is an output at 1: the SSRs go off, the others stay as they are
static void ssrsOff() {
  CHECK(SSR_MASK == ((1UL << PIN_PUMP_RELAY) | (1UL << PIN_HEATER_RELAY) | (1UL << PIN_VALVE_RELAY)));
  fakeOut = fakeEnable = 0xFFFFFFFFUL;
  ssrOff();
  CHECK((fakeOut & fakeEnable) == ~SSR_MASK && fakeEnable == 0xFFFFFFFFUL);   // (a crash: they are still held at 0)

  // At a restart asked by another task, the loop runs on until the two CPUs are stopped: what it writes then reaches no SSR
  fakeOut = fakeEnable = 0xFFFFFFFFUL;
  ssrOffForGood();
  CHECK((fakeOut & fakeEnable) == ~SSR_MASK);
  fakeOut |= SSR_MASK;   // digitalWrite(HIGH) of the three
  CHECK((fakeOut & fakeEnable) == ~SSR_MASK);
}

int main() {
  traceKept();
  garbageIsNoTrace();
  causes();
  crashTrialWords();
  ssrsOff();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
