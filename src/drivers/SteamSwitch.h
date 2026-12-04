/*
  SteamSwitch: the two position switch of the steaming mode, between its pin and GND (the internal pull-up is used: no resistor).
  Closed = steam, open = brewing.

  The level has to stay STEAM_SWITCH_DEBOUNCE_MS to count. update() gives each change of position once, when it counts. The position
  found at power-up gives nothing: only a move of the switch does. What a move does is decided by the machine.
*/

#pragma once
#include <Arduino.h>

enum SwitchEvent : uint8_t { SWITCH_NONE, SWITCH_CLOSED, SWITCH_OPENED };

class SteamSwitch {
  public:
    explicit SteamSwitch(uint8_t pin) : pin_(pin) {}

    void begin();

    // Call on every pass
    SwitchEvent update(uint32_t now);

  private:
    uint8_t pin_;
    bool raw_ = false;          // the level now (true = closed) ...
    bool closed_ = false;       // ... and the debounced one
    uint32_t changedAt_ = 0;    // when the level last changed
};
