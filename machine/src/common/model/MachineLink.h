/*
  MachineLink: the outside of a board that holds the Bluetooth scale and the network itself (the ESP32), as the application sees it.

      the control ──> MachineEvents (it extends it) ──> the link: a tare, the samples of a coffee, the journal that changed
      the link    ──> takeBattery(), takeWeight()   ──> the application, which gives them to the control as it does those of the console
      the link    ──> read() (ConsoleSource)        ──> the console: a line that came by the network, read as one typed on the USB port
      the application ──> machineIs()               ──> the link: what the network tells of the machine, and when it may write in the flash
      the link    ──> restartAsked()                ──> the control, which restarts the board at rest, once all is written

  It exists on the ESP32 only (link/LinkXiao.h, given to CoffeeMachine by the sketch). On the Nano R4 there is none: its scale and its network are
  those of the bridge, behind the USB console.

  Everything here is called by the main loop, in the middle of a pass: an implementation NEVER WAITS, neither for the radio nor for one of its own
  tasks. What takes time is done by those tasks, which touch nothing of the machine.
*/

#pragma once
#include <stdint.h>
#include "ConsoleSource.h"
#include "MachineEvents.h"

// What the machine is, copied by the link: its tasks never look at the machine itself
struct MachineNow {
  bool flashQuiet;         // a write in the flash, which stops both cores for some tens of ms, delays nothing now
  bool machineOff;         // its ON/OFF switch is open
  bool temperatureValid;
  float celsius;           // as shown
  bool boiler;             // the setting: the boiler may heat
  bool probeSilent;        // the probe is not read any more, so the heater is off (SafetyRules::probeSilentHeaterOff())
};

class MachineLink : public MachineEvents, public ConsoleSource {
  public:
    // At the end of the start: the outputs are off, the settings loaded, the first screen shown. It starts its tasks and returns.
    virtual void begin() = 0;

    // The battery of the scale (%), once per connection and before its first weight. True: percent is a new one.
    virtual bool takeBattery(uint8_t &percent) = 0;

    // The newest weight of the scale (g), once each. A scale that is away gives none: that is how the control knows (SCALE_TIMEOUT_MS).
    virtual bool takeWeight(float &grams) = 0;

    // Twice per pass: after the gestures, which may have started the pump, and at the end
    virtual void machineIs(const MachineNow &now) = 0;

    // The board is to be restarted (a new firmware is written, or the network is stuck). The control chooses when (MachineControl::askRestart())
    virtual bool restartAsked() const = 0;

  protected:
    ~MachineLink() {}
};
