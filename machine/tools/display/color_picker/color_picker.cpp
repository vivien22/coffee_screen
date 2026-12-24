// color_picker: which orange looks right on the real screen? Asked by the user 2026-12-24 (the orange of the icons looks a little dull).
// The left half of the screen keeps the orange of the firmware (COLOR_ICON, Layout.h), the right half shows the candidate: an icon, two
// tags and a large patch of each. The screen, the texts, the icon and the backlight are those of the firmware, so the colors are too.
//
//   turn         changes the selected value: HUE by 1 degree, SAT and VAL by 2 %, LED (the backlight, 255 = the firmware) by 5
//   short push   selects the next value (300 ms at least after the last detent: the filter of the encoder of the firmware)
//   long push    back to the reference: its color, and the backlight of the firmware
//
// Under the patches: the four values, then R G B and the RGB565 number to write in Layout.h. RGB565 has 32 levels of red and blue and 64
// of green: a step may leave the color as it is, and the number says so. R G B are read back from that number: what the screen gets.
// Each change also gives a line on the serial (through the bridge: GET /console?since=0):
//   COLOR 0xFDAA rgb 255 182 82 hsv 35 68 100 backlight 255
//
// Nothing else of the machine runs: heater, pump and valve are off, nothing here switches them. The data flash is not touched.
//
// Build, from machine/ (tools/check.sh does not):   pio run -e color_picker
// Send it through the bridge, the machine on and at rest:
//   curl --anyauth -u admin:<OTA password> -F firmware=@.pio/build/color_picker/firmware.bin http://coffee-screen.local/update
//   (/state says "r4Version":"color_picker" at the end)
// The way back, from the root of the repository:    sh tools/check.sh deploy r4
#include <Arduino.h>
#include <stdio.h>
#include <string.h>
#include "../../../src/common/config/Config.h"
#include "../../../src/hw/drivers/CJMCU111.h"
#include "../../../src/hw/platform/ConsoleOut.h"
#include "../../../src/hw/platform/Platform.h"
#include "../../../src/user/display/Display.h"
#include "../../../src/user/display/DisplayText.h"
#include "../../../src/user/display/Layout.h"
#include "../../../src/user/display/Screen.h"

static const uint16_t REFERENCE = COLOR_ICON;

// The icons are always drawn with COLOR_ICON. Their code is compiled here with a variable in its place: the same drawing, in any color.
static uint16_t iconColor = REFERENCE;
#undef COLOR_ICON
#define COLOR_ICON iconColor
#include "../../../src/user/display/DisplayIcons.cpp"

static const char VERSION[] = "COFFEE_VERSION=color_picker";   // the bridge reads it in the file, the command v gives what follows the =

// ---------- The four values ----------

enum Parameter : uint8_t { HUE, SATURATION, VALUE, BACKLIGHT, PARAMETER_COUNT };

struct Range {
  const char *label;
  int16_t lowest, highest, step;
};

// Hue: from red to yellow only, which keeps the conversion below simple. Backlight: never dark, or the way back could not be seen.
static const Range RANGES[PARAMETER_COUNT] = {
  {"HUE", 0, 60, 1},
  {"SAT", 0, 100, 2},
  {"VAL", 0, 100, 2},
  {"LED", 80, 255, 5},
};

static const int16_t FIRMWARE_BACKLIGHT = 255;   // showDisplay(): the firmware is at the maximum

static int16_t values[PARAMETER_COUNT];
static uint8_t selected = HUE;

// ---------- Colors ----------

struct Rgb {
  int16_t red, green, blue;   // 0 to 255
};

// The 8 bits a screen understands from the 5 or 6 bits of RGB565: the high bits are repeated in the low ones, so that full stays full
static Rgb fromRgb565(uint16_t color) {
  const int16_t red = color >> 11, green = (color >> 5) & 0x3F, blue = color & 0x1F;
  return {(int16_t)(red << 3 | red >> 2), (int16_t)(green << 2 | green >> 4), (int16_t)(blue << 3 | blue >> 2)};
}

