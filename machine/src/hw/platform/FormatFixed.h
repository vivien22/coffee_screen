/*
  FormatFixed: a number as text for the lines of the serial console, without the float printing of printf.

  It lives in platform/, beside ConsoleOut: the calibration of the pressure (pump/) and the console (console/) both write such lines,
  and this is the lowest layer both may include. Pure code, no dependency on the board: the host tests build it as it is.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>

// "9.42" (two decimals) or "9.4" (one), no float printing (the board's printf has none): used by the lines of the calibration
void formatFixed(char *out, size_t size, float value, uint8_t decimals);
