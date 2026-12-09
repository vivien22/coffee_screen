/*
  MirrorDisplay: a screen that has no hardware, for the ESP32 (Arduino, Adafruit GFX). Draw on it like on any Adafruit GFX display
  (the same code that draws on a GC9A01A), then flush(): the part of the picture that changed is sent over the USB serial line to the
  viewer on the PC (tools/hmi_view.html), which shows it. The firmware under development runs on the real board, with its real sensors
  and timings, and its screen appears in a browser.

      MirrorDisplay screen(240, 240);
      void setup() { Serial.begin(115200); screen.begin(); }
      void loop() { screen.fillScreen(0); screen.setCursor(10, 100); screen.print("hello"); screen.flush(); }

  The packets are mixed with the ordinary text of the program (MirrorProtocol.h). Only what changed is sent (compared with the last
  picture sent), at most every minIntervalMs, and nothing is sent while no PC has the port open. flush(true) sends the whole picture;
  requestFullFrame() asks for it at the next flush (the viewer asks for it when it connects). The frame buffers are in the PSRAM when
  there is one (two buffers of width x height x 2 bytes: 115 KB each for 240 x 240).

  It uses the global Serial (the USB serial line of the ESP32-S3).
*/

#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include "MirrorProtocol.h"

class MirrorDisplay : public Adafruit_GFX {
  public:
    MirrorDisplay(int16_t width = 240, int16_t height = 240);
    ~MirrorDisplay();

    // Allocates the buffers. False if there is not enough memory. Serial.begin() is the caller's job.
    bool begin();

    void drawPixel(int16_t x, int16_t y, uint16_t color) override;
    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override;
    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override;
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override;
    void fillScreen(uint16_t color) override;

    // Sends what changed since the last flush (nothing if nothing changed, or if less than minIntervalMs passed, or if no PC listens).
    // full: sends the whole picture. Returns true if a packet was sent.
    bool flush(bool full = false);

    // The next flush sends the whole picture (a viewer that has just connected needs it)
    void requestFullFrame() { fullRequested_ = true; }

    void setMinIntervalMs(uint32_t ms) { minIntervalMs_ = ms; }

    // Statistics
    uint32_t packetsSent() const { return packets_; }
    uint32_t bytesSent() const { return bytes_; }
    bool inPsram() const { return inPsram_; }

    // The frame buffer as it is now (RGB565, row by row), for the tests and for saving a picture
    const uint16_t *buffer() const { return buffer_; }

  private:
    uint16_t *buffer_ = nullptr;   // what is drawn
    uint16_t *sent_ = nullptr;     // what the viewer has
    uint8_t *packet_ = nullptr;    // header + pixels + CRC
    size_t packetSize_ = 0;
    bool inPsram_ = false;
    mirror::Rect touched_;         // where something was drawn since the last flush (the pixels may be the same as before)
    bool fullRequested_ = true;    // the first flush sends everything
    uint32_t minIntervalMs_ = 50;
    uint32_t lastFlushMs_ = 0;
    uint32_t packets_ = 0;
    uint32_t bytes_ = 0;

    void *allocate(size_t size);
    bool sendRect(const mirror::Rect &box);
};
