/*
  MachineSwitch: the ON/OFF switch of the machine, without its bounces. Only on a board that stays powered with the machine off (the ESP32: its
  contact is read by platform/Contacts.h); on the Nano R4 the switch cuts the board itself, and this always says "on".

  A new position counts once it has held MACHINE_SWITCH_HOLD_MS: a spike on the wire while the pump runs must not end a coffee. The position at the
  start counts at once. What is done about it: MachineControl::checkMachineSwitch().

  Pure logic: test/test_machine_switch.cpp.
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

class MachineSwitch {
  public:
    void begin(bool off) { off_ = off; moving_ = false; }

    // Once per pass, with the contact as it reads. Returns off()
    bool update(bool off, uint32_t now) {
      if (off == off_) {
        moving_ = false;
      } else if (!moving_) {
        moving_ = true;
        since_ = now;
      } else if ((uint32_t)(now - since_) >= MACHINE_SWITCH_HOLD_MS) {
        begin(off);
      }
      return off_;
    }

    bool off() const { return off_; }

  private:
    bool off_ = false;
    bool moving_ = false;    // the contact reads the other position since since_
    uint32_t since_ = 0;
};
