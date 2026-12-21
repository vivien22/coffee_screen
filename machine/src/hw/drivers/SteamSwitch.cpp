// SteamSwitch.cpp: see SteamSwitch.h

#include "SteamSwitch.h"
#include "../../common/config/Config.h"

void SteamSwitch::begin() {
  pinMode(pin_, INPUT_PULLUP);
  raw_ = closed_ = (digitalRead(pin_) == LOW);   // the position at power-up is not a move
}

SwitchEvent SteamSwitch::update(uint32_t now) {
  const bool closed = (digitalRead(pin_) == LOW);
  if (closed != raw_) {
    raw_ = closed;
    changedAt_ = now;
  }
  if (raw_ != closed_ && (uint32_t)(now - changedAt_) >= STEAM_SWITCH_DEBOUNCE_MS) {
    closed_ = raw_;
    return closed_ ? SWITCH_CLOSED : SWITCH_OPENED;
  }
  return SWITCH_NONE;
}
