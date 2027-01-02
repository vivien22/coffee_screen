// simulator: the real firmware on the PC, its screen live in the browser (README.md says why it is made this way).
//
//   usage: simulator <port> <page.html> [<data flash> [<journal>]]
//     the data flash is kept in that file from one run to the next; the journal: a saved answer to the letter j, whose coffees can be replayed
//   tools/display/simulator.sh builds it, starts it and opens the page.

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include "board.h"
#include "gestures.h"
#include "journal_files.h"
#include "pass_cost.h"
#include "plant.h"
#include "trace.h"
#include "web_server.h"

// Those of the firmware after the ones above: min and max are macros in Arduino.h
#include "journal_text.h"
#include "replay.h"
#include "src/app/CoffeeMachine.h"
#include "src/common/config/Config.h"
#include "src/core/storage/BootLog.h"
#include "src/hw/platform/Platform.h"
#include "EEPROM.h"
#include "Adafruit_GFX.h"

uint16_t frameBuffer[240 * 240];   // what the stub of the screen draws into

// What the stubs leave to the program that needs it
void platformWatchdogPrepare() {}
bool platformWatchdogStart() { return true; }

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
static bool blankAsked = false;     // with a data flash never written

enum Step { STEP_NONE, STEP_PASS, STEP_DRAWING };
static Step step = STEP_NONE;   // paused again after the next pass, or after the next one that draws

static void askStep(Step wanted) {
  step = wanted;
  boardPause(false);
}

// So many milliseconds of the machine, as fast as the speed allows, then paused: a script gets the same thing whatever the speed of the PC
static unsigned long goUntil = 0;   // 0: not asked
static bool goInside = false;       // it may stop in the middle of a pass: what a drawing shows on its way is on the glass too. It then also stops
                                    // sooner, at the end of each pass that drew: two of them can follow each other at once, and the picture
                                    // between the two is one that the machine meant

static void askGo(unsigned long ms, bool inside) {
  goUntil = stubNow + ms;
  goInside = inside;
  boardPause(false);
}

static void endGo() {
  if (goUntil && stubNow >= goUntil) {
    goUntil = 0;
    boardPause(true);
  }
}

