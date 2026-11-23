/*
  MirrorProtocol: how a screen is sent to the PC, with no Arduino in it (tested on the PC: test/run.sh).

  A "mirror" screen draws into a frame buffer and sends the part that changed over the serial line, in packets that are mixed with the
  ordinary text of the program (the log lines). A packet is a rectangle of RGB565 pixels:

      00 4D 49 52 | 'F' | x (2) | y (2) | w (2) | h (2) | w * h pixels of 2 bytes | CRC (2)

  Everything is little-endian. The pixels are the RGB565 words of the frame buffer, row by row. The CRC is CRC-16/MODBUS over everything
  after the 4 magic bytes (type, rectangle, pixels). The magic starts with a NUL byte, which never appears in the text lines, so the PC
  tells the text from the packets without any length prefix: it reads text up to a NUL, then expects "MIR" and a whole packet.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mirror {

static const uint8_t MAGIC[4] = {0x00, 'M', 'I', 'R'};
static const uint8_t TYPE_RECT = 'F';
static const size_t HEADER_LENGTH = 13;   // magic (4), type (1), x, y, w, h (8)
static const size_t CRC_LENGTH = 2;

// CRC-16/MODBUS (initial value 0xFFFF, reflected polynomial 0xA001); pass the previous result as crc to continue over more data
uint16_t crc16(const uint8_t *data, size_t length, uint16_t crc = 0xFFFF);

// Writes the 13 bytes of the header of a rectangle packet into out (which must hold HEADER_LENGTH bytes); returns HEADER_LENGTH
size_t writeHeader(uint8_t *out, uint16_t x, uint16_t y, uint16_t w, uint16_t h);

// The size of a whole packet for a w x h rectangle
inline size_t packetLength(uint16_t w, uint16_t h) { return HEADER_LENGTH + (size_t)w * h * 2 + CRC_LENGTH; }

// A rectangle of pixels, first and last included. Empty when x1 < x0 or y1 < y0.
struct Rect {
  int16_t x0 = 0, y0 = 0, x1 = -1, y1 = -1;
  bool empty() const { return x1 < x0 || y1 < y0; }
  int16_t width() const { return empty() ? 0 : (int16_t)(x1 - x0 + 1); }
  int16_t height() const { return empty() ? 0 : (int16_t)(y1 - y0 + 1); }
  void clear() { x0 = 0; y0 = 0; x1 = -1; y1 = -1; }
  void addPoint(int16_t x, int16_t y);
  void addRect(int16_t x, int16_t y, int16_t w, int16_t h);   // a w x h rectangle at (x, y); nothing if w or h <= 0
  void clip(int16_t screenWidth, int16_t screenHeight);       // keeps what is inside the screen
};

// The bounding box of the pixels that differ between two RGB565 buffers of the same width, looking only inside search.
// Returns false (and leaves box empty) if they are the same there.
bool differenceBox(const uint16_t *a, const uint16_t *b, uint16_t width, const Rect &search, Rect &box);

}  // namespace mirror
