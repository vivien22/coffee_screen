/*
  MachineLink: the outside of a board that holds the Bluetooth scale and the network itself (the ESP32), as the application sees it.

      the control ──> MachineEvents (it extends it) ──> the link: a tare, the samples of a coffee, the journal that changed
      the link    ──> takeBattery(), takeWeight()   ──> the application, which gives them to the control as it does those of the console
      the application ──> machineIs()               ──> the link: when it may write in the flash

  It exists on the ESP32 only (link/LinkXiao.h, given to CoffeeMachine by the sketch). On the Nano R4 there is none: its scale and its network are
  those of the bridge, behind the USB console.

  Everything here is called by the main loop, in the middle of a pass: an implementation NEVER WAITS, neither for the radio nor for one of its own
  tasks. What takes time is done by those tasks, which touch nothing of the machine.
*/

#pragma once
#include <stdint.h>
#include "MachineEvents.h"

class MachineLink : public MachineEvents {
  public:
    // At the end of the start: the outputs are off, the settings loaded, the first screen shown. It starts its tasks and returns.
    virtual void begin() = 0;

    // The battery of the scale (%), once per connection and before its first weight. True: percent is a new one.
    virtual bool takeBattery(uint8_t &percent) = 0;

    // The newest weight of the scale (g), once each. A scale that is away gives none: that is how the control knows (SCALE_TIMEOUT_MS).
    virtual bool takeWeight(float &grams) = 0;

    // What the machine is, twice per pass: after the gestures, which may have started the pump, and at the end. flashQuiet: a write in the flash, which
    // stops both cores for some tens of ms, delays nothing now.
    virtual void machineIs(bool flashQuiet) = 0;

  protected:
    ~MachineLink() {}
};
