/*
  ConsoleOut: what the serial console says (the debugging command d included), without waiting for the other end.

  The USB write of the R4 waits, with no limit, until the host has read: a host that stops reading in the middle of an answer would
  keep the loop there until the watchdog resets the board. Here no more is written than what the USB buffer can take at once; when
  nothing is read for a while, the rest of the answer is dropped. While nothing runs the watchdog is fed meanwhile and the wait may be
  longer; while the pump may run it is very short.

  Call consoleStart() before each answer. Test: test/test_serial_console.cpp.
*/

#pragma once
#include <Arduino.h>

// A new answer. idle: nothing runs (no pump)
void consoleStart(bool idle);

// Called by consoleStart() before the new answer: the journal that is being sent piece by piece ends its line first, so that the
// other answer never lands in the middle of one of its lines (drivers/SerialConsole.cpp). nullptr: nothing.
void consoleSetBeforeAnswer(void (*beforeAnswer)());

// The rest of the current answer was dropped (the other end stopped reading)
bool consoleDropped();

void consolePrint(const char *text);
void consolePrintln(const char *text);