static void endStep() {
  if (goInside && lastPass().pixels && goUntil) {
    goUntil = stubNow;
  }
  endGo();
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

// ---------- A coffee of the journal again (replay.h) ----------

static const unsigned long BEFORE_REPLAY_MS = 2500;   // the first weights and the battery of the scale, the filter of the probe

static std::vector<RecordedCoffee> coffees;   // of the journal that is open
static std::string journalName, journalMessage;
static int replayAsked = -1;                  // its place in the list: prepared at the restart of the board
static unsigned long replayPushAt = 0;

static void openJournal(const std::string &name, const std::string &text) {
  int refused;
  coffees = readJournalText(text, refused);
  journalName = name;
  journalMessage = std::to_string(coffees.size()) + " coffees with their curve" + (refused ? ", " + std::to_string(refused) + " curves not read" : "");
}

static void prepareReplay() {
  replayCancel();
  replayPushAt = 0;
  if (replayAsked >= 0) {
    const RecordedCoffee &coffee = coffees[replayAsked];
    replayPrepare(coffee);
    plantReplay(coffee.entry.weighed, replayFirstCelsius());
    replayAsked = -1;
    coffeesLeft = 0;
  }
}

static void followReplay() {
  if (replayWaits() && !replayPushAt) {
    replayPushAt = stubNow + BEFORE_REPLAY_MS;
  }
  if (replayPushAt && replayWaits() && stubNow >= replayPushAt) {
    replayPushAt = stubNow + BEFORE_REPLAY_MS;   // (again, should the first one be refused)
    gesture("start short");
  }
  if (replayFollow(machine->snapshot().active)) {
    gesture("start short");   // the user stopped that coffee
  }
}

// ---------- The console of the machine ----------

static const size_t CONSOLE_KEPT = 3000;   // the end of what it printed
static std::string consoleText;
static const size_t CONSOLE_FOR_SCRIPT = 1 << 20;   // a whole journal with its curves is 50 KB
static std::string consoleForScript;                // all of it since a script last took it

static void readConsole() {
  plantHears(Serial.out);
  if (Serial.out.find("NEWSHOT") != std::string::npos) {
    replayWritten();
  }
  consoleText += Serial.out;
  if (consoleForScript.size() < CONSOLE_FOR_SCRIPT) {
    consoleForScript += Serial.out;
  }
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
       << ",\"scale\":" << plantScale() << ",\"cup\":" << plantCup() << ",\"water\":" << plantWater() << ",\"plant\":" << quoted(plantText())
       << ",\"tank\":" << plantTank() << ",\"speed\":" << boardSpeed() << ",\"paused\":" << boardPaused() << ",\"console\":" << quoted(consoleText)
       << ",\"replay\":" << quoted(replayResult())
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

// The journals that can be opened, and the coffees of the one that is
static std::string journalsText(const std::string &message) {
  std::ostringstream json;
  json << "{\"message\":" << quoted(message) << ",\"open\":" << quoted(journalName) << ",\"files\":[";
  const char *comma = "";
  for (const std::string &name : savedJournals()) {
    json << comma << quoted(name);
    comma = ",";
  }
  json << "],\"coffees\":[";
  comma = "";
  for (const RecordedCoffee &coffee : coffees) {
    json << comma << quoted(coffee.line);
    comma = ",";
  }
  json << "]}";
  return json.str();
}

// What is asked of the journals, by its path; the answer is always the list
//   /journals              nothing more
//   /journals/read         the machine is asked for its journal (some seconds), which is kept and opened
//   /journals/open <name>  a copy
//   /journals/text <text>  a file chosen in the page
static HttpReply answerJournals(const std::string &path, const std::string &body) {
  std::string name = body, text, message;
  bool found = false;
  if (path == "/journals/read") {
    found = readFromMachine(name, message) && openSavedJournal(name, text);   // without the lock: the machine goes on meanwhile
  } else if (path == "/journals/open") {
    found = openSavedJournal(name, text);
  } else if (path == "/journals/text") {
    found = true;
    name = "the file chosen";
    text = body;
  }
  std::lock_guard<std::mutex> lock(boardLock);
  if (found) {
    openJournal(name, text);
  }
  if (found || message.empty()) {
    message += (message.empty() ? "" : " ") + journalMessage;
  }
  return {"application/json", journalsText(message)};
}

// What the page asks for, one thing in words: a gesture (gestures.h), or
//   console <line>     to the serial console of the machine (console/SerialConsole.h): "s volume 36" sets the volume
//   scale on|off       the scale is there, or gone
//   cup on|off         an empty cup is put on the scale, or the cup is taken with its coffee
//   water on|off       the pump finds water, or not
//   wand open|closed   the tap of the steam wand
//   transducer on|off  the pressure transducer answers, or its wire is cut
//   boiler <celsius>   the boiler is at that temperature now
//   probe <celsius>    the probe stays at that one, whatever the heater does (0: it follows the boiler again)
//   hand <grams>       a hand on the cup: the scale reads that much more (less than 0: the cup is lifted), until "hand 0"
//   puck <x> [<e>]     the resistance of the next pucks, 1: the usual one; e: the water opens them, 0.03 = half is lost after 33 ml (0 without)
//   dimmer early       the dimmer had its 5 V before the mains: it answers 0 Hz until it is reset
//   tank <percent>     the level its sensor sees, -1: no sensor. The firmware looks for the sensor at its start: it restarts
//   cost on|off        whether a drawing takes its time (pass_cost.h)
//   speed <x>          1: real time, 0.1: slow motion, 0: as fast as the PC can
//   pause | run | pass | drawing      stopped, going on, one pass more, up to the end of the next pass that draws
//   coffee flow|scale  a coffee of 36 ml, or of 36 g on the scale
//   past <count>       that many coffees at once, for the past coffees
//   replay <n>         the coffee at that place of the journal that is open, from 0: the board restarts with its settings, then it runs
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
  if (what == "cup") {
    plantSetCup(value == "on");
    return true;
  }
  if (what == "wand") {
    plantSetWand(value == "open");
    return true;
  }
  if (what == "transducer") {
    plantSetTransducer(value == "on");
    return true;
  }
  if (what == "water") {
    plantSetWater(value == "on");
    return true;
  }
  if (what == "hand") {
    plantSetHand(atof(value.c_str()));
    return true;
  }
  if (what == "puck") {
    double factor = 1, erosion = 0;
    sscanf(value.c_str(), "%lf %lf", &factor, &erosion);
    plantSetPuck(factor, erosion);
    return true;
  }
  if (words == "dimmer early") {
    stubDimmer.calibrated = false;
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
  if (what == "replay") {
    replayAsked = atoi(value.c_str());
    if (replayAsked < 0 || replayAsked >= (int)coffees.size()) {
      replayAsked = -1;
      return false;
    }
    replayCancel();   // the result shown is not the one asked for any more
    restartAsked = true;
    boardPause(false);
    return true;
  }
  if (words == "restart" || words == "blank") {
    blankAsked = words == "blank";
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
  // For a script (trials_simulator.py): so many milliseconds of the machine (askGo), answered once they are over with the machine as it is then: at the end
  // of a pass, or (/step) also in the middle of a drawing, and sooner than asked at the end of one...
  if (path == "/go" || path == "/step") {
    std::lock_guard<std::mutex> lock(boardLock);
    askGo(atoi(body.c_str()), path == "/step");
    boardWaitForPause();
    return {"application/json", traceStop(machine->snapshot())};
  }
  // ...what changed, and what was printed, since it last asked
  if (path == "/trace" || path == "/console") {
    std::lock_guard<std::mutex> lock(boardLock);
    if (path == "/trace") {
      return {"application/json", traceTake()};
    }
    std::string printed;
    printed.swap(consoleForScript);
    return {"text/plain", printed};
  }
  if (path.compare(0, 9, "/journals") == 0) {
    return answerJournals(path, body);
  }
  if (path == "/do") {
    std::lock_guard<std::mutex> lock(boardLock);
    return {"text/plain", obey(body) ? "ok" : "not understood"};
  }
  return {};
}

// ---------- The program ----------

int main(int argc, char **argv) {
  if (argc < 3 || argc > 5) {
    fprintf(stderr, "usage: simulator <port> <page.html> [<data flash> [<journal>]]\n");
    return 2;
  }
  pagePath = argv[2];
  flashPath = argc > 3 ? argv[3] : "";
  const char *bridge = getenv("BRIDGE");
  journalFilesBegin(pagePath.substr(0, pagePath.find_last_of("/\\") + 1) + "journals", bridge && *bridge ? bridge : "coffee-screen.local");
  if (argc > 4) {
    openJournal(argv[4], fileText(argv[4]));
  }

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
    if (goInside) {
      endGo();
    }
  });
  passCostBegin();

  // setup() and loop() of coffee_screen.ino
  std::lock_guard<std::mutex> lock(boardLock);
  for (;;) {
    restartAsked = false;
    // The same start each time, for a script: at a whole ms, the model of the machine at the start of its steps, and no start of before left to
    // note in the data flash (the firmware of a board loses it with its RAM; here it would write it now, or not, for 50 ms)
    bootLogWrite();
    if (blankAsked) {
      blankAsked = false;
      memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    }
    passCostSkip();
    boardWholeMs();
    plantRestart();
    prepareReplay();
    // The one before is there until the new one has started: the pulses of the water that still flows go to it until then
    const std::unique_ptr<CoffeeMachine> before = std::move(machine);
    machine.reset(new CoffeeMachine);
    machine->begin();
    while (!restartAsked) {
      passStart();
      machine->update();
      passEnd();

      plantFollow(machine->snapshot());
      traceFollow(machine->snapshot());
      readConsole();
      saveFlash();
      makeCoffees();
      followReplay();
      endStep();
      boardWaitWhilePaused();
    }
  }
}