// From red (0 degrees) to yellow (60), red is the strongest and blue the weakest: only green moves with the hue
static uint16_t candidateColor() {
  const int32_t red = (values[VALUE] * 255L + 50) / 100;
  const int32_t blue = (red * (100 - values[SATURATION]) + 50) / 100;
  const int32_t green = blue + ((red - blue) * values[HUE] + 30) / 60;

  return (uint16_t)((red >> 3) << 11 | (green >> 2) << 5 | blue >> 3);
}

// The reverse, for the orange of the firmware (red >= green >= blue, as above)
static void backToReference() {
  const Rgb rgb = fromRgb565(REFERENCE);
  const int16_t spread = rgb.red - rgb.blue;

  values[HUE] = (60 * (rgb.green - rgb.blue) + spread / 2) / spread;
  values[SATURATION] = (100 * spread + rgb.red / 2) / rgb.red;
  values[VALUE] = (100 * rgb.red + 127) / 255;
  values[BACKLIGHT] = FIRMWARE_BACKLIGHT;
}

// ---------- The screen (everything within CONTENT_RADIUS of its middle) ----------

static const int16_t MIDDLE = 120;

static const int16_t ICON_Y = 24;
static const int16_t TAG_BASELINE = 76;
static const int16_t PATCH_Y = 82, PATCH_WIDTH = 94, PATCH_HEIGHT = 44;

static const int16_t CELLS_X = 38, CELL_WIDTH = 41;   // one cell per value: its label, its number, a bar under the selected one
static const int16_t LABEL_BASELINE = 140;
static const int16_t NUMBER_BASELINE = 158;
static const int16_t BAR_Y = 162;

static const int16_t RGB_BASELINE = 178;
static const int16_t HEX_BASELINE = 203;

// The texts of the UI are strings of flash; on the R4 a string of the RAM is read the same way
static Text asText(const char *text) {
  return reinterpret_cast<Text>(text);
}

// A text centred in a zone, which is larger than any text it gets. The text goes over the old one, then only what is around it is erased:
// nothing blinks.
static void replaceText(const GFXfont *font, int16_t x, int16_t y, int16_t width, int16_t height, int16_t baseline, uint16_t color,
                        const char *text) {
  int16_t left, top, right, bottom;
  textBox(font, 0, baseline, asText(text), left, top, right, bottom);

  const int16_t shift = x + (width - (right - left)) / 2 - left;
  left += shift;
  right += shift;
  putText(font, shift, baseline, color, asText(text));

  screen().fillRect(x, y, width, top - y, COLOR_BG);
  screen().fillRect(x, bottom, width, y + height - bottom, COLOR_BG);
  screen().fillRect(x, top, left - x, bottom - top, COLOR_BG);
  screen().fillRect(right, top, x + width - right, bottom - top, COLOR_BG);
}

// The icon, the tags and the patch of one side, in a color
static void drawSamples(uint16_t color, int16_t iconX, int16_t tagX, int16_t patchX) {
  iconColor = color;
  drawIcon(iconX, ICON_Y, ICON_CLOCK, ICON_CLOCK_WIDTH, ICON_CLOCK_HEIGHT);

  putText(FONT_TAG, tagX, TAG_BASELINE, color, F("012"));        // the codes of FontTag: PRE ...
  putText(FONT_TAG, tagX + 41, TAG_BASELINE, color, F("=48"));   // ... and CAL

  screen().fillRect(patchX, PATCH_Y, PATCH_WIDTH, PATCH_HEIGHT, color);
}

static void drawReference() {
  drawSamples(REFERENCE, MIDDLE - 4 - ICON_CLOCK_WIDTH, 39, MIDDLE - PATCH_WIDTH);
}

static void drawCandidate(uint16_t color) {
  drawSamples(color, MIDDLE + 4, 126, MIDDLE);   // (the patches touch: a small difference shows best without a gap)

  // '@' is the space of the font
  const Rgb rgb = fromRgb565(color);
  char text[16];
  snprintf(text, sizeof(text), "%d@@@%d@@@%d", rgb.red, rgb.green, rgb.blue);
  replaceText(FONT_TOP_NAME, MIDDLE - 50, 168, 100, 11, RGB_BASELINE, COLOR_TEXT, text);

  snprintf(text, sizeof(text), "0x%04X", color);
  replaceText(FONT_NAME, MIDDLE - 65, 180, 130, 24, HEX_BASELINE, COLOR_TEXT, text);
}

