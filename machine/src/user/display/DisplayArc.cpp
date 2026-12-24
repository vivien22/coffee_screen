// DisplayArc.cpp: the progress arc around the screen (see Display.h), and the erasing of the zones of the fields that never touches it.

#include <math.h>
#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

// The progress arc (see Display.h). The center of the screen is at (120, 120) in pixel edges; a pixel is seen from its center.
static const float ARC_CENTER = 120.0f;
static const float ARC_TWO_PI = 6.2831853f;

// The pixels of the ring in the top right quarter of the screen, computed once by prepareArc(), in the dark: the floating point of every
// pixel is far too slow for a ring drawn while the machine runs. The three other quarters are its mirrors. In each row they follow each other.
static const uint8_t ARC_QUARTER_ROWS = 120;
static const uint16_t ARC_QUARTER_PIXELS = 1700;
static const uint8_t ARC_QUARTER_SEGMENTS = ARC_SEGMENTS / 4;
static const uint8_t ARC_ROW_MAX = 48;   // the longest row, near the top: 45 pixels
struct ArcRow {
  uint8_t first, count;   // first: from the middle of the screen
};
struct ArcPixel {
  uint8_t segment, opacity;   // the opacity from 1 to 15
};
// One object, private to this file: the functions below are the only ones that read or fill it.
struct ArcQuarter {
  ArcRow rows[ARC_QUARTER_ROWS];   // from the top of the screen
  ArcPixel pixels[ARC_QUARTER_PIXELS];
  uint16_t pixelCount = 0;
};
static ArcQuarter arcQuarter;

void prepareArc() {
  arcQuarter.pixelCount = 0;
  for (uint8_t row = 0; row < ARC_QUARTER_ROWS; row++) {
    ArcRow &r = arcQuarter.rows[row];
    r = {0, 0};
    const float dy = ARC_CENTER - (row + 0.5f);
    for (uint8_t x = 0; x < 120; x++) {
      const float dx = x + 0.5f;
      const float radius = sqrtf(dx * dx + dy * dy);
      const float coverage = min(radius - (ARC_OUTER_RADIUS - ARC_WIDTH), ARC_OUTER_RADIUS - radius) + 0.5f;   // smooth edges: 1 px wide ramp
      const uint8_t opacity = coverage <= 0.0f ? 0 : (uint8_t)(min(coverage, 1.0f) * ARC_BRIGHTNESS_PERCENT / 100.0f * 15.0f + 0.5f);
      if (opacity == 0 || arcQuarter.pixelCount == ARC_QUARTER_PIXELS) {
        continue;
      }
      if (r.count++ == 0) {
        r.first = x;
      }
      const uint8_t segment = (uint8_t)(atan2f(dx, dy) * ARC_SEGMENTS / ARC_TWO_PI);   // from 12 o'clock, clockwise
      arcQuarter.pixels[arcQuarter.pixelCount++] = {segment, opacity};
    }
  }
}

// The color of each of the 16 opacities of a pixel of the ring, for a look; brightness: from faint (0), or from nothing (ARC_GOING), to lit (255)
static void arcShades(ArcLook look, uint8_t brightness, uint16_t *shades) {
  const int32_t darkest = look == ARC_OFF || look == ARC_GOING ? 0 : ARC_TRACK_PERCENT;
  const int32_t percent = look == ARC_OFF ? 0 : darkest + (100 - darkest) * brightness / 255;
  for (uint8_t level = 0; level < 16; level++) {
    if (look == ARC_LIT) {
      shades[level] = BLEND_COLOR(level);
      continue;
    }
    // Each channel is mixed here: the 16 levels of BLEND_COLOR are too coarse for a faint color with smooth edges
    uint16_t color = 0;
    const uint8_t shifts[3] = {11, 5, 0};
    const uint8_t masks[3] = {0x1F, 0x3F, 0x1F};
    for (uint8_t c = 0; c < 3; c++) {
      const int32_t back = (COLOR_BG >> shifts[c]) & masks[c], icon = (COLOR_ICON >> shifts[c]) & masks[c];
      color |= (uint16_t)((back * 1500 + (icon - back) * level * percent + 750) / 1500) << shifts[c];
    }
    shades[level] = color;
  }
}

