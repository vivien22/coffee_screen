// ScaleScreen.cpp: see ScaleScreen.h
#ifdef HMI_MIRROR

#include "ScaleScreen.h"
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

const int CX = 120, CY = 120;
const uint16_t BLACK = 0x0000;
const uint16_t WHITE = 0xFFFF;
const uint16_t GRAY = 0x8410;
const uint16_t DARK = 0x2104;
const uint16_t CYAN = 0x07FF;
const uint16_t ORANGE = 0xFD20;
const uint16_t GREEN = 0x07E0;
const uint16_t YELLOW = 0xFFE0;
const uint16_t RED = 0xF800;

// The weight, the flow and the timer rows, and the places they are cleared
const int WEIGHT_BASELINE = 122, WEIGHT_Y = 74, WEIGHT_H = 60;
const int ROW_BASELINE = 170, ROW_Y = 148, ROW_H = 30;   // every cleared rectangle stays inside the ring (radius 109)
const int STATUS_BASELINE = 56, STATUS_Y = 34, STATUS_H = 28;
const int BATTERY_BASELINE = 208, BATTERY_Y = 190, BATTERY_H = 24;

// Ring gauge: 270 degrees, from the bottom left (135 degrees) clockwise to the bottom right
const float RING_START = 135.0f, RING_SWEEP = 270.0f;
const int RING_OUTER = 118, RING_INNER = 109;

}  // namespace

void ScaleScreen::drawBackground() {
  gfx_.fillScreen(BLACK);
}

// A segment of the ring between two angles (degrees), drawn as two triangles
static void ringSegment(Adafruit_GFX &gfx, float a0, float a1, uint16_t color) {
  const float r0 = a0 * (float)M_PI / 180.0f, r1 = a1 * (float)M_PI / 180.0f;
  const int ox0 = CX + (int)lroundf(RING_OUTER * cosf(r0)), oy0 = CY + (int)lroundf(RING_OUTER * sinf(r0));
  const int ox1 = CX + (int)lroundf(RING_OUTER * cosf(r1)), oy1 = CY + (int)lroundf(RING_OUTER * sinf(r1));
  const int ix0 = CX + (int)lroundf(RING_INNER * cosf(r0)), iy0 = CY + (int)lroundf(RING_INNER * sinf(r0));
  const int ix1 = CX + (int)lroundf(RING_INNER * cosf(r1)), iy1 = CY + (int)lroundf(RING_INNER * sinf(r1));
  gfx.fillTriangle(ox0, oy0, ox1, oy1, ix0, iy0, color);
  gfx.fillTriangle(ox1, oy1, ix1, iy1, ix0, iy0, color);
}

void ScaleScreen::drawRing(int percent, bool active) {
  uint16_t fill = GRAY;
  if (active && percent >= 0) {
    fill = (percent > 50) ? GREEN : (percent > 20 ? YELLOW : RED);
  }
  const float filled = (active && percent >= 0) ? RING_SWEEP * percent / 100.0f : 0.0f;
  const float step = 3.0f;
  for (float a = 0; a < RING_SWEEP; a += step) {
    const float end = (a + step > RING_SWEEP) ? RING_SWEEP : a + step + 0.6f;   // a little overlap: no gap between segments
    ringSegment(gfx_, RING_START + a, RING_START + end, (a + step <= filled + 0.01f) ? fill : DARK);
  }
}

void ScaleScreen::drawText(const char *text, const GFXfont *font, int centerX, int baseline, uint16_t color, int clearX, int clearY, int clearW, int clearH) {
  gfx_.fillRect(clearX, clearY, clearW, clearH, BLACK);
  if (text[0] == '\0') {
    return;
  }
  gfx_.setFont(font);
  gfx_.setTextColor(color);
  int16_t x1, y1;
  uint16_t w, h;
  gfx_.getTextBounds(text, 0, baseline, &x1, &y1, &w, &h);
  gfx_.setCursor(centerX - (int)w / 2 - x1, baseline);
  gfx_.print(text);
}

