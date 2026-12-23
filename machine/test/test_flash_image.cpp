// tools/mapping/flash_image.cpp, the sketch that reads and writes the data flash for tools/mapping/flash_image.py: its answers, and that nothing is
// written but a block that came whole
#include "../tools/mapping/flash_image.cpp"
#include <EEPROM.h>
#include <string>
#include "TestSupport.h"

static std::string say(const std::string &text) {
  Serial.out.clear(); Serial.in += text + "\n"; loop();
  return Serial.out;
}

static std::string piece(int offset, const uint8_t *bytes) {
  char text[48]; int n = snprintf(text, sizeof(text), "f %03x ", offset);
  for (int i = 0; i < 16; i++) n += snprintf(text + n, sizeof(text) - n, "%02x", bytes[i]);
  return text;
}

static std::string burnLine(int block, uint32_t crc) {
  char text[48]; snprintf(text, sizeof(text), "burn %d %08lx", block, (unsigned long)crc);
  return text;
}

int main() {
  for (int i = 0; i < 8192; i++) EEPROM.mem[i] = (uint8_t)(i * 13 + i / 256);
  pins[PIN_HEATER_RELAY] = pins[PIN_PUMP_RELAY] = pins[PIN_VALVE_RELAY] = 1;
  setup();
  CHECK(!pins[PIN_HEATER_RELAY] && !pins[PIN_PUMP_RELAY] && !pins[PIN_VALVE_RELAY]);
  CHECK(crc32((const uint8_t *)"123456789", 9) == 0xCBF43926UL);   // the CRC-32 of zlib

  CHECK(say("v") == "VERSION flash_image\n");
  for (const char *other : {"w 36.4", "a 80", "j", "h", "", "s volume 20", "dump 8", "dump -1", "dump 1x", "burn 0"}) CHECK(say(other).empty());

  // a block read: 32 lines and its sum
  { const std::string text = say("dump 7"); CHECK(text.find("DATA 1c00 ") == 0 && text.find("\nDATA 1fe0 ") != std::string::npos);
    char sum[32]; snprintf(sum, sizeof(sum), "\nSUM 7 %08lx\n", (unsigned long)crc32(EEPROM.mem + 7168, 1024));
    CHECK(text.size() == 32 * 75 + 15 && text.find(sum) != std::string::npos);
    char first[8]; snprintf(first, sizeof(first), "%02x%02x", EEPROM.mem[7168], EEPROM.mem[7169]); CHECK(text.compare(10, 4, first) == 0); }

  // a block written: only its own bytes change, in one operation
  uint8_t wanted[1024], before[8192]; for (int i = 0; i < 1024; i++) wanted[i] = (uint8_t)(255 - i * 3);
  memcpy(before, EEPROM.mem, sizeof(before));
  const uint32_t crc = crc32(wanted, 1024);
  const auto send = [&](int skip) { for (int o = 0; o < 1024; o += 16) if (o != skip) { const std::string p = piece(o, wanted + o); CHECK(p.size() <= 39 && say(p).find("OK f ") == 0); } };
  CHECK(say(burnLine(0, crc)).find("ERR burn 0") == 0);                       // nothing came
  send(512); CHECK(say(burnLine(0, crc)).find("ERR burn 0") == 0);            // a piece is missing
  send(-1); CHECK(say(burnLine(0, crc ^ 1)).find("ERR burn 0") == 0);         // not the bytes that were sent
  for (const char *bad : {"f 3f1 00112233445566778899aabbccddeeff", "f 400 00112233445566778899aabbccddeeff", "f 000 00112233", "f 000 0011223344556677889gaabbccddeeff"})
    CHECK(say(bad) == "ERR f\n");
  CHECK(memcmp(before, EEPROM.mem, sizeof(before)) == 0 && EEPROM.blockOps == 0);
  send(-1); CHECK(say("w 12.3").empty());                                      // (the weights of the bridge come in between)
  CHECK(say(burnLine(0, crc)) == "OK burn 0\n" && EEPROM.blockOps == 1);
  CHECK(memcmp(EEPROM.mem, wanted, 1024) == 0 && memcmp(EEPROM.mem + 1024, before + 1024, 7168) == 0);
  // the data flash refuses the block: said
  for (int i = 0; i < 1024; i++) wanted[i] ^= 0x55;
  send(-1); EEPROM.refuses = true; CHECK(say(burnLine(3, crc32(wanted, 1024))).find("ERR burn 3") == 0); EEPROM.refuses = false;

  if (fails == 0) printf("ALL OK\n");
  return fails ? 1 : 0;
}
