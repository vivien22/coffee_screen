/*
  Contacts: the buttons and the switches between a pin and GND (closed = low). Board specific: on the Nano R4 a pin of the
  microcontroller with its internal pull-up, read when it is asked; on the XIAO ESP32-S3 a bit of the I2C expander, read by the task of the
  bus (xiao_s3/), and what is given here is its last good reading.

  On the XIAO an expander that restarts reads as "every contact closed" (its pins come back as outputs at 0). Those levels are never given:
  see xiao_s3/ExpanderInputs.h.
*/

#pragma once
#include <Arduino.h>

#ifdef BOARD_XIAO_S3
void platformContactBegin(uint8_t pin);
bool platformContactClosed(uint8_t pin);
#else
inline void platformContactBegin(uint8_t pin) { pinMode(pin, INPUT_PULLUP); }
inline bool platformContactClosed(uint8_t pin) { return digitalRead(pin) == LOW; }
#endif