void ScaleScreen::update(const ScaleModel &m) {
  if (!drawn_) {
    drawBackground();
    drawn_ = true;
  }

  // The ring: the battery
  const bool ringActive = m.connected && m.battery >= 0;
  const int ringPercent = ringActive ? m.battery : -1;
  if (ringPercent != ringPercent_ || ringActive != ringActive_) {
    drawRing(ringPercent, ringActive);
    ringPercent_ = ringPercent;
    ringActive_ = ringActive;
  }

  // The state, at the top
  char status[32];
  if (m.connected) {
    snprintf(status, sizeof(status), "TIMEMORE DOT");
  } else {
    const int dots = (int)((m.nowMs / 500) % 4);
    snprintf(status, sizeof(status), "%s%s", m.stateText, dots == 0 ? "" : (dots == 1 ? "." : (dots == 2 ? ".." : "...")));
  }
  if (strcmp(status, status_) != 0) {
    strcpy(status_, status);
    drawText(status, &FreeSans9pt7b, CX, STATUS_BASELINE, m.connected ? GRAY : ORANGE, 56, STATUS_Y, 128, STATUS_H);
  }

  // The weight: large digits, the unit next to them
  char weight[16];
  if (m.connected) {
    snprintf(weight, sizeof(weight), "%.1f", m.grams);
  } else {
    snprintf(weight, sizeof(weight), "--.-");
  }
  if (strcmp(weight, weight_) != 0) {
    strcpy(weight_, weight);
    gfx_.fillRect(24, WEIGHT_Y, 192, WEIGHT_H, BLACK);
    gfx_.setFont(&FreeSansBold24pt7b);
    int16_t x1, y1;
    uint16_t w, h;
    gfx_.getTextBounds(weight, 0, WEIGHT_BASELINE, &x1, &y1, &w, &h);
    const int left = CX - ((int)w + 22) / 2 - x1;   // the unit takes 22 px at the right
    gfx_.setTextColor(m.connected ? WHITE : DARK);
    gfx_.setCursor(left, WEIGHT_BASELINE);
    gfx_.print(weight);
    gfx_.setFont(&FreeSans12pt7b);
    gfx_.setTextColor(GRAY);
    gfx_.setCursor(left + x1 + (int)w + 6, WEIGHT_BASELINE);
    gfx_.print("g");
  }

  // The flow rate (left) and the timer (right)
  char flow[20], timer[12];
  if (m.connected) {
    snprintf(flow, sizeof(flow), "%.1f g/s", m.gramsPerSecond);
    snprintf(timer, sizeof(timer), "%u:%02u", (unsigned)(m.timerSeconds / 60), (unsigned)(m.timerSeconds % 60));
  } else {
    flow[0] = '\0';
    timer[0] = '\0';
  }
  if (strcmp(flow, flow_) != 0) {
    strcpy(flow_, flow);
    drawText(flow, &FreeSans12pt7b, 75, ROW_BASELINE, CYAN, 30, ROW_Y, 90, ROW_H);
  }
  if (strcmp(timer, timer_) != 0) {
    strcpy(timer_, timer);
    drawText(timer, &FreeSans12pt7b, 166, ROW_BASELINE, ORANGE, 122, ROW_Y, 88, ROW_H);
  }

  // The battery in numbers, at the bottom
  char battery[12];
  if (m.connected && m.battery >= 0) {
    snprintf(battery, sizeof(battery), "%d %%", m.battery);
  } else {
    battery[0] = '\0';
  }
  if (strcmp(battery, battery_) != 0) {
    strcpy(battery_, battery);
    drawText(battery, &FreeSans9pt7b, CX, BATTERY_BASELINE, GRAY, 68, BATTERY_Y, 104, BATTERY_H);
  }
}

#endif  // HMI_MIRROR
