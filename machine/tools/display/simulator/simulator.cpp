// simulator: the real firmware on the PC, its screen live in the browser (README.md says why it is made this way).
//
//   usage: simulator <port> <page.html>
//   tools/display/simulator.sh builds it, starts it and opens the page.

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include "board.h"
#include "gestures.h"
#include "pass_cost.h"
#include "web_server.h"

#include "src/app/CoffeeMachine.h"
#include "src/common/config/Config.h"
#include "src/hw/platform/Platform.h"
#include "EEPROM.h"
#include "SPI.h"
#include "Adafruit_GFX.h"

uint16_t frameBuffer[240 * 240];   // what the stub of the screen draws into

// What the stubs leave to the program that needs it
void platformWatchdogPrepare() {}
bool platformWatchdogStart() { return true; }
void platformPulsesBegin() {}

// ---------- The probe ----------

// The register of the MAX31865 for that temperature of the probe (PT100, Callendar-Van Dusen), as the tests make it (MachineRig.h)
static uint16_t rtdRegister = 0;

static void setProbe(double celsius) {
  const double ohms = RNOMINAL * (1 + 3.9083e-3 * celsius - 5.775e-7 * celsius * celsius);
  rtdRegister = (uint16_t)((uint16_t)(ohms / RREF * 32768.0 + 0.5) << 1);
}

// One byte of the SPI bus: the address of the RTD register, then its two bytes. Every other register reads 0 (no fault).
static uint8_t probeByte(uint8_t sent) {
  static int next = -1;
  if (sent != 0) {
    next = sent == 0x01 ? 0 : -1;
    return 0;
  }
  if (next < 0) {
    return 0;
  }
  return next++ == 0 ? (uint8_t)(rtdRegister >> 8) : (uint8_t)rtdRegister;
}

// ---------- The page ----------

static std::string pagePath;

static std::string fileText(const std::string &path) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

// A pass: when it began (ms), its length (ms), its pixels, windows and blocks of the data flash
static std::string passText(const Pass &pass) {
  std::ostringstream json;
  json << "[" << pass.at << "," << pass.micros / 1000 << "," << pass.pixels << "," << pass.windows << "," << pass.flashBlocks << "]";
  return json.str();
}

// The state beside the picture, as JSON
static std::string stateText() {
  std::ostringstream json;
  json << "{\"ms\":" << stubNow << ",\"backlight\":" << stubPins[PIN_TFT_BL] << ",\"steam\":" << steamSwitchClosed()
       << ",\"passes\":" << passCount() << ",\"longest\":" << longestOfTheSecond() / 1000 << ",\"cost\":" << passCostOn()
       << ",\"drawing\":" << passText(lastDrawing()) << ",\"long\":[";
  const char *comma = "";
  for (const Pass &pass : longPasses()) {
    json << comma << passText(pass);
    comma = ",";
  }
  json << "]}";
  return json.str();
}

// What the page asks for, one thing in words: a gesture (gestures.h), or
//   console <line>     to the serial console of the machine (console/SerialConsole.h): "s volume 36" sets the volume
//   probe <celsius>    the temperature of the probe
//   cost on|off        whether a drawing takes its time (pass_cost.h)
static bool obey(const std::string &words) {
  const size_t space = words.find(' ');
  const std::string what = words.substr(0, space), value = space == std::string::npos ? "" : words.substr(space + 1);

  if (what == "console") {
    Serial.in += value + "\n";
    return true;
  }
  if (what == "probe") {
    setProbe(atof(value.c_str()));
    return true;
  }
  if (what == "cost") {
    passCostSet(value == "on");
    return true;
  }
  return gesture(words);
}

static HttpReply answerPage(const std::string &path, const std::string &body) {
  if (path == "/") {
    return {"text/html; charset=utf-8", fileText(pagePath)};   // read each time: a change of the page is a reload
  }
  if (path == "/frame") {   // the pixels (RGB565, little endian), then the state of the same instant
    std::lock_guard<std::mutex> lock(boardLock);
    return {"application/octet-stream", std::string((const char *)frameBuffer, sizeof(frameBuffer)) + stateText()};
  }
  if (path == "/do") {
    std::lock_guard<std::mutex> lock(boardLock);
    return {"text/plain", obey(body) ? "ok" : "not understood"};
  }
  return {};
}

// ---------- The program ----------

int main(int argc, char **argv) {
  if (argc != 3) {
    fprintf(stderr, "usage: simulator <port> <page.html>\n");
    return 2;
  }
  pagePath = argv[2];

  // The board before its firmware starts: nothing pushed (pull-ups), a data flash never written, a hot boiler
  for (int pin : {PIN_ENCODER_GA, PIN_ENCODER_GB, PIN_START_BUTTON, PIN_SELECT_BUTTON, PIN_STEAM_SWITCH}) {
    stubPins[pin] = HIGH;
  }
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  setProbe(BREWING_TEMPERATURE_MAX);
  SPI.hook = probeByte;
  stubDelayHook = [](unsigned long ms) { boardSpend(ms * 1000.0); };

  if (!startWebServer(atoi(argv[1]), answerPage)) {
    fprintf(stderr, "port %s is taken: does a simulator already run?\n", argv[1]);
    return 1;
  }

  boardStart();
  boardEveryMs(moveHand);
  passCostBegin();

  // setup() and loop() of coffee_screen.ino
  std::lock_guard<std::mutex> lock(boardLock);
  static CoffeeMachine machine;
  machine.begin();
  for (;;) {
    passStart();
    machine.update();
    passEnd();
    Serial.out.clear();   // nobody reads the console
  }
}
