// Crc32: the checksum of the files of the ESP32 (the one of zip and Ethernet: the page and Python have it too)
#pragma once
#include <stddef.h>
#include <stdint.h>

// before: what the bytes already counted gave, to go on from there
inline uint32_t crc32(const uint8_t *bytes, size_t size, uint32_t before = 0) {
  static const uint32_t HALF_BYTE[16] = {0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                         0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
  uint32_t crc = ~before;
  for (size_t i = 0; i < size; i++) {
    crc ^= bytes[i];
    crc = (crc >> 4) ^ HALF_BYTE[crc & 0x0F];
    crc = (crc >> 4) ^ HALF_BYTE[crc & 0x0F];
  }
  return ~crc;
}
