// PushButton.cpp: see PushButton.h

#include "PushButton.h"
#include "../../common/config/Config.h"
#include "../platform/Contacts.h"

void PushButton::begin() {
  platformContactBegin(pin_);
  raw_ = down_ = platformContactClosed(pin_);   // a button that is held at power-up does nothing
  longGiven_ = true;                           // (nor its long push)
  pushGiven_ = false;                          // (nor its release)
}

ButtonEvent PushButton::update(uint32_t now) {
  const bool pushed = platformContactClosed(pin_);
  if (pushed != raw_) {
    raw_ = pushed;
    changedAt_ = now;
  }
  if (raw_ != down_ && (uint32_t)(now - changedAt_) >= PUSH_BUTTON_DEBOUNCE_MS) {
    down_ = raw_;
    if (down_) {
      downAt_ = now;
      longGiven_ = false;
      pushGiven_ = true;
      return BUTTON_PUSH;
    }
    if (pushGiven_) {
      pushGiven_ = false;
      return BUTTON_RELEASE;
    }
  }
  if (down_ && !longGiven_ && (uint32_t)(now - downAt_) >= LONG_PUSH_MS) {
    longGiven_ = true;
    return BUTTON_LONG;
  }
  return BUTTON_NONE;
}
