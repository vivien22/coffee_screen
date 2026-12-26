/*
  ConsoleOut: what the serial console says (the debugging command d included), without waiting long for the other end.

  The USB write of the R4 waits, with no limit, until the host has read: a host that stops reading in the middle of an answer would
  keep the loop there until the watchdog resets the board. Here no more is written than what the USB buffer can take at once, and the
  wait for room in it is limited.

  The limit belongs to the PASS of the main loop, not to each answer: one pass answers every letter and every line that came, so
  waits counted per answer would add up (ten letters to a reader that stalls: ten waits in one pass). consolePassStart() gives the
  pass its budget, every answer of the pass draws on it, and once it is spent the rest of what the pass prints is dropped at once.
  The budget is the time spent waiting for room, whatever the reader does (stalled, or taking a byte now and then):
    - nothing runs:      CONSOLE_PASS_IDLE_MS (1 s). The heater relay keeps its state and the probe is not read meanwhile;
    - the pump may run:  CONSOLE_PASS_BUSY_MS (100 ms). The pump is not regulated and the overpressure is not checked meanwhile.
  consoleStart(idle) says which of the two applies to the answer that starts (the state at THAT moment: a command may have started
  the pump in this very pass); what the pass has already waited counts against either. So a reader that keeps up loses nothing (it
  takes the longest answers, the list of the settings and the performance lines, without any wait), and a reader slower than about
  1 KB in the second loses the end of what a pass prints. The journal (command j) does not wait at all: it goes out a little per
  pass (console/SerialConsole.cpp).

  The watchdog is NOT fed here: a pass waits 1 s at most, far under WATCHDOG_MS, so a loop that hangs in the USB is still reset.

  What is printed outside a pass (the setup, before the first one) draws on a budget of its own, the one of "nothing runs".

  Tests: test/test_serial_console.cpp, consolePassBudget() and calibrationLinesWait() of test/test_machine.cpp.
*/

#pragma once
#include <Arduino.h>

// Where the text goes: the USB serial line, unless another destination is given (on the ESP32: the answer of the web server). The rules
// above are the same for any of them.
class ConsoleDestination {
  public:
    virtual int room() = 0;                                      // how many bytes it takes at once, without waiting
    virtual void write(const uint8_t *text, size_t size) = 0;    // never more than room()
    virtual void flush() = 0;                                    // sends what it holds, does not wait

  protected:
    ~ConsoleDestination() {}
};
void consoleSetDestination(ConsoleDestination *destination);   // nullptr: the USB serial line again

// How long ONE pass of the main loop may wait for the reader in all (see above)
static const uint32_t CONSOLE_PASS_IDLE_MS = 1000UL;
static const uint32_t CONSOLE_PASS_BUSY_MS = 100UL;

// A new pass of the main loop: its budget of waiting is whole again. idle: nothing runs (no pump); it holds for what the pass
// prints until an answer says otherwise (consoleStart()).
void consolePassStart(bool idle);

// A new answer. idle: nothing runs (no pump) at this moment. It draws on what is left of the budget of the pass.
void consoleStart(bool idle);

// Called by consoleStart() before the new answer: the journal that is being sent piece by piece ends its line first, so that the
// other answer never lands in the middle of one of its lines (console/SerialConsole.cpp). nullptr: nothing.
void consoleSetBeforeAnswer(void (*beforeAnswer)());

// What is printed now is dropped: the pass has spent its budget of waiting (the other end stalls or reads too slowly)
bool consoleDropped();

void consolePrint(const char *text);
void consolePrintln(const char *text);

// For a text sent over many passes (the journal): what the destination takes at once. It never waits, so it neither draws on the budget
// of the pass nor is dropped when that one is spent. Returns the bytes written, 0 when there is no room now.
size_t consoleWriteNow(const char *text, size_t size);

// A line of its own (its newline is added), whole or not at all: never the start of one. If a text that was dropped left its line open,
// that one is ended first. NOT to be called while the journal is sent piece by piece, unless consoleStart() has ended its line.
//   Now: no wait, no budget. false: no room at this moment (or the budget of the pass is spent), nothing is written.
//   consolePrintWholeLine(): a part of an answer, it waits for the room on the budget of the pass.
bool consoleWriteLineNow(const char *line);
void consolePrintWholeLine(const char *line);

// Sends what consoleWriteNow() left in the buffer, does not wait
void consoleFlush();
