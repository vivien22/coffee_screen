// DisplayGraph.cpp: the graph of the pressure on the result screen (see drawPressureGraph() in Display.h).
//
// Integers only: a drawing with the floating point of a distance per pixel took 32 ms on the board (measured 2026-12-23). The line is
// what a round pen of GRAPH_PEN_RADIUS leaves. Each column of pixels is cut into SUBCOLUMNS; in each of these the pen covers ONE
// interval of heights, from the lowest to the highest point it reaches, and a pixel takes the color of the line in proportion to the part
// of it that these intervals cover.

#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

static const int16_t SUBCOLUMNS = 4;       // in a pixel
static const int16_t HEIGHT_UNIT = 16;     // the heights are in 1/16 of a pixel, over the bottom of the graph
static const int16_t FULL_COVER = SUBCOLUMNS * HEIGHT_UNIT;   // a pixel wholly under the pen
static const int16_t NO_HEIGHT = -1;       // out of the curve: before its start, or in the room of its tail

// The pen, a disc of 1 px of radius: half its height (1/16 px) at 0, 1/4, 1/2, 3/4 and 1 px from its middle
static const int16_t PEN_REACH = SUBCOLUMNS;
static const uint8_t PEN_HALF_HEIGHT[PEN_REACH + 1] = {16, 15, 14, 11, 0};

// The graph is drawn strip by strip, each one a window of the screen: the cover of the whole graph would take 5 KB of the stack
static const int16_t STRIP_WIDTH = 20;
static_assert(GRAPH_WIDTH % STRIP_WIDTH == 0, "the strips make the whole width");
static_assert(GRAPH_X == COMPACT_ZONE_X, "nothing to erase on the left of the graph, and nothing of it left when its zone is erased");

// The height of the curve in the middle of a subcolumn (counted from the left edge of the graph), between the two samples around it.
// The first sample is at the left edge, the one of index total - 1 at the right edge.
static int16_t curveHeight(const uint8_t *tenths, uint16_t count, uint16_t total, int16_t subcolumn) {
  if (subcolumn < 0) {
    return NO_HEIGHT;
  }
  const int32_t scale = 2L * SUBCOLUMNS * GRAPH_WIDTH;
  const int32_t position = (2L * subcolumn + 1) * (total - 1);   // in samples, times scale
  const uint16_t index = (uint16_t)(position / scale);
  if (index + 1 >= count) {
    return NO_HEIGHT;
  }

  const int32_t part = position % scale;
  const uint8_t top = GRAPH_MAX_BAR * 10;
  const int32_t from = tenths[index] < top ? tenths[index] : top;
  const int32_t to = tenths[index + 1] < top ? tenths[index + 1] : top;
  return (int16_t)((from * (scale - part) + to * part) * (GRAPH_PIXELS_PER_BAR * HEIGHT_UNIT) / (10 * scale));
}

// The cover of the pixels of a strip by the line, row 0 at the bottom
static void coverStrip(const uint8_t *tenths, uint16_t count, uint16_t total, int16_t left, uint8_t cover[GRAPH_HEIGHT][STRIP_WIDTH]) {
  // The curve under the strip, and as far as the pen reaches on each side of it
  static const int16_t STRIP_SUBCOLUMNS = STRIP_WIDTH * SUBCOLUMNS;
  int16_t heights[STRIP_SUBCOLUMNS + 2 * PEN_REACH];
  for (int16_t i = 0; i < STRIP_SUBCOLUMNS + 2 * PEN_REACH; i++) {
    heights[i] = curveHeight(tenths, count, total, left * SUBCOLUMNS + i - PEN_REACH);
  }

  for (int16_t sub = 0; sub < STRIP_SUBCOLUMNS; sub++) {
    // The interval the pen covers in this subcolumn
    int16_t low = GRAPH_HEIGHT * HEIGHT_UNIT, high = 0;
    for (int16_t offset = -PEN_REACH; offset <= PEN_REACH; offset++) {
      const int16_t height = heights[sub + PEN_REACH + offset];
      if (height == NO_HEIGHT) {
        continue;
      }
      const int16_t half = PEN_HALF_HEIGHT[offset < 0 ? -offset : offset];
      low = min(low, (int16_t)(height - half));
      high = max(high, (int16_t)(height + half));
    }
    low = max(low, (int16_t)0);
    high = min(high, (int16_t)(GRAPH_HEIGHT * HEIGHT_UNIT));

    // Its part of each pixel
    for (int16_t row = low / HEIGHT_UNIT; row * HEIGHT_UNIT < high; row++) {
      const int16_t bottom = max(low, (int16_t)(row * HEIGHT_UNIT));
      const int16_t top = min(high, (int16_t)((row + 1) * HEIGHT_UNIT));
      cover[row][sub / SUBCOLUMNS] += (uint8_t)(top - bottom);
    }
  }
}

void drawPressureGraph(const uint8_t *tenths, uint16_t count, uint16_t total, bool eraseAround) {
  if (eraseAround) {
    // What the place held (either layout of the top of the screen) and the graph does not cover: above, on the right, below. The graph
    // itself is opaque: nothing is erased under it.
    const int16_t zoneRight = COMPACT_ZONE_X + COMPACT_ZONE_WIDTH, zoneBottom = COMPACT_ZONE_Y + COMPACT_ZONE_HEIGHT;
    eraseZone(COMPACT_ZONE_X, COMPACT_ZONE_Y, COMPACT_ZONE_WIDTH, GRAPH_Y - COMPACT_ZONE_Y);
    eraseZone(GRAPH_X + GRAPH_WIDTH, GRAPH_Y, zoneRight - GRAPH_X - GRAPH_WIDTH, GRAPH_HEIGHT);
    eraseZone(COMPACT_ZONE_X, GRAPH_Y + GRAPH_HEIGHT, COMPACT_ZONE_WIDTH, zoneBottom - GRAPH_Y - GRAPH_HEIGHT);
  }

  static const uint8_t LEVELS = 16;   // of mixColors()
  uint16_t lineColors[LEVELS + 1];    // the line over the background
  for (uint8_t level = 0; level <= LEVELS; level++) {
    lineColors[level] = mixColors(COLOR_BG, COLOR_ICON, level);
  }
  const uint16_t dotColor = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_DOTS_LEVEL);
  const int16_t dottedRow = GRAPH_DOTTED_BAR * GRAPH_PIXELS_PER_BAR - 1;   // the row whose top is at that pressure

  screen().startWrite();
  for (int16_t left = 0; left < GRAPH_WIDTH; left += STRIP_WIDTH) {
    uint8_t cover[GRAPH_HEIGHT][STRIP_WIDTH] = {};
    coverStrip(tenths, count, total, left, cover);

    screen().setAddrWindow(GRAPH_X + left, GRAPH_Y, STRIP_WIDTH, GRAPH_HEIGHT);
    for (int16_t row = GRAPH_HEIGHT - 1; row >= 0; row--) {   // from the top of the window
      uint16_t line[STRIP_WIDTH];
      for (int16_t x = 0; x < STRIP_WIDTH; x++) {
        const uint8_t level = (uint8_t)((cover[row][x] * LEVELS + FULL_COVER / 2) / FULL_COVER);
        const bool dot = row == dottedRow && ((left + x) & 2) == 0;   // 2 px on, 2 px off
        line[x] = dot ? mixColors(dotColor, COLOR_ICON, level) : lineColors[level];
      }
      screen().pushPixels(line, STRIP_WIDTH);
    }
  }
  screen().endWrite();
}