static void drawValue(uint8_t parameter) {
  const bool lit = parameter == selected;
  const uint16_t color = lit ? COLOR_TEXT : mixColors(COLOR_BG, COLOR_TEXT, TOP_NAME_LEVEL);
  const int16_t x = CELLS_X + parameter * CELL_WIDTH;

  char number[8];
  snprintf(number, sizeof(number), "%d", values[parameter]);

  replaceText(FONT_TOP_NAME, x, 130, CELL_WIDTH, 11, LABEL_BASELINE, color, RANGES[parameter].label);
  replaceText(FONT_DROP, x, 142, CELL_WIDTH, 19, NUMBER_BASELINE, color, number);
  screen().fillRect(x + 6, BAR_Y, CELL_WIDTH - 12, 3, lit ? COLOR_TEXT : COLOR_BG);
}

// What differs from the last call, and nothing else
static void refresh() {
  static int16_t drawnValues[PARAMETER_COUNT] = {-1, -1, -1, -1};
  static uint8_t drawnSelected = PARAMETER_COUNT;
  static int32_t drawnColor = -1;

  const uint16_t color = candidateColor();
  if (color != drawnColor) {
    drawCandidate(color);
    drawnColor = color;
  }

  for (uint8_t i = 0; i < PARAMETER_COUNT; i++) {
    const bool selectionMoved = selected != drawnSelected && (i == selected || i == drawnSelected);
    if (values[i] != drawnValues[i] || selectionMoved) {
      drawValue(i);
    }
    drawnValues[i] = values[i];
  }
  drawnSelected = selected;

  setBacklight((uint8_t)values[BACKLIGHT]);
}

// ---------- The serial line ----------

static void printColor() {
  const uint16_t color = candidateColor();
  const Rgb rgb = fromRgb565(color);

  char line[80];
  snprintf(line, sizeof(line), "COLOR 0x%04X rgb %d %d %d hsv %d %d %d backlight %d", color, rgb.red, rgb.green, rgb.blue, values[HUE],
           values[SATURATION], values[VALUE], values[BACKLIGHT]);
  consolePrintln(line);
}

// The bridge asks the version (v), before and after an update. What else it sends by itself (the weights, the journal) is ignored.
static void readSerial() {
  static char line[8];
  static uint8_t length = 0;

  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c != '\n' && c != '\r') {
      if (length < sizeof(line) - 1) {
        line[length++] = c;
      }
      continue;
    }

    line[length] = '\0';
    length = 0;
    if (strcmp(line, "v") == 0) {
      consolePrint("VERSION ");
      consolePrintln(strchr(VERSION, '=') + 1);
    }
  }
}

// ---------- The sketch ----------

// No double push here: a short push is then given at once
static CJMCU111 encoder(PIN_ENCODER_GA, PIN_ENCODER_GB, LONG_PUSH_MS, 0);

void setup() {
  // First of all, the machine is at rest: heater, pump and valve off (active high). They are never written again.
  for (const uint8_t pin : {(uint8_t)PIN_HEATER_RELAY, (uint8_t)PIN_PUMP_RELAY, (uint8_t)PIN_VALVE_RELAY}) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);
  }

  // The temperature sensor shares the SPI bus of the screen: not selected, it does not listen
  pinMode(PIN_MAX31865_CS, OUTPUT);
  digitalWrite(PIN_MAX31865_CS, HIGH);

  Serial.begin(115200);
  encoder.begin();

  // Drawn in the dark, as in the firmware: refresh() switches the backlight on
  beginDisplay();
  backToReference();
  drawReference();
  refresh();
  printColor();

  platformWatchdogStart();
}

void loop() {
  platformWatchdogKick();
  consolePassStart(true);
  readSerial();

  byte left = 0, right = 0;
  PushEvent push = PUSH_NONE;
  if (!encoder.update(left, right, push)) {
    return;
  }

  if (left != right) {
    const Range &range = RANGES[selected];
    values[selected] = constrain(values[selected] + (right - left) * range.step, range.lowest, range.highest);
  }

  if (push == PUSH_SHORT) {
    selected = (selected + 1) % PARAMETER_COUNT;
  } else if (push == PUSH_LONG) {
    backToReference();
  }

  refresh();
  if (left != right || push == PUSH_LONG) {
    printColor();
  }
}
