// flash_image: a sketch that reads and writes the data flash (EEPROM) of the machine as it is, block by block, for tools/mapping/flash_image.py.
// It takes the place of the firmware while a layout is converted on the PC (tools/mapping/journal_migrate.py): the firmware of before
// writes nothing after the image was read, and the one of after never sees the old layout. By itself it writes NOTHING.
//   pio run -e flash_image, then its firmware.bin goes to the R4 through the bridge like any other (docs/DOCUMENTATION.md)
//
// One command per line, of 39 characters at most (the limit of the bridge). Any other line is ignored: the bridge sends the weights of
// the scale and asks the journal by itself.
//   v                   VERSION flash_image
//   dump <block>        the 1024 bytes of a block (0..7): 32 lines "DATA <address> <64 hex digits>", then "SUM <block> <crc32>"
//   f <offset> <hex>    16 bytes of the block being prepared in RAM (offset 000..3f0, in hexadecimal): "OK f <offset>"
//   burn <block> <crc>  writes the prepared block, if it is complete and has this CRC-32, then reads it back: "OK burn <block>"
#include <Arduino.h>
#include <stdarg.h>
#include <string.h>
#include "../../src/common/config/Pins.h"
#include "../../src/core/storage/Flash.h"

static const char VERSION[] = "COFFEE_VERSION=flash_image";   // the bridge reads it in the file, the command v gives what follows the =
static const uint16_t PIECE = 16;                             // bytes in a line f
static const uint16_t PIECES = FLASH_BLOCK_BYTES / PIECE;

static uint8_t prepared[FLASH_BLOCK_BYTES];
static bool received[PIECES];   // the pieces of the block that came: a line lost on the way is never burnt as something else
static char line[48];
static uint8_t lineLength = 0;

// CRC-32 of zlib (binascii.crc32 of the PC)
static uint32_t crc32(const uint8_t *data, uint16_t size) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (uint16_t i = 0; i < size; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320UL : crc >> 1;
    }
  }
  return ~crc;
}

static void print(const char *format, ...) {
  char text[96];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof(text), format, args);
  va_end(args);
  Serial.println((const char *)text);
}

static void dump(int block) {
  static uint8_t bytes[FLASH_BLOCK_BYTES];
  flashGet(block * FLASH_BLOCK_BYTES, bytes, sizeof(bytes));
  for (int from = 0; from < FLASH_BLOCK_BYTES; from += 32) {
    char hex[65];
    for (int i = 0; i < 32; i++) {
      snprintf(hex + 2 * i, 3, "%02x", bytes[from + i]);
    }
    print("DATA %04x %s", block * FLASH_BLOCK_BYTES + from, hex);
  }
  print("SUM %d %08lx", block, (unsigned long)crc32(bytes, sizeof(bytes)));
}

static int hexDigit(char c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static void fill(const char *text) {   // "<3 digits> <32 digits>"
  if (strlen(text) != 3 + 1 + 2 * PIECE || text[3] != ' ') {
    print("ERR f");
    return;
  }
  int offset = 0;
  for (uint8_t i = 0; i < 3; i++) {
    offset = hexDigit(text[i]) < 0 ? FLASH_BLOCK_BYTES : offset * 16 + hexDigit(text[i]);
  }
  if (offset >= FLASH_BLOCK_BYTES || offset % PIECE != 0) {
    print("ERR f");
    return;
  }
  uint8_t bytes[PIECE];
  for (uint16_t i = 0; i < PIECE; i++) {
    const int high = hexDigit(text[4 + 2 * i]), low = hexDigit(text[5 + 2 * i]);
    if (high < 0 || low < 0) {
      print("ERR f");
      return;
    }
    bytes[i] = (uint8_t)(high * 16 + low);
  }
  memcpy(prepared + offset, bytes, PIECE);
  received[offset / PIECE] = true;
  print("OK f %03x", offset);
}

static void burn(int block, uint32_t crc) {
  bool complete = true;
  for (uint16_t i = 0; i < PIECES; i++) {
    complete = complete && received[i];
    received[i] = false;   // each block is sent whole
  }
  if (!complete || crc32(prepared, sizeof(prepared)) != crc) {
    print("ERR burn %d: the block did not come whole, nothing written", block);
    return;
  }
  flashWrite(block * FLASH_BLOCK_BYTES, prepared, FLASH_BLOCK_BYTES);
  for (int i = 0; i < FLASH_BLOCK_BYTES; i++) {
    if (flashRead(block * FLASH_BLOCK_BYTES + i) != prepared[i]) {
      print("ERR burn %d: not written as asked", block);
      return;
    }
  }
  print("OK burn %d", block);
}

static void run(const char *text) {
  int block;
  unsigned long crc;
  char extra;
  if (strcmp(text, "v") == 0) {
    print("VERSION %s", strchr(VERSION, '=') + 1);
  } else if (sscanf(text, "dump %d%c", &block, &extra) == 1 && block >= 0 && block < 8) {
    dump(block);
  } else if (strncmp(text, "f ", 2) == 0) {
    fill(text + 2);
  } else if (sscanf(text, "burn %d %8lx%c", &block, &crc, &extra) == 2 && block >= 0 && block < 8) {
    burn(block, (uint32_t)crc);
  }
}

void setup() {
  // The machine is at rest whatever happens here: the heater, the pump and the valve are off, and nothing below switches them
  for (const uint8_t pin : {(uint8_t)PIN_HEATER_RELAY, (uint8_t)PIN_PUMP_RELAY, (uint8_t)PIN_VALVE_RELAY}) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }
  Serial.begin(115200);
}

void loop() {
  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      if (lineLength < sizeof(line) - 1) {
        line[lineLength++] = c;
      }
      continue;
    }
    line[lineLength] = '\0';
    lineLength = 0;
    run(line);
  }
}
