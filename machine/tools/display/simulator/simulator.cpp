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
#include "plant.h"
#include "web_server.h"

#include "src/app/CoffeeMachine.h"
#include "src/common/config/Config.h"
#include "src/hw/platform/Platform.h"
#include "EEPROM.h"
#include "Adafruit_GFX.h"

uint16_t frameBuffer[240 * 240];   // what the stub of the screen draws into

// What the stubs leave to the program that needs it
void platformWatchdogPrepare() {}
bool platformWatchdogStart() { return true; }
void platformPulsesBegin() {}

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
       << ",\"scale\":" << plantScale() << ",\"water\":" << plantWater() << ",\"plant\":\"" << plantText() << "\""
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
//   scale on|off       the scale is there, or gone
//   water on|off       the pump finds water, or not
//   boiler <celsius>   the boiler is at that temperature now
//   probe <celsius>    the probe stays at that one, whatever the heater does (0: it follows the boiler again)
//   cost on|off        whether a drawing takes its time (pass_cost.h)
static bool obey(const std::string &words) {
  const size_t space = words.find(' ');
  const std::string what = words.substr(0, space), value = space == std::string::npos ? "" : words.substr(space + 1);

  if (what == "console") {
    Serial.in += value + "\n";
    return true;
  }
  if (what == "probe") {
    plantHoldProbe(atof(value.c_str()));
    return true;
  }
  if (what == "boiler") {
    plantSetBoiler(atof(value.c_str()));
    return true;
  }
  if (what == "scale") {
    plantSetScale(value == "on");
    return true;
  }
  if (what == "water") {
    plantSetWater(value == "on");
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
  plantBegin();
  stubDelayHook = [](unsigned long ms) { boardSpend(ms * 1000.0); };

  if (!startWebServer(atoi(argv[1]), answerPage)) {
    fprintf(stderr, "port %s is taken: does a simulator already run?\n", argv[1]);
    return 1;
  }

  boardStart();
  boardEveryMs([] {
    moveHand();
    plantStep();
  });
  passCostBegin();

  // setup() and loop() of coffee_screen.ino
  std::lock_guard<std::mutex> lock(boardLock);
  static CoffeeMachine machine;
  machine.begin();
  for (;;) {
    passStart();
    machine.update();
    passEnd();
    plantFollow(machine.snapshot());
    plantHears(Serial.out);
    Serial.out.clear();
  }
}
