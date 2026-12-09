// ScaleScreen: the round 240 x 240 screen of the scale (what a GC9A01A would show): the weight in large digits, the flow rate, the
// timer, the battery as a ring gauge around the screen, and the state of the connection. It draws on any Adafruit GFX display (the
// mirror of the PC, or the real GC9A01A later) and redraws only what changed. Built only with -DHMI_MIRROR=1 (environment esp32s3_hmi).

#pragma once
#ifdef HMI_MIRROR

#include <Arduino.h>
#include <Adafruit_GFX.h>

struct ScaleModel {
  bool connected = false;
  const char *stateText = "";   // the state of the connection, shown while not connected
  float grams = 0.0f;
  float gramsPerSecond = 0.0f;
  uint16_t timerSeconds = 0;
  int battery = -1;             // percent, -1 unknown
  uint32_t nowMs = 0;           // for the animation of the dots
};

class ScaleScreen {
  public:
    explicit ScaleScreen(Adafruit_GFX &gfx) : gfx_(gfx) {}
    void update(const ScaleModel &model);

  private:
    Adafruit_GFX &gfx_;
    bool drawn_ = false;
    char status_[32] = "";
    char weight_[16] = "";
    char flow_[20] = "";
    char timer_[12] = "";
    char battery_[12] = "";
    int ringPercent_ = -2;        // what the ring shows (-1 unknown, -2 not drawn yet)
    bool ringActive_ = false;

    void drawBackground();
    void drawRing(int percent, bool active);
    void drawText(const char *text, const GFXfont *font, int centerX, int baseline, uint16_t color, int clearX, int clearY, int clearW, int clearH);
};

#endif  // HMI_MIRROR
