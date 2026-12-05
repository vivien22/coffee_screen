// BootLog.cpp: see BootLog.h

#include "BootLog.h"
#include "Flash.h"
#include "../platform/Platform.h"
#include <EEPROM.h>
#include <stdio.h>
#include <string.h>

static const uint8_t MAGIC = 0xB7;

static const char *nameOf(uint8_t cause) {
  switch (cause) {
    case RESET_POWER_ON: return "power-on";
    case RESET_LOW_VOLTAGE: return "low voltage";
    case RESET_WATCHDOG: return "watchdog";
    case RESET_SOFTWARE: return "software";
    default: return "other (reset button, upload)";
  }
}

// The signature and the codes as they are in the EEPROM; an area never written is an empty log (0 = no start)
static void load(uint8_t *image) {
  for (uint8_t i = 0; i <= BOOT_LOG_COUNT; i++) {
    image[i] = EEPROM.read(BOOT_LOG_ADDRESS + i);
  }
  if (image[0] != MAGIC) {
    memset(image, 0, BOOT_LOG_COUNT + 1);
    image[0] = MAGIC;
  }
}

void bootLogRecord(uint8_t cause) {
  uint8_t image[BOOT_LOG_COUNT + 1];
  load(image);
  memmove(image + 2, image + 1, BOOT_LOG_COUNT - 1);   // the oldest one goes
  image[1] = cause;
  flashWrite(BOOT_LOG_ADDRESS, image, sizeof(image));
}

void bootLogPrint() {
  uint8_t image[BOOT_LOG_COUNT + 1];
  load(image);
  Serial.print("BOOT");
  for (uint8_t i = 1; i <= BOOT_LOG_COUNT && image[i] != 0 && image[i] != 0xFF; i++) {
    Serial.print(i == 1 ? " " : ", ");
    Serial.print(nameOf(image[i]));
  }
  Serial.println("");
}
