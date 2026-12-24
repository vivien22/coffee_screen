// gestures.cpp: see gestures.h

#include <cstdlib>
#include <map>
#include "gestures.h"
#include "Arduino.h"
#include "src/common/config/Config.h"

// The times of a hand
static const unsigned long SHORT_PUSH_MS = 80;
static const unsigned long BETWEEN_PUSHES_MS = 150;   // of a double push
static const unsigned long LONG_HOLD_MS = LONG_PUSH_MS + 100;
static const unsigned long EDGE_MS = 5;               // between two edges of the encoder: a detent has four, a quick hand makes 50 a second

// The levels to come, by their time (two at the same time: in the order they were asked)
struct Level {
  uint8_t pin;
  uint8_t level;
};
static std::multimap<unsigned long, Level> toCome;

// The encoder is busy with the detents asked until then
static unsigned long turningUntil = 0;

static void setAt(unsigned long at, uint8_t pin, uint8_t level) {
  toCome.insert({at, {pin, level}});
}

void moveHand() {
  while (!toCome.empty() && toCome.begin()->first <= stubNow) {
    const Level next = toCome.begin()->second;
    toCome.erase(toCome.begin());
    stubPins[next.pin] = next.level;
    stubInterrupt(next.pin);   // (nothing for a pin without a routine)
  }
}

// A push of a button between its pin and the ground, of that length
static void push(uint8_t pin, unsigned long at, unsigned long length) {
  setAt(at, pin, LOW);
  setAt(at + length, pin, HIGH);
}

static bool pushGesture(uint8_t pin, const std::string &how) {
  static std::map<uint8_t, unsigned long> downAt;
  if (how == "down") {
    downAt[pin] = stubNow;
    setAt(stubNow, pin, LOW);
  } else if (how == "up") {
    // A tap is short on the clock of the PC: in slow motion it would be shorter than the debounce
    const unsigned long earliest = downAt[pin] + SHORT_PUSH_MS;
    setAt(earliest > stubNow ? earliest : stubNow, pin, HIGH);
  } else if (how == "short") {
    push(pin, stubNow, SHORT_PUSH_MS);
  } else if (how == "long") {
    push(pin, stubNow, LONG_HOLD_MS);
  } else if (how == "double") {
    push(pin, stubNow, SHORT_PUSH_MS);
    push(pin, stubNow + SHORT_PUSH_MS + BETWEEN_PUSHES_MS, SHORT_PUSH_MS);
  } else {
    return false;
  }
  return true;
}

// One detent: the four edges of drivers/CJMCU111.h. The line that falls first says the way.
static void turnOnce(bool right) {
  const uint8_t first = right ? PIN_ENCODER_GB : PIN_ENCODER_GA;
  const uint8_t second = right ? PIN_ENCODER_GA : PIN_ENCODER_GB;
  const unsigned long at = turningUntil > stubNow ? turningUntil : stubNow;
  setAt(at, first, LOW);
  setAt(at + EDGE_MS, second, LOW);
  setAt(at + 2 * EDGE_MS, first, HIGH);
  setAt(at + 3 * EDGE_MS, second, HIGH);
  turningUntil = at + 4 * EDGE_MS;
}

bool steamSwitchClosed() { return stubPins[PIN_STEAM_SWITCH] == LOW; }

bool gesture(const std::string &words) {
  const size_t space = words.find(' ');
  if (space == std::string::npos) {
    return false;
  }
  const std::string what = words.substr(0, space), how = words.substr(space + 1);

  if (what == "start") return pushGesture(PIN_START_BUTTON, how);
  if (what == "select") return pushGesture(PIN_SELECT_BUTTON, how);
  if (what == "encoder") return pushGesture(PIN_ENCODER_GA, how);   // a push pulls Ga alone
  if (what == "turn") {
    for (int left = atoi(how.c_str()); left != 0; left += left > 0 ? -1 : 1) {
      turnOnce(left > 0);
    }
    return true;
  }
  if (what == "steam" && (how == "on" || how == "off")) {
    setAt(stubNow, PIN_STEAM_SWITCH, how == "on" ? LOW : HIGH);
    return true;
  }
  return false;
}
