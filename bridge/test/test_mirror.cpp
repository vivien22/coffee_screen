// Host test of the mirror protocol (lib/MirrorDisplay/src/MirrorProtocol.*): packets, CRC, rectangles, differences between two frames.
#include <cstdio>
#include <cstring>
#include "MirrorProtocol.h"

using namespace mirror;

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main() {
  // the CRC: the usual check value of CRC-16/MODBUS, and continued over two pieces
  const uint8_t digits[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  CHECK(crc16(digits, 9) == 0x4B37);
  CHECK(crc16(digits + 4, 5, crc16(digits, 4)) == 0x4B37);

  // the header: magic NUL "MIR", type, little-endian rectangle
  uint8_t h[HEADER_LENGTH];
  CHECK(writeHeader(h, 0x0102, 0x0304, 0x0050, 0x0020) == HEADER_LENGTH);
  const uint8_t expected[] = {0x00, 'M', 'I', 'R', 'F', 0x02, 0x01, 0x04, 0x03, 0x50, 0x00, 0x20, 0x00};
  CHECK(memcmp(h, expected, sizeof(expected)) == 0);
  CHECK(packetLength(240, 240) == 13 + 240 * 240 * 2 + 2);
  CHECK(packetLength(1, 1) == 13 + 2 + 2);

  // rectangles
  Rect r;
  CHECK(r.empty() && r.width() == 0 && r.height() == 0);
  r.addPoint(10, 20);
  CHECK(!r.empty() && r.width() == 1 && r.height() == 1);
  r.addPoint(5, 30);
  CHECK(r.x0 == 5 && r.x1 == 10 && r.y0 == 20 && r.y1 == 30 && r.width() == 6 && r.height() == 11);
  r.addRect(100, 50, 20, 10);   // 100..119, 50..59
  CHECK(r.x1 == 119 && r.y1 == 59 && r.x0 == 5 && r.y0 == 20);
  r.addRect(0, 0, 0, 5);        // nothing
  r.addRect(0, 0, 5, -1);       // nothing
  CHECK(r.x0 == 5 && r.y0 == 20);
  r.clip(110, 240);
  CHECK(r.x1 == 109 && r.y1 == 59);
  Rect outside; outside.addRect(300, 300, 10, 10); outside.clip(240, 240);
  CHECK(outside.empty());
  Rect negative; negative.addRect(-10, -10, 20, 20); negative.clip(240, 240);
  CHECK(negative.x0 == 0 && negative.y0 == 0 && negative.x1 == 9 && negative.y1 == 9);

  // differences between two frames
  static uint16_t a[16 * 16], b[16 * 16];
  memset(a, 0, sizeof(a)); memset(b, 0, sizeof(b));
  Rect all; all.addRect(0, 0, 16, 16);
  Rect box2;
  CHECK(!differenceBox(a, b, 16, all, box2) && box2.empty());
  b[3 * 16 + 4] = 1;
  b[9 * 16 + 11] = 2;
  CHECK(differenceBox(a, b, 16, all, box2) && box2.x0 == 4 && box2.x1 == 11 && box2.y0 == 3 && box2.y1 == 9);
  Rect search; search.addRect(0, 0, 8, 8);                 // only the first change is inside
  CHECK(differenceBox(a, b, 16, search, box2) && box2.x0 == 4 && box2.x1 == 4 && box2.y0 == 3 && box2.y1 == 3);
  Rect empty;
  CHECK(!differenceBox(a, b, 16, empty, box2));
  Rect far; far.addRect(12, 12, 4, 4);                      // a region without change
  CHECK(!differenceBox(a, b, 16, far, box2));

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
