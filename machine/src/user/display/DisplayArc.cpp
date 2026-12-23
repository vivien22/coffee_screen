// DisplayArc.cpp: the progress arc around the screen (see Display.h), and the erasing of the zones of the fields that never touches it.

#include <math.h>
#include "Display.h"
#include "DisplayText.h"
#include "Layout.h"
#include "Screen.h"

// The progress arc (see Display.h). The center of the screen is at (120, 120) in pixel edges; a pixel is seen from its center.
static const float ARC_CENTER = 120.0f;
static const float ARC_TWO_PI = 6.2831853f;
static const uint8_t ARC_RUN_MAX = 16;   // pixels of a run sent at once (a buffer full is sent, the run goes on in a new window)

// The whole ring as it was last computed: its runs of pixels and their opacities (4 bits each, two per byte), so that the faint circle
// can be drawn at once without the geometry (the floating point of every pixel is far too slow for the whole ring in one pass). The
// ring of 8 px has about 6000 pixels in 450 runs.
struct ArcRun {
  uint8_t x, y, count;
};
static const uint16_t ARC_CACHE_RUNS = 640;
static const uint16_t ARC_CACHE_PIXELS = 7000;
// One object, private to this file: the functions below are the only ones that read or fill it.
struct ArcCache {
  ArcRun runs[ARC_CACHE_RUNS];
  uint8_t opacities[ARC_CACHE_PIXELS / 2];
  uint16_t runCount = 0;
  uint16_t pixelCount = 0;
  bool full = false;   // (it did not fit: no faint circle)
};
static ArcCache arcCache;

// The color of each of the 16 opacities of a pixel of the ring, for a look
static void arcShades(ArcLook look, uint16_t *shades) {
  for (uint8_t level = 0; level < 16; level++) {
    if (look == ARC_LIT) {
      shades[level] = BLEND_COLOR(level);
      continue;
    }
    // Each channel is mixed here: the 16 levels of BLEND_COLOR are too coarse for a faint color with smooth edges
    const float percent = look == ARC_FAINT ? ARC_TRACK_PERCENT : 0;
    uint16_t color = 0;
    const uint8_t shifts[3] = {11, 5, 0};
    const uint8_t masks[3] = {0x1F, 0x3F, 0x1F};
    for (uint8_t c = 0; c < 3; c++) {
      const int back = (COLOR_BG >> shifts[c]) & masks[c], icon = (COLOR_ICON >> shifts[c]) & masks[c];
      const float part = level / 15.0f * percent / 100.0f;
      color |= (uint16_t)((int)(back + (icon - back) * part + 0.5f) << shifts[c]);
    }
    shades[level] = color;
  }
}

