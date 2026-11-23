// MirrorDisplay.cpp: see MirrorDisplay.h

#include "MirrorDisplay.h"
#include <esp_heap_caps.h>
#include <string.h>

using namespace mirror;

MirrorDisplay::MirrorDisplay(int16_t width, int16_t height) : Adafruit_GFX(width, height) {}

MirrorDisplay::~MirrorDisplay() {
  free(buffer_);
  free(sent_);
  free(packet_);
}

// The PSRAM when there is one (8 MB on the N16R8 boards), the internal memory otherwise
void *MirrorDisplay::allocate(size_t size) {
  void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p != nullptr) {
    inPsram_ = true;
    return p;
  }
  inPsram_ = false;
  return heap_caps_malloc(size, MALLOC_CAP_8BIT);
}

bool MirrorDisplay::begin() {
  const size_t pixels = (size_t)WIDTH * HEIGHT;
  packetSize_ = packetLength(WIDTH, HEIGHT);
  buffer_ = (uint16_t *)allocate(pixels * 2);
  sent_ = (uint16_t *)allocate(pixels * 2);
  packet_ = (uint8_t *)allocate(packetSize_);
  if (buffer_ == nullptr || sent_ == nullptr || packet_ == nullptr) {
    free(buffer_); free(sent_); free(packet_);
    buffer_ = nullptr; sent_ = nullptr; packet_ = nullptr;
    return false;
  }
  memset(buffer_, 0, pixels * 2);
  memset(sent_, 0, pixels * 2);
  touched_.clear();
  fullRequested_ = true;
  return true;
}

void MirrorDisplay::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (buffer_ == nullptr || x < 0 || y < 0 || x >= _width || y >= _height) {
    return;
  }
  int16_t t;
  switch (getRotation()) {   // the same as GFXcanvas16
    case 1: t = x; x = (int16_t)(WIDTH - 1 - y); y = t; break;
    case 2: x = (int16_t)(WIDTH - 1 - x); y = (int16_t)(HEIGHT - 1 - y); break;
    case 3: t = x; x = y; y = (int16_t)(HEIGHT - 1 - t); break;
    default: break;
  }
  buffer_[(size_t)y * WIDTH + x] = color;
  touched_.addPoint(x, y);
}

void MirrorDisplay::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (buffer_ == nullptr || getRotation() != 0) {   // a rotated screen goes pixel by pixel
    for (int16_t j = 0; j < h; j++) {
      for (int16_t i = 0; i < w; i++) {
        drawPixel((int16_t)(x + i), (int16_t)(y + j), color);
      }
    }
    return;
  }
  Rect r;
  r.addRect(x, y, w, h);
  r.clip(WIDTH, HEIGHT);
  if (r.empty()) {
    return;
  }
  for (int16_t j = r.y0; j <= r.y1; j++) {
    uint16_t *row = buffer_ + (size_t)j * WIDTH;
    for (int16_t i = r.x0; i <= r.x1; i++) {
      row[i] = color;
    }
  }
  touched_.addRect(r.x0, r.y0, r.width(), r.height());
}

void MirrorDisplay::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
  fillRect(x, y, w, 1, color);
}

void MirrorDisplay::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
  fillRect(x, y, 1, h, color);
}

void MirrorDisplay::fillScreen(uint16_t color) {
  fillRect(0, 0, _width, _height, color);
}

// Builds the packet of the rectangle (header, pixels row by row, CRC) in one buffer and writes it with ONE call: a write is atomic on
// the USB serial line, so the log lines printed by other tasks cannot get into the middle of it.
bool MirrorDisplay::sendRect(const Rect &box) {
  const uint16_t w = (uint16_t)box.width(), h = (uint16_t)box.height();
  size_t n = writeHeader(packet_, (uint16_t)box.x0, (uint16_t)box.y0, w, h);
  for (int16_t y = box.y0; y <= box.y1; y++) {
    const uint16_t *row = buffer_ + (size_t)y * WIDTH + box.x0;
    for (uint16_t i = 0; i < w; i++) {
      packet_[n++] = (uint8_t)row[i];
      packet_[n++] = (uint8_t)(row[i] >> 8);
    }
  }
  const uint16_t crc = crc16(packet_ + 4, n - 4);
  packet_[n++] = (uint8_t)crc;
  packet_[n++] = (uint8_t)(crc >> 8);
  const size_t written = Serial.write(packet_, n);
  if (written != n) {
    return false;   // the PC stopped reading: the picture will be sent again
  }
  for (int16_t y = box.y0; y <= box.y1; y++) {   // the viewer has it now
    memcpy(sent_ + (size_t)y * WIDTH + box.x0, buffer_ + (size_t)y * WIDTH + box.x0, (size_t)w * 2);
  }
  packets_++;
  bytes_ += n;
  return true;
}

bool MirrorDisplay::flush(bool full) {
  if (buffer_ == nullptr || !Serial) {   // no memory, or no PC has the port open
    return false;
  }
  const uint32_t now = millis();
  if (!full && !fullRequested_ && now - lastFlushMs_ < minIntervalMs_) {
    return false;
  }
  Rect box;
  if (full || fullRequested_) {
    box.addRect(0, 0, WIDTH, HEIGHT);
  } else {
    touched_.clip(WIDTH, HEIGHT);
    if (!differenceBox(buffer_, sent_, WIDTH, touched_, box)) {   // drawn again but the same: nothing to send
      touched_.clear();
      return false;
    }
  }
  lastFlushMs_ = now;
  if (!sendRect(box)) {
    fullRequested_ = true;   // be safe: send everything next time
    return false;
  }
  fullRequested_ = false;
  touched_.clear();
  return true;
}
