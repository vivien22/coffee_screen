/*
  MemoryUse: how much of the RAM the stack and the heap have really used since the start (asked by the user 2026-12-24).

  The RAM above the static data is shared: the heap grows up from its end, the stack (the interrupts use the same one) grows down from
  the top. Nothing on the board stops either of them, neither malloc() nor the stack: when they meet, the memory is corrupted without
  a message. The 1 KB that the linker script reserves for the stack is only a number, which the drawing of the graph alone goes over.
  So what matters is not that number but the bytes between the two that neither has EVER touched: "free between".

  How: at the start, all the memory between them is filled with a pattern (platformMemoryPaint()). What has lost it since then was used.
*/

#pragma once
#include <Arduino.h>

struct MemoryUse {
  bool measured;            // false: nothing was painted (the tests, the simulator): there is no line to print
  uint32_t stackUsed;       // the deepest the stack has been, in bytes under its top
  uint32_t stackReserved;   // what the linker script keeps for it (not a limit)
  uint32_t heapUsed;        // allocated now
  uint32_t heapMax;         // the highest the heap has been: malloc() of this core never gives memory back, only reuses it
  uint32_t heapReserved;    // what the linker script keeps for it (not a limit)
  uint32_t freeBetween;     // never touched by either
};

// Fills the free memory with the pattern. Call it ONCE, first thing in setup(): what the stack did before is not seen.
void platformMemoryPaint();

// Reads the memory again, a few thousand words: only when asked (command p).
MemoryUse platformMemoryUse();

// Not a repeated byte, for two reasons: a value that a program writes by chance is less likely, and the compiler cannot turn the loop
// that paints into a call of memset(), whose own place on the stack would be painted over.
static const uint32_t MEMORY_PATTERN = 0xC0FFEE5AUL;

// The bytes from `from` up to the first word that has lost the pattern (all of them up to `to` if none has; 0 if the first one has)
uint32_t untouchedBytes(const uint32_t *from, const uint32_t *to);

// The line for the console, without a newline:
//   STACK used 2480 B (reserved 1024) | heap 700 B (max 2100, reserved 8192) | free between 6868 B
// It ends with " | LOW" under MEMORY_LOW_BYTES (Tuning.h), with " | LOW, THEY HAVE MET" at 0: the memory may be corrupted.
// Returns the length; never more than size bytes (size 140 is enough). Empty when nothing was measured.
size_t memoryLine(char *out, size_t size, const MemoryUse &use);