// The dot at the tip of the arc: a disc in the color of the digits, on the middle of the ring, with a contour of 1 px in the color of
// the faint circle, which keeps it apart from the lit arc. Lengths in 1/8 px: whole numbers for each pixel, and the dot does not
// tremble as it would with its middle rounded to a pixel (why it is not a mask kept in the flash).
static const int16_t DOT_UNIT = 8;
static const int16_t DOT_RADIUS = ARC_DOT_SIZE * DOT_UNIT / 2;
static const int16_t DOT_CONTOUR_RADIUS = DOT_RADIUS + DOT_UNIT;
static const uint8_t DOT_REACH = 2;   // the segments it touches on each side of its middle (5 px of 3 px each, its smooth edge included)
static_assert(ARC_DOT_SIZE >= 0 && ARC_DOT_SIZE <= ARC_WIDTH, "the dot stays inside the ring");

struct DotPlace {
  bool shown;
  int16_t x, y;   // its middle, from the top left corner of the screen
};

// The sine of a segment of the first quarter (0 to 90 degrees), right to 0.02 px on the ring. By hand: sinf() and cosf(), which nothing
// else uses, would add 4.5 KB to the flash.
static float quarterSine(uint8_t segment) {
  const float x = segment * ARC_TWO_PI / ARC_SEGMENTS, x2 = x * x;
  return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f)));
}

static DotPlace dotPlace(uint8_t dot) {
  if (dot == ARC_NO_DOT) {
    return {false, 0, 0};
  }

  // From the middle of the screen, in the first quarter; each quarter more turns it by 90 degrees clockwise
  const float radius = (ARC_OUTER_RADIUS - ARC_WIDTH / 2.0f) * DOT_UNIT;
  const uint8_t inQuarter = dot % ARC_QUARTER_SEGMENTS;
  int16_t x = (int16_t)(radius * quarterSine(inQuarter) + 0.5f);
  int16_t y = -(int16_t)(radius * quarterSine(ARC_QUARTER_SEGMENTS - inQuarter) + 0.5f);
  for (uint8_t quarter = dot / ARC_QUARTER_SEGMENTS; quarter > 0; quarter--) {
    const int16_t right = -y;
    y = x;
    x = right;
  }
  const int16_t middle = (int16_t)ARC_CENTER * DOT_UNIT;
  return {true, (int16_t)(middle + x), (int16_t)(middle + y)};
}

bool arcDotCovers(uint8_t dot, uint8_t segment) {
  return dot != ARC_NO_DOT && (segment + ARC_SEGMENTS + DOT_REACH - dot) % ARC_SEGMENTS < 2 * DOT_REACH;
}

// How much of a pixel is in a disc, 0 to 16, from the square of its distance to the middle: an edge 1 px wide. Between the two squares
// the ramp is straight, so there is no square root.
static uint8_t discCoverage(int32_t squared, int16_t radius) {
  const int32_t outer = radius + DOT_UNIT / 2, inner = radius - DOT_UNIT / 2;
  if (squared >= outer * outer) {
    return 0;
  }
  return squared <= inner * inner ? 16 : (outer * outer - squared) * 16 / (outer * outer - inner * inner);
}

// The color of a pixel of the ring under the dot; contour: the one of the faint circle there, so the edge of the ring stays smooth
static uint16_t withDot(uint16_t color, uint16_t contour, const DotPlace &dot, uint8_t x, uint8_t y) {
  const int32_t dx = x * DOT_UNIT + DOT_UNIT / 2 - dot.x, dy = y * DOT_UNIT + DOT_UNIT / 2 - dot.y;
  const int32_t squared = dx * dx + dy * dy;
  const uint8_t around = discCoverage(squared, DOT_CONTOUR_RADIUS);
  if (around == 0) {
    return color;
  }
  return mixColors(mixColors(color, contour, around), COLOR_TEXT, discCoverage(squared, DOT_RADIUS));
}

