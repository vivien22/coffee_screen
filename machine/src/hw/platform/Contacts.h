/*
  Contacts: the buttons and the switches between a pin and GND (closed = low). Board specific: on the Nano R4 a pin of the
  microcontroller with its internal pull-up, read when it is asked; on the XIAO ESP32-S3 a bit of the I2C expander, read by the task of the
  bus (xiao_s3/), and what is given here is its last good reading.

  On the XIAO an expander that restarts reads as "every contact closed" (its pins come back as outputs at 0). Those levels are never given:
  see xiao_s3/ExpanderInputs.h.

  platformContactsLost(): the expander has given no good reading for 500 ms (ExpanderInputs::LOST_MS). The buttons read open whatever the hand does, so the
  start button cannot stop the pump: the control stops it, starts nothing and does not heat (SafetyRules::contactsFault(), contactsHeaterOff()). Never on the Nano R4, where a button is a pin.

  platformMachineOff(): the ON/OFF switch of the machine is open, as last read well. An expander that does not answer is not a switch that moves: the
  last position stands, and before any reading the machine is on. Always false on the Nano R4, which the switch powers.
*/

#pragma once
#include <Arduino.h>

#ifdef BOARD_XIAO_S3
void platformContactBegin(uint8_t pin);
bool platformContactClosed(uint8_t pin);
bool platformContactsLost();
bool platformMachineOff();
#else
inline void platformContactBegin(uint8_t pin) { pinMode(pin, INPUT_PULLUP); }
inline bool platformContactClosed(uint8_t pin) { return digitalRead(pin) == LOW; }
#ifdef ARDUINO_STUB
extern bool stubContactsLost;   // the host tests lose the expander of the XIAO
inline bool platformContactsLost() { return stubContactsLost; }
extern bool stubMachineOff;     // ...and open the ON/OFF switch
inline bool platformMachineOff() { return stubMachineOff; }
#else
inline bool platformContactsLost() { return false; }
inline bool platformMachineOff() { return false; }
#endif
#endif
