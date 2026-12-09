// ConsoleOut.cpp: see ConsoleOut.h

#include "ConsoleOut.h"
#include "../platform/Platform.h"
#include <string.h>

// How long without anything being read before the answer is dropped, and how long a whole answer may take
static const uint32_t IDLE_STALL_MS = 1000UL;
static const uint32_t IDLE_ANSWER_MS = 15000UL;
static const uint32_t BUSY_STALL_MS = 100UL;
static const uint32_t BUSY_ANSWER_MS = 300UL;

static bool mayWait = true;
static bool dropped = false;
static uint32_t startedAt = 0;
static void (*beforeAnswer)() = nullptr;

void consoleSetBeforeAnswer(void (*hook)()) {
  beforeAnswer = hook;
}

bool consoleDropped() {
  return dropped;
}

void consoleStart(bool idle) {
  mayWait = idle;
  dropped = false;
  startedAt = millis();
  if (beforeAnswer) {
    beforeAnswer();   // with the limits of this answer: the end of the line of the journal is written as a part of it
    dropped = false;
    startedAt = millis();
  }
}

void consolePrint(const char *text) {
  size_t left = strlen(text);
  uint32_t progressAt = millis();

  while (left > 0 && !dropped) {
    platformTrace(TRACE_USB_ROOM);   // each call of the USB is traced: a restart by the watchdog says which one did not return
    const int room = Serial.availableForWrite();
    if (room > 0) {
      const size_t size = (size_t)room < left ? (size_t)room : left;   // never more than fits: the write cannot wait
      platformTrace(TRACE_USB_WRITE);
      Serial.write((const uint8_t *)text, size);
      text += size;
      left -= size;
      progressAt = millis();
    } else if ((uint32_t)(millis() - progressAt) >= (mayWait ? IDLE_STALL_MS : BUSY_STALL_MS)) {
      dropped = true;
    } else {
      platformTrace(TRACE_USB_FLUSH);
      Serial.flush();   // sends what is in the buffer, does not wait
    }
    if ((uint32_t)(millis() - startedAt) >= (mayWait ? IDLE_ANSWER_MS : BUSY_ANSWER_MS)) {
      dropped = true;
    } else if (mayWait) {
      platformWatchdogKick();
    }
  }
  platformTrace(TRACE_CONSOLE);
}

void consolePrintln(const char *text) {
  consolePrint(text);
#ifdef ARDUINO_STUB
  consolePrint("\n");
#else
  consolePrint("\r\n");
#endif
}
