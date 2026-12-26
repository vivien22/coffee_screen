// ConsoleOut.cpp: see ConsoleOut.h

#include "ConsoleOut.h"
#include "Platform.h"
#include <string.h>

// The USB serial line
class UsbDestination : public ConsoleDestination {
  public:
    int room() override { return Serial.availableForWrite(); }
    void write(const uint8_t *text, size_t size) override { Serial.write(text, size); }
    void flush() override { Serial.flush(); }
};
static UsbDestination usb;
static ConsoleDestination *destination = &usb;

static bool mayWait = true;       // the budget in force: the one of "nothing runs" (else the short one of a pump that may run)
static uint32_t waitedMs = 0;     // what the pass has spent waiting for room in the USB buffer
static bool dropped = false;      // the budget is spent: what is printed is dropped, until the next pass (or an answer with more budget)
static bool lineOpen = false;     // the last character written did not end a line
static void (*beforeAnswer)() = nullptr;

#ifdef ARDUINO_STUB
static const char NEWLINE[] = "\n";
#else
static const char NEWLINE[] = "\r\n";
#endif

// The one place that writes. Never more than room(): the write cannot wait
static void send(const char *text, size_t size) {
  platformTrace(TRACE_USB_WRITE);
  destination->write((const uint8_t *)text, size);
  lineOpen = text[size - 1] != '\n';
}

void consoleSetDestination(ConsoleDestination *other) {
  destination = other != nullptr ? other : &usb;
}

static uint32_t budgetMs() {
  return mayWait ? CONSOLE_PASS_IDLE_MS : CONSOLE_PASS_BUSY_MS;
}

void consoleSetBeforeAnswer(void (*hook)()) {
  beforeAnswer = hook;
}

bool consoleDropped() {
  return dropped;
}

void consolePassStart(bool idle) {
  mayWait = idle;
  waitedMs = 0;
  dropped = false;
}

void consoleStart(bool idle) {
  mayWait = idle;
  dropped = waitedMs >= budgetMs();
  if (beforeAnswer) {
    beforeAnswer();   // with the limit of this answer: the end of the line of the journal is written as a part of it
  }
}

void consolePrint(const char *text) {
  size_t left = strlen(text);
  bool full = false;        // the buffer had no room at the last try
  uint32_t fullSince = 0;   // since then

  while (left > 0 && !dropped) {
    const uint32_t askedAt = millis();
    platformTrace(TRACE_USB_ROOM);   // each call of the USB is traced: a restart by the watchdog says which one did not return
    const int room = destination->room();

    if (room > 0) {
      if (full) {
        waitedMs += (uint32_t)(askedAt - fullSince);   // the wait that has just ended goes to the budget of the pass
        full = false;
      }
      const size_t size = (size_t)room < left ? (size_t)room : left;   // never more than fits: the write cannot wait
      send(text, size);
      text += size;
      left -= size;
      continue;
    }

    if (!full) {
      full = true;
      fullSince = askedAt;
    }
    const uint32_t waiting = (uint32_t)(millis() - fullSince);
    if (waitedMs + waiting >= budgetMs()) {
      waitedMs += waiting;
      dropped = true;   // this text, and all that the pass still prints
    } else {
      consoleFlush();
    }
  }
  platformTrace(TRACE_CONSOLE);
}

void consolePrintln(const char *text) {
  consolePrint(text);
  consolePrint(NEWLINE);
}

size_t consoleWriteNow(const char *text, size_t size) {
  platformTrace(TRACE_USB_ROOM);
  const int room = destination->room();
  if (room <= 0 || size == 0) {
    return 0;
  }
  const size_t now = (size_t)room < size ? (size_t)room : size;
  send(text, now);
  return now;
}

bool consoleWriteLineNow(const char *line) {
  if (dropped) {
    return false;   // the reader of this pass has stalled: not asked again
  }
  const size_t newline = sizeof(NEWLINE) - 1;
  const size_t length = strlen(line);
  platformTrace(TRACE_USB_ROOM);
  const bool fits = destination->room() >= (int)((lineOpen ? newline : 0) + length + newline);
  if (fits) {
    if (lineOpen) {
      send(NEWLINE, newline);
    }
    send(line, length);
    send(NEWLINE, newline);
  }
  platformTrace(TRACE_CONSOLE);
  return fits;
}

void consolePrintWholeLine(const char *line) {
  const uint32_t since = millis();
  while (!dropped && !consoleWriteLineNow(line)) {
    dropped = waitedMs + (uint32_t)(millis() - since) >= budgetMs();
    consoleFlush();
  }
  waitedMs += (uint32_t)(millis() - since);
  platformTrace(TRACE_CONSOLE);
}

void consoleFlush() {
  platformTrace(TRACE_USB_FLUSH);
  destination->flush();   // sends what is in the buffer, does not wait
}
