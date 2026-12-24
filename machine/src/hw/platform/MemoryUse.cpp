// MemoryUse.cpp: see MemoryUse.h (what does not depend on the board: the search and the line)

#include "MemoryUse.h"
#include "../../common/config/Config.h"
#include <stdio.h>

uint32_t untouchedBytes(const uint32_t *from, const uint32_t *to) {
  const uint32_t *word = from;
  while (word < to && *word == MEMORY_PATTERN) {
    word++;
  }
  return (uint32_t)((word - from) * sizeof(uint32_t));
}

size_t memoryLine(char *out, size_t size, const MemoryUse &use) {
  if (size == 0) {
    return 0;
  }
  out[0] = '\0';
  if (!use.measured) {
    return 0;
  }

  // At the end of the line, so that what reads the numbers before it does not change
  const char *warning = "";
  if (use.freeBetween == 0) {
    warning = " | LOW, THEY HAVE MET";
  } else if (use.freeBetween < MEMORY_LOW_BYTES) {
    warning = " | LOW";
  }

  const int n = snprintf(out, size, "STACK used %lu B (reserved %lu) | heap %lu B (max %lu, reserved %lu) | free between %lu B%s",
                         (unsigned long)use.stackUsed, (unsigned long)use.stackReserved, (unsigned long)use.heapUsed,
                         (unsigned long)use.heapMax, (unsigned long)use.heapReserved, (unsigned long)use.freeBetween, warning);
  if (n < 0) {
    return 0;
  }
  return ((size_t)n < size) ? (size_t)n : size - 1;
}
