// A console line is sent to the R4 ONCE, or not at all: never again after a timeout, never kept for later. "g start" runs the pump
// (asked by the user 2026-12-27): sent twice or a minute late it would start a coffee nobody stands by.
// The functions are those of the firmware, cut out of src/bridge/main.cpp by run.sh (commands_of_main.inc), over a false R4 and a false web server.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <functional>
#include <string>
#include <vector>

#include "ActionRequest.h"
#include "CommandKind.h"
#include "ListAnswer.h"

// ----- What the functions use -----
static uint32_t clockMs = 1000;
static uint32_t millis() { return clockMs; }

static char answer[4096];
static size_t answerLength = 0;
static uint32_t lastDataMs = 0;
static bool collecting = false, quietRead = false;

struct FakeR4 {
  bool connected = true, writes = true;
  std::vector<std::string> sent;                                    // every write tried
  std::vector<std::pair<uint32_t, std::string>> says;               // what it will say, and when
  std::function<void()> onTick = [] {};

  bool isConnected() { return connected; }
  bool write(const uint8_t *data, size_t length) {
    sent.push_back(std::string(reinterpret_cast<const char *>(data), length));
    return writes;
  }
  void tick() {
    onTick();
    while (!says.empty() && (int32_t)(clockMs - says.front().first) >= 0) {
      if (collecting) {
        memcpy(answer + answerLength, says.front().second.data(), says.front().second.size());
        answerLength += says.front().second.size();
      }
      lastDataMs = clockMs;
      says.erase(says.begin());
    }
  }
} r4;

static void delay(uint32_t ms) { clockMs += ms; r4.tick(); }

typedef std::string String;
enum { HTTP_GET, HTTP_POST };
struct FakeWeb {
  int asked = HTTP_POST;
  std::string mark = "1", line;
  int status = 0;
  std::string body;

  int method() { return asked; }
  String header(const char *) { return mark; }
  String arg(const char *) { return line; }
  void sendHeader(const char *, const char *) {}
  void send(int code, const char *, const char *text) { status = code; body = text; }
  void send_P(int code, const char *, const char *text) { status = code; body = text; }
} web;

static int r4WriteLock, consoleLock;
static const int portMAX_DELAY = 0;
static void xSemaphoreTake(int, int) {}
static void xSemaphoreGive(int) {}
static bool sendJournalCopy() { return false; }
static void keepJournal(const char *, size_t) {}
static void endAnswer(int) { collecting = false; answer[answerLength] = '\0'; }

#include "commands_of_main.inc"

// ----- The tests -----
static void ask(void (*route)(), const char *line) {
  r4.sent.clear();
  web.line = line;
  web.status = 0;
  web.body.clear();
  route();
}
static bool sentOnce(const char *line) { return r4.sent.size() == 1 && r4.sent[0] == std::string(line) + "\n"; }

int main() {
  // The answer: known as finished when the R4 is quiet, whatever it says before it
  r4.says = {{clockMs + 30, "TARE\r\n"}, {clockMs + 180, "OK extraction\r\n"}};
  uint32_t from = clockMs;
  ask(handleCommand, "g start");
  assert(sentOnce("g start") && web.status == 200 && web.body == "TARE\r\nOK extraction\r\n" && clockMs - from < 700);

  // A turn is answered after its detents
  r4.says = {{clockMs + 500, "OK edit volume 40\r\n"}};
  ask(handleCommand, "g turn 20");
  assert(sentOnce("g turn 20") && web.status == 200 && web.body == "OK edit volume 40\r\n");

  // No answer: given up after the timeout, sent once, and nothing is sent afterwards
  from = clockMs;
  ask(handleCommand, "g start");
  assert(sentOnce("g start") && web.status == 504 && clockMs - from >= ANSWER_TIMEOUT_MS);
  r4.says = {{clockMs + 20, "HEAT 93 1\r\n"}};
  ask(handleCommand, "h");
  assert(sentOnce("h") && web.status == 200);

  // The write fails: said, not tried again
  r4.writes = false;
  ask(handleCommand, "g start");
  assert(sentOnce("g start") && web.status == 504);
  ask(handleSend, "g start");
  assert(sentOnce("g start") && web.status == 500);
  r4.writes = true;

  // The machine is off: refused, and nothing waits for its return
  r4.connected = false;
  ask(handleCommand, "g start");
  assert(r4.sent.empty() && web.status == 503);
  ask(handleSend, "g start");
  assert(r4.sent.empty() && web.status == 503);
  r4.connected = true;
  r4.says = {{clockMs + 20, "OK nothing to stop: rest, profile Flat\r\n"}};
  ask(handleCommand, "g stop");
  assert(sentOnce("g stop") && web.status == 200);

  // Switched off, then on again, while the answer is awaited
  from = clockMs;
  r4.onTick = [&] { r4.connected = !(clockMs - from >= 100 && clockMs - from < 300); };
  ask(handleCommand, "g start");
  assert(sentOnce("g start") && web.status == 504 && clockMs - from < 300);
  r4.onTick = [] {};
  r4.connected = true;

  // /send does not wait for the answer
  from = clockMs;
  ask(handleSend, "g stop");
  assert(sentOnce("g stop") && web.status == 200 && clockMs == from);

  // The trace of the boiler, as any other line
  r4.says = {{clockMs + 20, "TRACE on\r\n"}};
  ask(handleCommand, "t 1");
  assert(sentOnce("t 1") && web.status == 200 && web.body == "TRACE on\r\n");
  ask(handleSend, "t 0");
  assert(sentOnce("t 0") && web.status == 200);

  // Neither without POST nor without the header
  web.asked = HTTP_GET;
  ask(handleCommand, "g start");
  assert(r4.sent.empty() && web.status == 405);
  ask(handleCommand, "t 1");
  assert(r4.sent.empty() && web.status == 405);
  web.asked = HTTP_POST;
  web.mark = "";
  ask(handleSend, "g start");
  assert(r4.sent.empty() && web.status >= 400);
  web.mark = "1";

  // Two lines in one: refused whole
  ask(handleCommand, "g stop\ng start");
  assert(r4.sent.empty() && web.status == 400);

  printf("a console line is sent once: OK\n");
  return 0;
}
