// BootLog.cpp: see BootLog.h

#include "BootLog.h"
#include "Flash.h"
#include "../../hw/platform/Platform.h"
#include "../../hw/platform/ConsoleOut.h"
#include <stdio.h>
#include <string.h>

static const uint8_t MAGIC = 0xB8;
static const uint8_t IMAGE_SIZE = 1 + 2 * BOOT_LOG_COUNT;

static const char *nameOf(uint8_t cause) {
  switch (cause) {
    case RESET_POWER_ON: return "power-on";
    case RESET_LOW_VOLTAGE: return "low voltage";
    case RESET_WATCHDOG: return "watchdog";
    case RESET_SOFTWARE: return "software";
    case RESET_CRASH: return "crash";
    default: return "other (reset button, upload)";
  }
}

// The signature, the causes and the traces as they are in the EEPROM; an area never written is an empty log (0 = no start)
static void load(uint8_t *image) {
  for (uint8_t i = 0; i < IMAGE_SIZE; i++) {
    image[i] = flashRead(BOOT_LOG_ADDRESS + i);
  }
  if (image[0] != MAGIC) {
    memset(image, 0, IMAGE_SIZE);
    image[0] = MAGIC;
  }
}

// The start of this run, kept here until bootLogWrite(): RAM, lost with the start itself if the board resets again before
static bool pending = false;
static uint8_t pendingCause = 0, pendingTrace = 0;

// The log as it is in the EEPROM, with the start that waits put first
static void image(uint8_t *bytes) {
  load(bytes);
  if (!pending) {
    return;
  }
  uint8_t *causes = bytes + 1, *traces = bytes + 1 + BOOT_LOG_COUNT;
  memmove(causes + 1, causes, BOOT_LOG_COUNT - 1);   // the oldest one goes
  memmove(traces + 1, traces, BOOT_LOG_COUNT - 1);
  causes[0] = pendingCause;
  traces[0] = pendingTrace;
}

void bootLogRecord(uint8_t cause, uint8_t trace) {
  if (pending) {
    bootLogWrite();   // never on the board (a start empties the RAM); the tests start several machines in a row
  }
  pending = true;
  pendingCause = cause;
  pendingTrace = trace;
}

bool bootLogPending() {
  return pending;
}

bool bootLogWrite() {
  if (!pending) {
    return true;
  }
  uint8_t bytes[IMAGE_SIZE];
  image(bytes);
  pending = !flashWrite(BOOT_LOG_ADDRESS, bytes, sizeof(bytes)).written;   // not written: asked again (StorageScheduler::run())
  return !pending;
}

// " (in <step>, last command <letter>)"
typedef void (*Out)(const char *piece, void *context);

static void putTrace(uint8_t trace, Out out, void *context) {
  static const char *const STEPS[] = {"?", "console", "inputs", "extraction", "dimmer", "flash", "probe", "heater", "screen",
                                      "usb room", "usb write", "usb flush", "journal read"};
  static const char *const COMMANDS[] = {"none", "j", "s", "p"};
  const uint8_t step = trace & 0x0F, command = trace >> 4;
  char text[48];
  snprintf(text, sizeof(text), " (in %s, last command %s)", step < sizeof(STEPS) / sizeof(STEPS[0]) ? STEPS[step] : "?", command < 4 ? COMMANDS[command] : "?");
  out(text, context);
}

// Piece by piece: the whole line is too long for the stack of the R4
static void putLog(Out out, void *context) {
  uint8_t bytes[IMAGE_SIZE];
  image(bytes);
  out("BOOT", context);
  for (uint8_t i = 0; i < BOOT_LOG_COUNT && bytes[1 + i] != 0 && bytes[1 + i] != 0xFF; i++) {
    out(i == 0 ? " " : ", ", context);
    out(nameOf(bytes[1 + i]), context);
    if (bytes[1 + i] == RESET_WATCHDOG) {
      putTrace(bytes[1 + BOOT_LOG_COUNT + i], out, context);
    }
  }
}

void bootLogPrint() {
  putLog([](const char *piece, void *) { consolePrint(piece); }, nullptr);
  consolePrintln("");
}

struct TextOut {
  char *text;
  size_t size;
};

void bootLogText(char *text, size_t size) {
  text[0] = '\0';
  TextOut to = {text, size};
  putLog([](const char *piece, void *context) {
    TextOut &out = *static_cast<TextOut *>(context);
    const size_t used = strlen(out.text);
    snprintf(out.text + used, out.size - used, "%s", piece);
  }, &to);
}
