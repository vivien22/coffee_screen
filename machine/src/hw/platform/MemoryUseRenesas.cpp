// MemoryUseRenesas.cpp: MemoryUse.h for the Arduino Nano R4 (RA4M1, Renesas core).
//
// The RAM, from the linker script of the core (variants/NANOR4/fsp.ld), upwards:
//   static data | __HeapBase: heap, 8 KB reserved | about 2 KB that nobody has | __StackLimit: 1 KB reserved | __StackTop | vectors
// malloc() asks _sbrk() of the C library (libnosys), which knows no limit: the heap may go past its 8 KB, and the stack past its 1 KB.
#include "MemoryUse.h"
#include <malloc.h>
#include <unistd.h>

extern "C" {
extern uint32_t __HeapBase;
extern uint32_t __StackLimit;
extern uint32_t __StackTop;
}

static const uint32_t HEAP_RESERVED = BSP_CFG_HEAP_BYTES;

static uint32_t *painted = nullptr;   // the first word painted (nullptr: not painted)

// The end of the heap: what malloc() has taken from the memory so far, rounded up to a word
static uint32_t *heapEnd() {
  const uintptr_t end = (uintptr_t)sbrk(0);
  return (uint32_t *)((end + 3) & ~(uintptr_t)3);
}

// Not inlined: the stack pointer is then the one of this function, and all that is under it is free. An interrupt during the loop uses
// that memory too, but it has ended when the loop goes on: what it leaves is either painted over or seen as used, which it was.
__attribute__((noinline)) void platformMemoryPaint() {
  uint32_t *const from = heapEnd();
  uint32_t *const to = (uint32_t *)(__get_MSP() & ~3UL);

  for (volatile uint32_t *word = from; word < to; word++) {   // volatile: a plain loop, no call (it would need the stack)
    *word = MEMORY_PATTERN;
  }
  painted = from;
}

MemoryUse platformMemoryUse() {
  MemoryUse use = {};
  if (!painted) {
    return use;
  }

  // From the end of the heap upwards, the first word without the pattern is the deepest one the stack has written. The heap that has
  // reached it leaves nothing between: 0, and the stack is then "at least" what is said.
  const uint32_t *const heap = heapEnd();
  use.measured = true;
  use.freeBetween = untouchedBytes(heap, &__StackTop);
  use.stackUsed = (uint32_t)((uintptr_t)&__StackTop - (uintptr_t)heap) - use.freeBetween;
  use.stackReserved = (uint32_t)((uintptr_t)&__StackTop - (uintptr_t)&__StackLimit);

  use.heapUsed = (uint32_t)mallinfo().uordblks;
  use.heapMax = (uint32_t)((uintptr_t)heap - (uintptr_t)&__HeapBase);
  use.heapReserved = HEAP_RESERVED;
  return use;
}
