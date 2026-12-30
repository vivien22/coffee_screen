// DisplayGraph.cpp: the graph of the pressure, of an extraction that runs or of a result (see drawPressureGraph() in Display.h).
//
// Integers only: a drawing with the floating point of a distance per pixel took 32 ms on the board (measured 2026-12-23). The line is
// what a round pen of 1 px of radius leaves. Each column of pixels is cut into SUBCOLUMNS; in each of these the pen covers ONE
// interval of heights, from the lowest to the highest point it reaches, and a pixel takes the color of the line in proportion to the part
// of it that these intervals cover. The area of the setpoint is measured with the same subcolumns: each one is filled up to the
// height of its curve there.

#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

static const int16_t SUBCOLUMNS = 4;       // in a pixel
static const int16_t HEIGHT_UNIT = 16;     // the heights are in 1/16 of a pixel, over the bottom of the graph
static const int16_t FULL_COVER = SUBCOLUMNS * HEIGHT_UNIT;   // a pixel wholly under the pen
static const int16_t NO_HEIGHT = -1;       // out of the curve: before its start, or in the room of its tail
static const int16_t DOTTED_ROW = GRAPH_DOTTED_BAR * GRAPH_PIXELS_PER_BAR - 1;   // the row whose top is at that pressure

// The pen, a disc of 1 px of radius: half its height (1/16 px) at 0, 1/4, 1/2, 3/4 and 1 px from its middle
static const int16_t PEN_REACH = SUBCOLUMNS;
static const uint8_t PEN_HALF_HEIGHT[PEN_REACH + 1] = {16, 15, 14, 11, 0};

// The graph is drawn strip by strip, each one a window of the screen: the cover of the whole graph would take 5 KB of the stack. A narrow
// strip costs a few windows more and takes less of the stack (docs/DECISIONS.md, 2026-12-24)
static const int16_t STRIP_WIDTH = 8;
static_assert(GRAPH_WIDTH % STRIP_WIDTH == 0, "the strips make the whole width");
static_assert(2 * GRAPH_X + GRAPH_WIDTH == 240, "the graph is in the middle: the circle cuts as much on both sides");

// The height of the curve in the middle of a subcolumn (counted from the left edge of the graph), between the two samples around it.
// The first sample is at the left edge, the one of index total - 1 at the right edge.
// tenths, count: the pressures of the curve, or its setpoints.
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

