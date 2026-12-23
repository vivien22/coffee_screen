/*
  DigitalOutput: one on / off output of the board, active high: the relay of the heater, the SSR of the pump, the relay of the 3-way
  valve. It is the only place where these pins are written: what owns such an output (HeaterController, PumpController) decides when
  it is on, and in which order two of them switch; this class only knows the pin.

  It keeps no state and filters nothing: every set() is one write of the pin. An owner that wants to write only the changes
  (HeaterController) does it itself.

  begin() makes the pin an output and writes nothing: its owner sets the level right after, so that the outputs of a start are
  written in the order the owner chose (PumpController: the pump, then the valve).

  Header only: two lines of code, and a host test then needs no other source file to link.
*/

#pragma once
#include <Arduino.h>

class DigitalOutput {
  public:
    explicit DigitalOutput(uint8_t pin) : pin_(pin) {}

    // The pin becomes an output. The level is set by the owner, with set(), right after.
    void begin() { pinMode(pin_, OUTPUT); }

    // true = on = the pin high
    void set(bool on) { digitalWrite(pin_, on ? HIGH : LOW); }

  private:
    uint8_t pin_;
};
