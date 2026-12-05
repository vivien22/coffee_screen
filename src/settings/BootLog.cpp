// BootLog.cpp: see BootLog.h

#include "BootLog.h"
#include "Flash.h"
#include "../platform/Platform.h"
#include "../drivers/ConsoleOut.h"
#include <EEPROM.h>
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
    default: return "other (reset button, upload)";
  }
}

// The signature, the causes and the traces as they are in the EEPROM; an area never written is an empty log (0 = no start)
static void load(uint8_t *image) {
  for (uint8_t i = 0; i < IMAGE_SIZE; i++) {
    image[i] = EEPROM.read(BOOT_LOG_ADDRESS + i);
  }
  if (image[0] != MAGIC) {
    memset(image, 0, IMAGE_SIZE);
    image[0] = MAGIC;
  }
}

void bootLogRecord(uint8_t cause, uint8_t trace) {
  uint8_t image[IMAGE_SIZE];
  load(image);
  uint8_t *causes = image + 1, *traces = image + 1 + BOOT_LOG_COUNT;
  memmove(causes + 1, causes, BOOT_LOG_COUNT - 1);   // the oldest one goes
  memmove(traces + 1, traces, BOOT_LOG_COUNT - 1);
  causes[0] = cause;
  traces[0] = trace;
  flashWrite(BOOT_LOG_ADDRESS, image, sizeof(image));
}

// " (in <step>, last command <letter>)"
static void printTrace(uint8_t trace) {
  static const char *const STEPS[] = {"?", "console", "inputs", "extraction", "dimmer", "flash", "probe", "heater", "screen",
                                      "usb room", "usb write", "usb flush", "journal read"};
  static const char *const COMMANDS[] = {"none", "j", "s", "p"};
  const uint8_t step = trace & 0x0F, command = trace >> 4;
  char text[48];
  snprintf(text, sizeof(text), " (in %s, last command %s)", step < sizeof(STEPS) / sizeof(STEPS[0]) ? STEPS[step] : "?", command < 4 ? COMMANDS[command] : "?");
  consolePrint((const char *)text);
}

void bootLogPrint() {
  uint8_t image[IMAGE_SIZE];
  load(image);
  consolePrint("BOOT");
  for (uint8_t i = 0; i < BOOT_LOG_COUNT && image[1 + i] != 0 && image[1 + i] != 0xFF; i++) {
    consolePrint(i == 0 ? " " : ", ");
    consolePrint(nameOf(image[1 + i]));
    if (image[1 + i] == RESET_WATCHDOG) {
      printTrace(image[1 + BOOT_LOG_COUNT + i]);
    }
  }
  consolePrintln("");
}