// One quarter: its segments go from its first one clockwise, or from its last one backwards (bottom right, top left: a mirror)
static void drawArcQuarter(const ArcLook *looks, const uint16_t (*shades)[16], const DotPlace &dot, bool left, bool bottom) {
  const uint8_t base = left ? (bottom ? 2 * ARC_QUARTER_SEGMENTS : ARC_SEGMENTS - 1) : (bottom ? 2 * ARC_QUARTER_SEGMENTS - 1 : 0);
  const int8_t way = left == bottom ? 1 : -1;
  const ArcPixel *pixel = arcQuarter.pixels;
  for (uint8_t row = 0; row < ARC_QUARTER_ROWS; row++) {
    const ArcRow &r = arcQuarter.rows[row];
    // The consecutive pixels to draw are one window (it costs as much as tens of pixels). On the left the row goes towards the edge of the
    // screen, backwards: it is filled from its end.
    uint16_t colors[ARC_ROW_MAX];
    uint8_t count = 0;
    for (uint8_t i = 0; i <= r.count; i++) {
      const ArcLook look = i < r.count ? looks[base + way * pixel[i].segment] : ARC_KEEP;
      if (look != ARC_KEEP) {
        uint16_t color = shades[look][pixel[i].opacity];
        if (dot.shown) {
          const uint8_t column = r.first + i;   // from the middle
          color = withDot(color, shades[ARC_FAINT][pixel[i].opacity], dot, left ? 119 - column : 120 + column, bottom ? 239 - row : row);
        }
        colors[left ? ARC_ROW_MAX - 1 - count : count] = color;
        count++;
      } else if (count > 0) {
        const uint8_t end = r.first + i;   // (from the middle, not included)
        screen().setAddrWindow(left ? 120 - end : 120 + end - count, bottom ? 239 - row : row, count, 1);
        screen().pushPixels(left ? colors + ARC_ROW_MAX - count : colors, count);
        count = 0;
      }
    }
    pixel += r.count;
  }
}

void drawArc(const ArcLook *looks, uint8_t fading, uint8_t dot) {
  const DotPlace place = dotPlace(dot);
  uint16_t shades[ARC_KEEP][16];
  for (uint8_t look = 0; look < ARC_KEEP; look++) {
    arcShades((ArcLook)look, look == ARC_FADING || look == ARC_GOING ? fading : 0, shades[look]);
  }

  screen().startWrite();
  for (uint8_t quarter = 0; quarter < 4; quarter++) {   // clockwise
    bool changes = false;
    for (uint8_t i = 0; i < ARC_QUARTER_SEGMENTS; i++) {
      changes = changes || looks[quarter * ARC_QUARTER_SEGMENTS + i] != ARC_KEEP;
    }
    if (changes) {
      drawArcQuarter(looks, shades, place, quarter >= 2, quarter == 1 || quarter == 2);
    }
  }
  screen().endWrite();
}

void eraseArc() {

  const float outer = ARC_OUTER_RADIUS + 1.0f, inner = ARC_OUTER_RADIUS - ARC_WIDTH - 1.0f;   // a pixel more than the ring
  for (int16_t y = 0; y < 240; y++) {
    const float dy = y + 0.5f - ARC_CENTER;
    if (dy >= outer || dy <= -outer) continue;
    int16_t outerHalf = (int16_t)ceilf(sqrtf(outer * outer - dy * dy));
    if (outerHalf > 120) outerHalf = 120;
    if (dy > -inner && dy < inner) {   // the two ends of the row, left of the inner circle and right of it
      const int16_t innerHalf = (int16_t)floorf(sqrtf(inner * inner - dy * dy));
      screen().fillRect(120 - outerHalf, y, outerHalf - innerHalf, 1, COLOR_BG);
      screen().fillRect(120 + innerHalf, y, outerHalf - innerHalf, 1, COLOR_BG);
    } else {
      screen().fillRect(120 - outerHalf, y, 2 * outerHalf, 1, COLOR_BG);
    }
  }
}

// Erases a zone of a field (a rectangle of COLOR_BG) except where the progress arc may be: each row is cut at both ends by the circle inside the ring, so
// that the ring is never erased with the zone of a number. Everything that a zone holds is inside that circle (CONTENT_RADIUS).
void eraseZone(int16_t x, int16_t y, int16_t width, int16_t height) {
  const float safe = ARC_OUTER_RADIUS - ARC_WIDTH - 0.5f;   // the pixels of the ring start beyond it
  for (int16_t row = y; row < y + height; row++) {
    const float dy = row + 0.5f - ARC_CENTER;
    if (dy >= safe || dy <= -safe) continue;
    const float half = sqrtf(safe * safe - dy * dy);
    int16_t right = (int16_t)(ARC_CENTER + 0.5f + half);           // the pixels left of it have their center inside
    int16_t left = (int16_t)ceilf(ARC_CENTER - 0.5f - half);       // the first one whose center is inside
    if (right > x + width) right = x + width;
    if (left < x) left = x;
    if (right > left) screen().fillRect(left, row, right - left, 1, COLOR_BG);
  }
}
