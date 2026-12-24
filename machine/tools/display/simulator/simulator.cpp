// simulator: the real firmware on the PC, its screen live in the browser (README.md says why it is made this way).
//
//   usage: simulator <port> <page.html> [<data flash>]     the data flash is kept in that file from one run to the next
//   tools/display/simulator.sh builds it, starts it and opens the page.

#include <cstdio>
#include <fstream>
#include <memory>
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

static std::unique_ptr<CoffeeMachine> machine;

// ---------- The data flash, kept in a file: the settings and the past coffees are there at the next start ----------

static std::string flashPath;   // empty: it is lost at the end

static void loadFlash() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));   // never written
  std::ifstream(flashPath, std::ios::binary).read((char *)EEPROM.mem, sizeof(EEPROM.mem));
}

static void saveFlash() {
  static int saved = 0;
  if (!flashPath.empty() && EEPROM.blockOps != saved) {
    saved = EEPROM.blockOps;
    std::ofstream(flashPath, std::ios::binary).write((const char *)EEPROM.mem, sizeof(EEPROM.mem));
  }
}

// ---------- Restart, step by step ----------

static bool restartAsked = false;   // done between two passes

enum Step { STEP_NONE, STEP_PASS, STEP_DRAWING };
static Step step = STEP_NONE;   // paused again after the next pass, or after the next one that draws

static void askStep(Step wanted) {
  step = wanted;
  boardPause(false);
}

static void endStep() {
  if (step == STEP_PASS || (step == STEP_DRAWING && lastPass().pixels)) {
    step = STEP_NONE;
    boardPause(true);
  }
}

// ---------- Coffees made without a hand ----------

static const unsigned long BEFORE_COFFEE_MS = 2000;    // the settings and the first weights arrive
static const unsigned long AFTER_COFFEE_MS = 15000;    // its line and its curve are written in the data flash

static int coffeesLeft = 0;
static bool hurried = false;               // as fast as the PC can until they are made
static bool volumeSet = false;             // for the next one
static unsigned long nextCoffeeAt = 0;

// `count` coffees of 36, or around it when there are several: they are told apart on the screen
static void askCoffees(int count, bool hurry) {
  coffeesLeft = count;
  hurried = hurry;
  volumeSet = false;
  nextCoffeeAt = stubNow;
  boardPause(false);
  if (hurry) {
    boardSetSpeed(0);
  }
}

static void makeCoffees() {
  const MachineSnapshot &now = machine->snapshot();
  if (now.active || now.settlePending) {
    nextCoffeeAt = stubNow + AFTER_COFFEE_MS;
  }
  if (stubNow < nextCoffeeAt) {
    return;
  }
  if (coffeesLeft > 0) {
    // First the volume, then the push: written in the data flash at once, it keeps the loop about 100 ms, and a short push would be missed
    if (!volumeSet) {
      Serial.in += "s volume " + std::to_string(36 - 2 * (coffeesLeft - 1)) + "\n";
    } else {
      gesture("start short");
      coffeesLeft--;   // (refused, by the steaming mode for example: the next one is tried all the same)
    }
    volumeSet = !volumeSet;
    nextCoffeeAt = stubNow + BEFORE_COFFEE_MS;
  } else if (hurried) {
    hurried = false;
    boardSetSpeed(1);
  }
}

// ---------- The console of the machine ----------

static const size_t CONSOLE_KEPT = 3000;   // the end of what it printed
static std::string consoleText;

static void readConsole() {
  plantHears(Serial.out);
  consoleText += Serial.out;
  Serial.out.clear();
  if (consoleText.size() > CONSOLE_KEPT) {
    consoleText.erase(0, consoleText.size() - CONSOLE_KEPT);
  }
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

// Between quotes, for JSON
static std::string quoted(const std::string &text) {
  std::string out = "\"";
  for (char c : text) {
    if (c == '\n') {
      out += "\\n";
    } else if (c == '"' || c == '\\') {
      out += std::string("\\") + c;
    } else if (c >= ' ' && c < 127) {
      out += c;
    }
  }
  return out + "\"";
}

// The state beside the picture, as JSON
static std::string stateText() {
  std::ostringstream json;
  json << "{\"ms\":" << stubNow << ",\"backlight\":" << stubPins[PIN_TFT_BL] << ",\"steam\":" << steamSwitchClosed()
       << ",\"scale\":" << plantScale() << ",\"water\":" << plantWater() << ",\"plant\":" << quoted(plantText())
       << ",\"tank\":" << plantTank() << ",\"speed\":" << boardSpeed() << ",\"paused\":" << boardPaused() << ",\"console\":" << quoted(consoleText)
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
//   tank <percent>     the level its sensor sees, -1: no sensor. The firmware looks for the sensor at its start: it restarts
//   cost on|off        whether a drawing takes its time (pass_cost.h)
//   speed <x>          1: real time, 0.1: slow motion, 0: as fast as the PC can
//   pause | run | pass | drawing      stopped, going on, one pass more, up to the end of the next pass that draws
//   coffee flow|scale  a coffee of 36 ml, or of 36 g on the scale
//   past <count>       that many coffees at once, for the past coffees
//   restart | blank    the board restarts, blank: with a data flash never written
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
  if (what == "tank") {
    const int percent = atoi(value.c_str());
    restartAsked = (percent < 0) != (plantTank() < 0);
    plantSetTank(percent);
    return true;
  }
  if (what == "speed") {
    boardSetSpeed(atof(value.c_str()));
    boardPause(false);
    return true;
  }
  if (words == "pause" || words == "run") {
    boardPause(words == "pause");
    return true;
  }
  if (words == "pass" || words == "drawing") {
    askStep(words == "pass" ? STEP_PASS : STEP_DRAWING);
    return true;
  }
  if (what == "coffee") {
    plantSetScale(value == "scale");
    askCoffees(1, false);
    return true;
  }
  if (what == "past") {
    askCoffees(atoi(value.c_str()), true);
    return true;
  }
  if (words == "restart" || words == "blank") {
    if (words == "blank") {
      memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    }
    restartAsked = true;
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
  if (argc != 3 && argc != 4) {
    fprintf(stderr, "usage: simulator <port> <page.html> [<data flash>]\n");
    return 2;
  }
  pagePath = argv[2];
  flashPath = argc == 4 ? argv[3] : "";

  // The board before its firmware starts: nothing pushed (pull-ups), a hot boiler
  for (int pin : {PIN_ENCODER_GA, PIN_ENCODER_GB, PIN_START_BUTTON, PIN_SELECT_BUTTON, PIN_STEAM_SWITCH}) {
    stubPins[pin] = HIGH;
  }
  loadFlash();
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
  for (;;) {
    restartAsked = false;
    machine.reset(new CoffeeMachine);
    machine->begin();
    while (!restartAsked) {
      passStart();
      machine->update();
      passEnd();

      plantFollow(machine->snapshot());
      readConsole();
      saveFlash();
      makeCoffees();
      endStep();
      boardWaitWhilePaused();
    }
  }
}
