// MirrorProtocol.cpp: see MirrorProtocol.h

#include "MirrorProtocol.h"

namespace mirror {

uint16_t crc16(const uint8_t *data, size_t length, uint16_t crc) {
  for (size_t i = 0; i < length; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
  }
  return crc;
}

size_t writeHeader(uint8_t *out, uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
  for (size_t i = 0; i < 4; i++) {
    out[i] = MAGIC[i];
  }
  out[4] = TYPE_RECT;
  out[5] = (uint8_t)x; out[6] = (uint8_t)(x >> 8);
  out[7] = (uint8_t)y; out[8] = (uint8_t)(y >> 8);
  out[9] = (uint8_t)w; out[10] = (uint8_t)(w >> 8);
  out[11] = (uint8_t)h; out[12] = (uint8_t)(h >> 8);
  return HEADER_LENGTH;
}

void Rect::addPoint(int16_t x, int16_t y) {
  if (empty()) {
    x0 = x1 = x;
    y0 = y1 = y;
    return;
  }
  if (x < x0) x0 = x;
  if (x > x1) x1 = x;
  if (y < y0) y0 = y;
  if (y > y1) y1 = y;
}

void Rect::addRect(int16_t x, int16_t y, int16_t w, int16_t h) {
  if (w <= 0 || h <= 0) {
    return;
  }
  addPoint(x, y);
  addPoint((int16_t)(x + w - 1), (int16_t)(y + h - 1));
}

void Rect::clip(int16_t screenWidth, int16_t screenHeight) {
  if (empty()) {
    return;
  }
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 >= screenWidth) x1 = (int16_t)(screenWidth - 1);
  if (y1 >= screenHeight) y1 = (int16_t)(screenHeight - 1);
  if (empty()) {
    clear();
  }
}

bool differenceBox(const uint16_t *a, const uint16_t *b, uint16_t width, const Rect &search, Rect &box) {
  box.clear();
  if (search.empty()) {
    return false;
  }
  for (int16_t y = search.y0; y <= search.y1; y++) {
    const uint16_t *rowA = a + (size_t)y * width;
    const uint16_t *rowB = b + (size_t)y * width;
    int16_t first = -1, last = -1;
    for (int16_t x = search.x0; x <= search.x1; x++) {
      if (rowA[x] != rowB[x]) {
        if (first < 0) first = x;
        last = x;
      }
    }
    if (first >= 0) {
      box.addPoint(first, y);
      box.addPoint(last, y);
    }
  }
  return !box.empty();
}

}  // namespace mirror
