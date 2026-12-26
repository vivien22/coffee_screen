// The names of the fast curve files and the one that gives its place (src/bridge/FastFiles.h)
#include <cstdio>
#include <cstring>

#include "FastFiles.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main() {
  char name[64];
  const FastFile given = {12, 255, 1750000000u, 0};
  fastFileName(name, sizeof(name), given);
  CHECK(strcmp(name, "/fast-12-255-1750000000.txt") == 0);
  FastFile read = {};
  CHECK(parseFastName(name, read) && read.order == 12 && read.number == 255 && read.time == 1750000000u);
  CHECK(parseFastName("fast-1-0-0.txt", read) && read.order == 1 && read.number == 0 && read.time == 0);
  CHECK(!parseFastName("fast.tmp", read));
  CHECK(!parseFastName("journal.txt", read));
  CHECK(!parseFastName("fast-1-0-0.txt.bak", read));
  CHECK(!parseFastName("fast-1-0-0", read));

  const size_t ROOM = 1024 * 1024;
  FastFile files[12];
  for (int i = 0; i < 10; i++) {
    files[i] = {(uint32_t)(20 + (i + 3) % 10), 100 + i, 0, 1000};   // the oldest (20) is at 7
  }
  CHECK(fastToRemove(files, 0, 1, 1000, ROOM) == -1);
  CHECK(fastToRemove(files, 9, 1, 1000, ROOM) == -1);
  CHECK(fastToRemove(files, 10, 1, 1000, ROOM) == 7);
  CHECK(fastToRemove(files, 3, 102, 1000, ROOM) == 2);   // the same number of the journal: replaced, whatever its age
  // all of them together within FAST_BYTES_MAX
  CHECK(fastToRemove(files, 3, 1, FAST_BYTES_MAX - 3000, ROOM) == -1);
  CHECK(fastToRemove(files, 3, 1, FAST_BYTES_MAX - 2999, ROOM) == 0);
  // the flash almost full: the curves give way; none left: nothing to remove
  CHECK(fastToRemove(files, 3, 1, 1000, FAST_FREE_KEPT + 1000) == -1);
  CHECK(fastToRemove(files, 3, 1, 1000, FAST_FREE_KEPT + 999) == 0);
  CHECK(fastToRemove(files, 0, 1, 1000, 0) == -1);

  printf("test_fast_files: %s\n", failures ? "FAIL" : "ALL OK");
  return failures ? 1 : 0;
}
