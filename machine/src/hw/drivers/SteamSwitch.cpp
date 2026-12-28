// SteamSwitch.cpp: see SteamSwitch.h

#include "SteamSwitch.h"
#include "../../common/config/Config.h"
#include "../platform/Contacts.h"

void SteamSwitch::begin() {
  platformContactBegin(pin_);
  raw_ = closed_ = platformContactClosed(pin_);   // the position at power-up is not a move
}

SwitchEvent SteamSwitch::update(uint32_t now) {
  const bool closed = platformContactClosed(pin_);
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
