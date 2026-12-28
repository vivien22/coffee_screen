// LogXiao.cpp: see LogXiao.h

#include "LogXiao.h"
#include <EventLog.h>
#include <esp_system.h>
#include "../Version.h"
#include "../core/storage/BootLog.h"

// 90 events, as on the bridge. The RTC memory is 8 KB, and the trace of the machine is there too (xiao_s3/PlatformXiao.cpp)
static const size_t EVENT_STORAGE_BYTES = 7216;
RTC_NOINIT_ATTR static uint32_t eventStorage[EVENT_STORAGE_BYTES / 4];

static EventLog events;
static SemaphoreHandle_t lock = nullptr;
static char starts[BOOT_LOG_TEXT_SIZE] = "";   // copied at the start: the log of the starts belongs to the main loop

void logBegin() {
  lock = xSemaphoreCreateMutex();
  bootLogText(starts, sizeof(starts));
  const bool kept = events.begin(eventStorage, sizeof(eventStorage));
  logEvent("Boot %u, firmware " FIRMWARE_VERSION "%s", (unsigned)events.boot(), kept ? "" : " (log was empty)");
}

void logEvent(const char *format, ...) {
  char text[EventLog::TEXT_SIZE + 24];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  if (lock == nullptr) {
    return;
  }
  xSemaphoreTake(lock, portMAX_DELAY);
  events.add(millis(), text);
  xSemaphoreGive(lock);
}

void addLogText(String &text) {
  text += "The last starts of the machine, the last one first (kept in flash):\n";
  text += starts;
  text += "\n\n";
  EventLog::Entry entry;
  char line[EventLog::TEXT_SIZE + 40];
  xSemaphoreTake(lock, portMAX_DELAY);
  snprintf(line, sizeof(line), "Boot %u, uptime %lu s, %lu events (%u kept)\n", (unsigned)events.boot(), (unsigned long)(millis() / 1000),
           (unsigned long)events.total(), (unsigned)events.size());
  text += line;
  for (size_t i = 0; i < events.size(); i++) {
    if (events.get(i, entry)) {
      snprintf(line, sizeof(line), "boot %u  %9.3f s  %s\n", (unsigned)entry.boot, entry.ms / 1000.0f, entry.text);
      text += line;
    }
  }
  xSemaphoreGive(lock);
}

class ScaleLogPrint : public Print {
  public:
    size_t write(uint8_t c) override {
      if (c == '\n') {
        line_[length_] = '\0';
        if (length_ > 0) {
          logEvent("scale: %s", line_);
        }
        length_ = 0;
      } else if (c != '\r' && length_ < sizeof(line_) - 1) {
        line_[length_++] = (char)c;
      }
      return 1;
    }

  private:
    char line_[EventLog::TEXT_SIZE - 8];
    size_t length_ = 0;
};

Print &scaleLogPrint() {
  static ScaleLogPrint print;
  return print;
}