// Goes through the pixels of the segments first..last - 1; they are drawn with the shades of their opacities, or only kept in the
// cache (shades null)
static void walkArc(uint8_t first, uint8_t last, const uint16_t *shades) {
  const bool record = shades == nullptr;
  const float outer
 = ARC_OUTER_RADIUS, inner = ARC_OUTER_RADIUS - ARC_WIDTH;
  if (first >= last) return;
  {
    // The box of the range: the four corners of each of its segments (so the top, bottom, left and right of the ring are
    // found when the range crosses them), and a pixel more all around
    float left = 1000, right = -1000, top = 1000, bottom = -1000;
    for (uint8_t k = first; k < last; k++) {
      for (uint8_t corner = 0; corner < 4; corner++) {
        const float angle = (k + (corner & 1)) * ARC_TWO_PI / ARC_SEGMENTS;
        const float radius = (corner & 2) ? inner : outer;
        const float x = ARC_CENTER + radius * sinf(angle), y = ARC_CENTER - radius * cosf(angle);
        left = x < left ? x : left;  right = x > right ? x : right;
        top = y < top ? y : top;     bottom = y > bottom ? y : bottom;
      }
    }
    // Each row of the box is drawn by runs: the consecutive pixels of the range are one window of one row, then their colors
    // (a window costs several command bytes, a pixel two). A row holds several runs where it leaves the range.
    uint16_t colors[ARC_RUN_MAX];
    uint8_t opacities[ARC_RUN_MAX];
    if (!record) screen().startWrite();
    for (int16_t y = (int16_t)top - 1; y <= (int16_t)bottom + 1; y++) {
      // Only the pixels near the ring are tested: the row stops at the outer circle and jumps over the inside of the inner one
      // (a pixel of the ring has its center between inner - 0.5 and outer + 0.5; a pixel more all around)
      const float dy = y + 0.5f - ARC_CENTER;
      const float outerReach = outer + 0.5f, innerReach = inner - 0.5f;
      if (dy >= outerReach || dy <= -outerReach) continue;
      const float outerHalf = sqrtf(outerReach * outerReach - dy * dy);
      const float innerHalf = (dy > -innerReach && dy < innerReach) ? sqrtf(innerReach * innerReach - dy * dy) - 1.0f : 0.0f;   // pixels with |dx| < this have no coverage
      int16_t xFirst = (int16_t)floorf(ARC_CENTER - outerHalf) - 1, xLast = (int16_t)ceilf(ARC_CENTER + outerHalf) + 1;
      if (xFirst < (int16_t)left - 1) xFirst = (int16_t)left - 1;
      if (xLast > (int16_t)right + 1) xLast = (int16_t)right + 1;
      uint8_t count = 0;
      int16_t runX = 0;
      for (int16_t x = xFirst; x <= xLast + 1; x++) {   // the last x is outside: it ends the run
        uint8_t opacity = 0;
        bool jump = false;
        if (x <= xLast) {
          const float dx = x + 0.5f - ARC_CENTER;
          if (dx > -innerHalf && dx < innerHalf) {   // inside the inner circle: nothing here, go to its other side
            jump = true;
          } else {
            const float radius = sqrtf(dx * dx + dy * dy);
            const float coverage = (radius - inner < outer - radius ? radius - inner : outer - radius) + 0.5f;   // smooth edges: 1 px wide ramp
            if (coverage > 0.0f) {
              float angle = atan2f(dx, -dy);   // from 12 o'clock, clockwise
              if (angle < 0.0f) angle += ARC_TWO_PI;
              uint16_t segment = (uint16_t)(angle * ARC_SEGMENTS / ARC_TWO_PI);
              if (segment >= ARC_SEGMENTS) segment = 0;
              if (segment >= first && segment < last) {
                const float level = (coverage >= 1.0f ? 1.0f : coverage) * ARC_BRIGHTNESS_PERCENT / 100.0f;   // edges and body, in the color of the icons
                opacity = (uint8_t)(level * 15.0f + 0.5f);
              }
            }
          }
        }
        if (opacity) {
          if (!count) runX = x;
          opacities[count] = opacity;
          colors[count++] = record ? 0 : shades[opacity];
        }
        if (count && (!opacity || count == ARC_RUN_MAX)) {   // the run ends here: send it
          if (!record) {
            screen().setAddrWindow(runX, y, count, 1);
            screen().pushPixels(colors, count);
          } else if (arcCache.runCount < ARC_CACHE_RUNS && arcCache.pixelCount + count <= ARC_CACHE_PIXELS) {
            arcCache.runs[arcCache.runCount++] = {(uint8_t)runX, (uint8_t)y, count};
            for (uint8_t i = 0; i < count; i++, arcCache.pixelCount++) {
              uint8_t &byte = arcCache.opacities[arcCache.pixelCount / 2];
              byte = (arcCache.pixelCount & 1) ? (uint8_t)((byte & 0xF0) | opacities[i]) : (uint8_t)(opacities[i] << 4);
            }
          } else {
            arcCache.full = true;
          }
          count = 0;
        }
        if (jump) x = (int16_t)floorf(ARC_CENTER + innerHalf - 0.5f);   // the next pixel is the first one outside
      }
    }
    if (!record) screen().endWrite();
  }
}

void drawArcSegments(uint8_t first, uint8_t last, ArcLook look) {
  uint16_t shades[16];
  arcShades(look, shades);
  walkArc(first, last, shades);
}

void prepareArc() {
  if (arcCache.runCount == 0) {
    walkArc(0, ARC_SEGMENTS, nullptr);
  }
}

static void pushArcCache(const uint16_t *shades);

void drawArcTrack() {
  if (ARC_TRACK_PERCENT == 0) {
    return;
  }
  prepareArc();
  if (arcCache.full) {
    return;
  }
  uint16_t shades[16];
  arcShades(ARC_FAINT, shades);
  pushArcCache(shades);
}

// The runs of the cache, their pixels colored by their opacity
static void pushArcCache(const uint16_t *shades) {
  uint16_t colors[ARC_RUN_MAX];
  uint16_t pixel = 0;
  screen().startWrite();
  for (uint16_t run = 0; run < arcCache.runCount; run++) {
    const ArcRun &r = arcCache.runs[run];
    for (uint8_t i = 0; i < r.count; i++, pixel++) {
      colors[i] = shades[(pixel & 1) ? (arcCache.opacities[pixel / 2] & 15) : (arcCache.opacities[pixel / 2] >> 4)];
    }
    screen().setAddrWindow(r.x, r.y, r.count, 1);
    screen().pushPixels(colors, r.count);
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
// that the ring is never erased with the zone of a number. Everything that a zone holds is inside that circle (the farthest point
// is the end of the tag FLUSH, at 112.9 from the middle, the ring starts at 114.5).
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
