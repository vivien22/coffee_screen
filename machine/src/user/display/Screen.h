/*
  Screen: the GC9A01 driver of the display, with a fast pixel output (see below). Used by the files of the display only
  (Display.cpp, DisplayText.cpp, DisplayIcons.cpp, DisplayArc.cpp, DisplayGraph.cpp), through screen(): the rest of the firmware draws through Display.h.
*/

#pragma once
#include <SPI.h>
#include <Adafruit_GC9A01A.h>
#include "../../hw/platform/SpiBus.h"

#ifdef SPI_BUS_SHARED
// How much of a drawing goes out before the bus may be given up: about 2 ms of pixels at the clock of the screen, whatever it is. 2400 at 20 MHz,
// 10 rows of the whole width. The time to prepare them comes on top.
#ifdef ARDUINO_STUB
extern uint32_t stubBandPixels;   // the test draws without the cuts too, to compare
#define SCREEN_BAND_PIXELS stubBandPixels
#else
#define SCREEN_BAND_PIXELS (TFT_SPI_HZ / 1000000UL * 1920UL / 16UL)
static_assert(SCREEN_BAND_PIXELS >= 240, "a band holds a row at least");
#endif
#endif

// The screen driver. Its text engine (Print::write -> Adafruit_GFX::drawChar, and the default 5 x 7 font) is not used: every text
// is drawn by putText() below. Overriding write() with nothing keeps that code, and the 1280 bytes of the default font, out of
// the firmware (a virtual function of the library is linked even if nobody calls it, unless a class replaces it).
class Screen : public Adafruit_GC9A01A {
  public:
    Screen(int8_t cs, int8_t dc, int8_t rst) : Adafruit_GC9A01A(cs, dc, rst) {}
    size_t write(uint8_t) override { return 0; }

#ifdef SPI_BUS_SHARED
    // Every transaction of the screen has the lock of the bus. The drawings of the library open theirs by startWrite() too, which is virtual. NOT its
    // commands: sendCommand() goes straight to the SPI, so the start of the screen is locked as a whole (300 ms or more: the setup only), and
    // those that send one afterwards are out of reach (at the end of the class).
    void begin(uint32_t clock) override {
      spiBusTake();
      Adafruit_GC9A01A::begin(clock);
      spiBusGive();
    }

    void startWrite() override {
      spiBusTake();
      sent_ = 0;
      Adafruit_GC9A01A::startWrite();
    }

    void endWrite() override {
      Adafruit_GC9A01A::endWrite();
      spiBusGive();
    }

    // THE BANDS: a transaction longer than SCREEN_BAND_PIXELS is cut here, whatever is drawn, so that the files of the display know nothing of it. A window that
    // is too high is sent as several ones, one over the other; between two windows, and nowhere else, the bus may be given up: the screen seems to
    // lose the window that follows one left unfinished. Nobody waits: the bus is kept, and it costs a comparison.
    // The pixels must come after openWindow(), all of them. (The drawings of the library make their windows themselves: locked, not cut.)
    void openWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
      x_ = x;
      y_ = y;
      width_ = width;
      rows_ = width > 0 ? height : 0;
      left_ = 0;
      openBand();
    }

    void pushPixels(const uint16_t *colors, uint32_t count) {
      while (count > 0 && left_ > 0) {
        const uint32_t part = count < left_ ? count : left_;
        sendPixels(colors, part);
        colors += part;
        count -= part;
        bandSent(part);
      }
    }

    void pushColor(uint16_t color, uint32_t count) {
      while (count > 0 && left_ > 0) {
        const uint32_t part = count < left_ ? count : left_;
        sendColor(color, part);
        count -= part;
        bandSent(part);
      }
    }
#else
    // (always_inline: the compiler makes a function of its own otherwise, one more call for each window of the R4)
    __attribute__((always_inline)) void openWindow(uint16_t x, uint16_t y, uint16_t width, uint16_t height) { setAddrWindow(x, y, width, height); }
    void pushPixels(const uint16_t *colors, uint32_t count) { sendPixels(colors, count); }
    void pushColor(uint16_t color, uint32_t count) { sendColor(color, count); }
#endif

  private:
    using Adafruit_GC9A01A::setAddrWindow;   // openWindow() is the one to call

