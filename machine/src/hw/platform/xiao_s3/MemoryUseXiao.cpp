// MemoryUseXiao.cpp: MemoryUse.h for the ESP32-S3.
//
// The memory is not made as on the Nano R4: each task has its own stack, of a fixed size, and the heap is elsewhere: they cannot meet. What the
// line STACK says here:
//   stack:         the one of the task that asks (the loop), whose unused part FreeRTOS fills with a pattern and measures by itself;
//   heap:          the internal RAM only (the PSRAM is apart). "reserved" is all of it, "max" what was taken at the worst moment;
//   free between:  the smaller of the two margins, the stack never used or the heap never taken: the one that would run out first. So the word LOW
//                  keeps its use: under MEMORY_LOW_BYTES, look at both.
#include "../MemoryUse.h"
#include <Arduino.h>
#include <esp_heap_caps.h>

// The core gives the loop 8 KB. The frames of this processor are larger than those of the R4, and 300 KB are free: twice as much, until it is measured.
static const size_t LOOP_STACK_BYTES = 16 * 1024;
SET_LOOP_TASK_STACK_SIZE(LOOP_STACK_BYTES);

// FreeRTOS has painted the stack when it made the task
void platformMemoryPaint() {}

MemoryUse platformMemoryUse() {
  const uint32_t stackFree = uxTaskGetStackHighWaterMark(nullptr);   // in bytes on this chip
  multi_heap_info_t heap;
  heap_caps_get_info(&heap, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);

  MemoryUse use = {};
  use.measured = true;
  use.stackUsed = LOOP_STACK_BYTES - stackFree;
  use.stackReserved = LOOP_STACK_BYTES;
  use.heapUsed = heap.total_allocated_bytes;
  use.heapReserved = heap.total_allocated_bytes + heap.total_free_bytes;
  use.heapMax = use.heapReserved - heap.minimum_free_bytes;
  use.freeBetween = stackFree < heap.minimum_free_bytes ? stackFree : heap.minimum_free_bytes;
  return use;
}