// The cover of the pixels of a strip by the line, row 0 at the bottom. width: of the strip, STRIP_WIDTH at most
static void coverStrip(const PressureCurve &curve, int16_t left, int16_t width, uint8_t cover[GRAPH_HEIGHT][STRIP_WIDTH]) {
  // The curve under the strip, and as far as the pen reaches on each side of it
  const int16_t subcolumns = width * SUBCOLUMNS;
  int16_t heights[STRIP_WIDTH * SUBCOLUMNS + 2 * PEN_REACH];
  for (int16_t i = 0; i < subcolumns + 2 * PEN_REACH; i++) {
    heights[i] = curveHeight(curve.tenths, curve.count, curve.total, left * SUBCOLUMNS + i - PEN_REACH);
  }

  for (int16_t sub = 0; sub < subcolumns; sub++) {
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

// The area under the setpoints in one column of pixels: its height in each subcolumn, and the lowest and the highest of them, which settle
// most pixels at once (wholly in the area, or out of it)
struct AreaColumn {
  int16_t heights[SUBCOLUMNS];
  int16_t lowest, highest;
};

static void measureArea(const PressureCurve &curve, int16_t column, AreaColumn &area) {
  area.lowest = GRAPH_HEIGHT * HEIGHT_UNIT;
  area.highest = 0;
  for (int16_t sub = 0; sub < SUBCOLUMNS; sub++) {
    int16_t height = 0;   // nothing to fill: no setpoint in this extraction, or out of the curve
    if (curve.setpoints != nullptr) {
      height = max(curveHeight(curve.setpoints, curve.count, curve.total, column * SUBCOLUMNS + sub), (int16_t)0);
    }
    area.heights[sub] = height;
    area.lowest = min(area.lowest, height);
    area.highest = max(area.highest, height);
  }
}

// The part of a pixel of that column the area fills, 0 .. FULL_COVER
static int16_t areaCover(const AreaColumn &area, int16_t row) {
  const int16_t bottom = row * HEIGHT_UNIT;
  if (area.highest <= bottom) {
    return 0;
  }
  if (area.lowest >= bottom + HEIGHT_UNIT) {
    return FULL_COVER;
  }
  int16_t cover = 0;
  for (int16_t sub = 0; sub < SUBCOLUMNS; sub++) {
    cover += constrain(area.heights[sub] - bottom, 0, HEIGHT_UNIT);
  }
  return cover;
}

// How many pixels the circle of CONTENT_RADIUS cuts at each end of a row of the screen. In half pixels: the middle of the screen is between
// two of them. A clean edge: the pixels have their middle inside, or are not drawn at all.
static int16_t cutByCircle(int16_t y) {
  static const int32_t REACH = (int32_t)(4.0f * CONTENT_RADIUS * CONTENT_RADIUS);
  const int32_t dy = 2 * y - 239;
  int16_t cut = 0;
  while (cut < GRAPH_WIDTH / 2) {
    const int32_t dx = 2 * (GRAPH_X + cut) - 239;
    if (dx * dx + dy * dy <= REACH) {
      break;
    }
    cut++;
  }
  return cut;
}

// The column of pixels that holds a sample
static int16_t columnOf(uint16_t sample, uint16_t total) {
  return (int16_t)((int32_t)sample * GRAPH_WIDTH / (total - 1));
}

// The dot at the tip of a curve whose tail is still to come: a disc in the color of the digits, on the last sample. Lengths in 1/8 px, as
// for the dot of the arc (discCoverage()).
static const int16_t TIP_UNIT = 8;
static const int16_t TIP_RADIUS = GRAPH_DOT_SIZE * TIP_UNIT / 2;

struct TipDot {
  bool shown;
  int16_t x, y;   // its middle, from the left edge and from the bottom of the graph
};

static TipDot tipDot(const PressureCurve &curve) {
  if (GRAPH_DOT_SIZE == 0 || curve.count >= curve.total) {
    return {false, 0, 0};
  }
  const int32_t tenths = min(curve.tenths[curve.count - 1], (uint8_t)(GRAPH_MAX_BAR * 10));
  return {true, (int16_t)((int32_t)(curve.count - 1) * GRAPH_WIDTH * TIP_UNIT / (curve.total - 1)),
          (int16_t)(tenths * GRAPH_PIXELS_PER_BAR * TIP_UNIT / 10)};
}

// How much of a pixel the dot covers, 0 to 16
static uint8_t tipCover(const TipDot &tip, int16_t column, int16_t row) {
  if (!tip.shown) {
    return 0;
  }
  const int32_t dx = column * TIP_UNIT + TIP_UNIT / 2 - tip.x, dy = row * TIP_UNIT + TIP_UNIT / 2 - tip.y;
  return discCoverage(dx * dx + dy * dy, TIP_RADIUS);
}

void eraseUnderGraph() {
  eraseZone(GRAPH_X, GRAPH_Y + GRAPH_HEIGHT, GRAPH_WIDTH, GRAPH_DOT_REACH);
}

// The columns from 'start' up to 'end' (not included). under: the rows under 0 bar too, where a dot is or was
static void drawColumns(const PressureCurve &curve, int16_t start, int16_t end, bool under) {
  static const uint8_t LEVELS = 16;   // of mixColors()
  const uint16_t areaColor = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_AREA_LEVEL);
  uint16_t lineColors[LEVELS + 1];    // the line over the background...
  uint16_t areaColors[LEVELS + 1];    // ...and the edge of the area over it
  for (uint8_t level = 0; level <= LEVELS; level++) {
    lineColors[level] = mixColors(COLOR_BG, COLOR_ICON, level);
    areaColors[level] = mixColors(COLOR_BG, areaColor, level);
  }
  const uint16_t dotColor = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_DOTS_LEVEL);

  // The rows under 0 bar are drawn only where there is a dot, or where there was one
  const TipDot tip = tipDot(curve);
  const int16_t rows = GRAPH_HEIGHT + (tip.shown || under ? GRAPH_DOT_REACH : 0);

  int16_t cuts[GRAPH_HEIGHT + GRAPH_DOT_REACH];   // from the top
  for (int16_t i = 0; i < rows; i++) {
    cuts[i] = cutByCircle(GRAPH_Y + i);
  }

  screen().startWrite();
  for (int16_t left = start; left < end; left += STRIP_WIDTH) {
    const int16_t width = min((int16_t)(end - left), STRIP_WIDTH);
    uint8_t cover[GRAPH_HEIGHT][STRIP_WIDTH] = {};
    coverStrip(curve, left, width, cover);
    AreaColumn area[STRIP_WIDTH];
    for (int16_t x = 0; x < width; x++) {
      measureArea(curve, left + x, area[x]);
    }

    // One window for the rows of the same width: the whole strip, or a few rows where the circle cuts it. Every window is filled to its
    // end: the screen seems to lose the one that follows a window left unfinished (seen on the board, not in the tests).
    const auto firstOf = [&](int16_t i) { return max((int16_t)(cuts[i] - left), (int16_t)0); };
    const auto lastOf = [&](int16_t i) { return min((int16_t)(GRAPH_WIDTH - 1 - cuts[i] - left), (int16_t)(width - 1)); };
    int16_t windowEnd = 0;   // the row after the window
    for (int16_t i = 0; i < rows; i++) {   // from the top
      const int16_t row = GRAPH_HEIGHT - 1 - i;   // (under 0: only the dot goes there)
      const int16_t first = firstOf(i), last = lastOf(i);
      if (i == windowEnd) {
        do {
          windowEnd++;
        } while (windowEnd < rows && firstOf(windowEnd) == first && lastOf(windowEnd) == last);
        if (first <= last) {
          screen().openWindow(GRAPH_X + left + first, GRAPH_Y + i, last - first + 1, windowEnd - i);
        }
      }
      if (first > last) {
        continue;   // the whole row is beyond the circle
      }

      uint16_t line[STRIP_WIDTH];
      for (int16_t x = first; x <= last; x++) {
        // From the bottom to the top: the area, the dotted line (2 px on, 2 px off), the line, the dot at its tip
        const uint8_t filled = row < 0 ? 0 : (uint8_t)((areaCover(area[x], row) * LEVELS + FULL_COVER / 2) / FULL_COVER);
        const bool dot = row == DOTTED_ROW && ((left + x) & 2) == 0;
        const uint8_t level = row < 0 ? 0 : (uint8_t)((cover[row][x] * LEVELS + FULL_COVER / 2) / FULL_COVER);
        if (!dot && filled == 0) {
          line[x] = lineColors[level];
        } else {
          const uint16_t under = dot ? dotColor : areaColors[filled];
          line[x] = level == 0 ? under : mixColors(under, COLOR_ICON, level);
        }

        const uint8_t onTip = tipCover(tip, left + x, row);   // over all of them
        if (onTip > 0) {
          line[x] = mixColors(line[x], COLOR_TEXT, onTip);
        }
      }
      screen().pushPixels(line + first, last - first + 1);
    }
  }
  screen().endWrite();
}