#ifdef SPI_BUS_SHARED
    static const uint32_t WINDOW_PIXELS = 20;   // what a window costs, in pixels: 11 bytes in 7 small transfers (an estimate, on the high side)

    void openBand() {
      if (rows_ == 0) {
        return;
      }
      const uint32_t most = SCREEN_BAND_PIXELS / width_;
      const uint16_t rows = rows_ < most ? rows_ : (uint16_t)most;
      left_ = (uint32_t)rows * width_;

      if (sent_ + left_ > SCREEN_BAND_PIXELS) {
        if (spiBusWanted()) {
          endWrite();
          startWrite();   // (it leaves the bus free first: SpiBusTurns)
        }
        sent_ = 0;
      }
      setAddrWindow(x_, y_, width_, rows);
      sent_ += WINDOW_PIXELS + left_;
      y_ += rows;
      rows_ -= rows;
    }

    void bandSent(uint32_t pixels) {
      left_ -= pixels;
      if (left_ == 0) {
        openBand();
      }
    }

    uint32_t sent_ = 0;                // in the band, windows included
    uint16_t x_ = 0, y_ = 0, width_ = 0, rows_ = 0;   // what is left of the window after the one that is open
    uint32_t left_ = 0;                // the pixels the open one still waits for
#endif

    // Fast pixel output (board only). On this core Adafruit_SPITFT has no fast path: writePixels() and writeColor() (and so every fill)
    // send each pixel as two SPI.transfer(uint8_t), each one waiting for its byte to come back. ArduinoSPI::transfer(buffer, count)
    // sends 32-bit words with two in flight, but it overwrites the buffer with the bytes received, so the buffer is rewritten before
    // every chunk. Called only between startWrite() and endWrite() (CS low, transaction open) and after openWindow() (DC data),
    // like the library's own calls. The host tests keep the library calls (the stub GFX draws into a frame buffer).
    // Byte order of transfer(buffer): the core sets BYSW (byte swap) for MSB first, so the bytes leave in memory order, the high
    // byte of the color first as the GC9A01 wants; the colors are right on the board.
#ifdef ARDUINO_STUB
    void sendPixels(const uint16_t *colors, uint32_t count) { writePixels(const_cast<uint16_t *>(colors), count); }
    void sendColor(uint16_t color, uint32_t count) { writeColor(color, count); }
#else
    void sendPixels(const uint16_t *colors, uint32_t count) {
      while (count) {
        const uint16_t part = count < CHUNK_PIXELS ? (uint16_t)count : CHUNK_PIXELS;
        for (uint16_t i = 0; i < part; i++) {
          buffer_[2 * i] = colors[i] >> 8;       // big endian: the high byte first
          buffer_[2 * i + 1] = colors[i] & 0xFF;
        }
        SPI.transfer(buffer_, 2 * part);
        colors += part;
        count -= part;
      }
    }

    void sendColor(uint16_t color, uint32_t count) {
      while (count) {
        const uint16_t part = count < CHUNK_PIXELS ? (uint16_t)count : CHUNK_PIXELS;
        for (uint16_t i = 0; i < part; i++) {    // refilled every chunk: the transfer overwrites the buffer
          buffer_[2 * i] = color >> 8;
          buffer_[2 * i + 1] = color & 0xFF;
        }
        SPI.transfer(buffer_, 2 * part);
        count -= part;
      }
    }
#endif

  public:
#if !defined(ARDUINO_STUB) || defined(SPI_BUS_SHARED)
    // As Adafruit_SPITFT::fillRect (same clipping), but the pixels go through pushColor(). fillScreen() of the GFX calls it.
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override {
      if (w < 0) { x += w + 1; w = -w; }
      if (h < 0) { y += h + 1; h = -h; }
      if (w == 0 || h == 0 || x >= _width || y >= _height) {
        return;
      }
      const int16_t x2 = x + w - 1, y2 = y + h - 1;
      if (x2 < 0 || y2 < 0) {
        return;
      }
      if (x < 0) { x = 0; w = x2 + 1; }
      if (y < 0) { y = 0; h = y2 + 1; }
      if (x2 >= _width) { w = _width - x; }
      if (y2 >= _height) { h = _height - y; }
      startWrite();
      openWindow(x, y, w, h);
      pushColor(color, (uint32_t)w * h);
      endWrite();
    }
#endif

#ifndef ARDUINO_STUB
  private:
    using Adafruit_GC9A01A::sendCommand;
    using Adafruit_GC9A01A::sendCommand16;
    using Adafruit_GC9A01A::readcommand8;
    using Adafruit_GC9A01A::readcommand16;
    using Adafruit_GC9A01A::setRotation;
    using Adafruit_GC9A01A::invertDisplay;

    static const uint16_t CHUNK_PIXELS = 128;                 // 256 bytes per transfer
    uint8_t buffer_[2 * CHUNK_PIXELS] __attribute__((aligned(4))) = {};   // the core reads it as 32-bit words
#endif
};

// The one screen. It is an object of Display.cpp that no other file can name: the files of the display reach it here, and nothing
// outside display/ includes this header. Whatever draws does it from the task that owns the screen (the loop on the R4).
Screen &screen();
