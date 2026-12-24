// The search of the memory never used, on a block painted as the board does (platformMemoryPaint()), and the line of the command p.
#include <string.h>
#include "src/hw/platform/MemoryUse.h"
#include "TestSupport.h"

static const int WORDS = 64;
static uint32_t block[WORDS];

static void paint() {
  for (uint32_t &word : block) word = MEMORY_PATTERN;
}

static uint32_t freeFrom(int heapWords) { return untouchedBytes(block + heapWords, block + WORDS); }

int main() {
  // nothing touched: all of it
  paint();
  CHECK(freeFrom(0) == sizeof(block));

  // the heap took 10 words, the stack wrote down to the word 50
  for (int i = 0; i < 10; i++) block[i] = 7;
  for (int i = 50; i < WORDS; i++) block[i] = 9;
  CHECK(freeFrom(10) == 40 * 4);

  // the deepest word counts, though what is above it was left untouched (a buffer that was not filled)
  block[30] = 1;
  CHECK(freeFrom(10) == 20 * 4);

  // the heap grows over a part that still has the pattern: its end decides, not what it wrote
  CHECK(freeFrom(20) == 10 * 4);

  // one byte of a word is enough
  paint();
  ((uint8_t *)&block[5])[3] ^= 1;
  CHECK(freeFrom(0) == 5 * 4);

  // everything written over, or no room at all: 0
  memset(block, 0, sizeof(block));
  CHECK(freeFrom(0) == 0);
  CHECK(freeFrom(WORDS) == 0);

  // the line; empty when nothing was measured; cut, never past its buffer
  char line[120];
  const MemoryUse use = {true, 2480, 1024, 700, 2100, 8192, 6868};
  const char *const expected = "STACK used 2480 B (reserved 1024) | heap 700 B (max 2100, reserved 8192) | free between 6868 B";
  CHECK(memoryLine(line, sizeof(line), use) == strlen(expected) && strcmp(line, expected) == 0);
  CHECK(memoryLine(line, sizeof(line), MemoryUse()) == 0 && line[0] == '\0');

  const MemoryUse largest = {true, 32768, 32768, 32768, 32768, 32768, 32768};
  CHECK(memoryLine(line, sizeof(line), largest) < sizeof(line) - 1);

  line[10] = '#';
  CHECK(memoryLine(line, 10, use) == 9 && strlen(line) == 9 && line[10] == '#');
  CHECK(memoryLine(line, 0, use) == 0);

  if (fails == 0) printf("test_memory_use: ALL OK\n");
  return fails ? 1 : 0;
}