// The same dots as drawColumns() puts there (2 px on, 2 px off), which draws over them without a change
void drawPressureGraphFrame() {
  const int16_t y = GRAPH_Y + GRAPH_HEIGHT - 1 - DOTTED_ROW;
  const int16_t cut = cutByCircle(y);
  const uint16_t dotColor = mixColors(COLOR_BG, COLOR_TEXT, GRAPH_DOTS_LEVEL);
  for (int16_t x = 0; x < GRAPH_WIDTH; x += 4) {
    const int16_t first = max(x, cut);
    const int16_t end = min((int16_t)(x + 2), (int16_t)(GRAPH_WIDTH - cut));
    if (first < end) {
      screen().fillRect(GRAPH_X + first, y, end - first, 1, dotColor);
    }
  }
}

void drawPressureGraph(const PressureCurve &curve, bool eraseAround, uint16_t drawn) {
  if (eraseAround) {
    // What the place held (the temperature row), whole: nothing of it depends on what the graph covers
    eraseZone(UNDER_NAME_X, UNDER_NAME_Y, UNDER_NAME_WIDTH, UNDER_NAME_HEIGHT);
  }

  // The columns to draw: all of them, or from the last sample drawn to the last one there is. The round end of the line reaches 1 px
  // further on each side, the dot more: the one of before is drawn over with what was under it, in the same windows as the new one.
  int16_t start = 0, end = GRAPH_WIDTH;
  if (drawn > 0) {
    const int16_t reach = max(GRAPH_DOT_REACH, 1);
    start = max((int16_t)(columnOf(drawn - 1, curve.total) - reach), (int16_t)0);
    end = min((int16_t)(columnOf(curve.count - 1, curve.total) + reach + 1), (int16_t)GRAPH_WIDTH);
  }
  drawColumns(curve, start, end, drawn > 0);
}

void drawPressureGraphColumns(const PressureCurve &curve, int16_t first, int16_t end) {
  drawColumns(curve, first, min(end, (int16_t)GRAPH_WIDTH), true);
}
