// Adafruit_GFX stand-in for the host: draws into a 240 x 240 RGB565 frame buffer. It only has what Display.cpp calls: rectangles,
// and the window and bursts of the driver (the texts are drawn by Display.cpp itself, from the masks of Fonts.h). Used by
// tools/display/render_screens.cpp (the pictures of the documentation) and by test/test_display.cpp. A program that links Display.cpp must
// define frameBuffer.
#pragma once
#include "Arduino.h"

struct GFXglyph { uint16_t bitmapOffset; uint8_t width, height, xAdvance; int8_t xOffset, yOffset; };
struct GFXfont { uint8_t *bitmap; GFXglyph *glyph; uint16_t first, last; uint8_t yAdvance; };

extern uint16_t frameBuffer[240 * 240];

// What was sent to the screen: the pixels, and the windows (each costs the bytes of its commands: as much as tens of pixels on the board).
// A test sets them to 0 and reads them after a pass.
// The bursts: each drawing of the ring goes through all its pixels, it is one of them.
struct ScreenTraffic { long pixels, windows, bursts; };
inline ScreenTraffic &screenTraffic() { static ScreenTraffic traffic = {0, 0, 0}; return traffic; }

// The windows left before all their pixels were sent. This frame buffer draws them right, the screen of the board seems to
// lose the next window (deduced from what the user saw on 2026-12-23, docs/DECISIONS.md): the tests check that there is none.
inline long &unfinishedWindows() { static long count = 0; return count; }

// Every pixel as it is sent, for a test that looks inside a pass: the screen of the board shows what is drawn even if something else comes
// over it a moment later.
typedef void (*PixelSent)(int16_t x, int16_t y, uint16_t color);
inline PixelSent &pixelSent() { static PixelSent sent = nullptr; return sent; }

// Each call that reaches the bus, with the pixels it sends (0: a command, a window), for a test that looks at who has the bus and for how long.
typedef void (*ScreenTouched)(uint32_t pixels);
inline ScreenTouched &screenTouched() { static ScreenTouched touched = nullptr; return touched; }

class Adafruit_GFX {
  public:
    virtual ~Adafruit_GFX() {}
    virtual size_t write(uint8_t) { return 0; }   // as Print::write: Display.cpp replaces it (see class Screen)
    void fillScreen(uint16_t color) { fillRect(0, 0, 240, 240, color); }
    virtual void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
      screenTraffic().pixels += (long)w * h; screenTraffic().windows++;
      if (pixelSent()) {
        for (int16_t j = y; j < y + h; j++) for (int16_t i = x; i < x + w; i++) writePixel(i, j, color);
        return;
      }
      // the same pixels, row by row: the tests of the screen fill thousands of screens
      const int left = x < 0 ? 0 : x, right = x + w > 240 ? 240 : x + w, bottom = y + h > 240 ? 240 : y + h;
      for (int j = y < 0 ? 0 : y; j < bottom; j++) for (int i = left; i < right; i++) frameBuffer[j * 240 + i] = color;
    }
    virtual void startWrite() { screenTraffic().bursts++; touch(0); }
    virtual void endWrite() { leaveWindow(); touch(0); }
    void writePixel(int16_t x, int16_t y, uint16_t color) {
      if (pixelSent()) pixelSent()(x, y, color);
      if (x >= 0 && x < 240 && y >= 0 && y < 240) frameBuffer[y * 240 + x] = color;
    }
    // Window and bursts of the driver (Adafruit_SPITFT): the pixels fill the window row by row
    void setAddrWindow(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
      leaveWindow();
      screenTraffic().pixels += (long)w * h; screenTraffic().windows++;
      wx_ = x; wy_ = y; ww_ = w; wh_ = h; wi_ = 0;
      touch(0); }
    void writeColor(uint16_t color, uint32_t len) {
      touch(len);
      for (; len; len--, wi_++) writePixel(wx_ + wi_ % ww_, wy_ + wi_ / ww_, color);
    }
    void writePixels(uint16_t *colors, uint32_t len, bool = true, bool = false) {
      touch(len);
      for (uint32_t i = 0; i < len; i++, wi_++) writePixel(wx_ + wi_ % ww_, wy_ + wi_ / ww_, colors[i]);
    }
  protected:
    int16_t _width = 240, _height = 240;
    static void touch(uint32_t pixels) { if (screenTouched()) screenTouched()(pixels); }
  private:
    uint16_t wx_ = 0, wy_ = 0, ww_ = 0, wh_ = 0;
    uint32_t wi_ = 0;   // the pixels sent in the window
    void leaveWindow() {
      if (wi_ != (uint32_t)ww_ * wh_) unfinishedWindows()++;
      ww_ = wh_ = 0; wi_ = 0;
    }
};
