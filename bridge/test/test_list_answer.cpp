// Where a list sent by the R4 ends (src/bridge/ListAnswer.h)
#include <assert.h>
#include <stdio.h>

#include "ListAnswer.h"

static size_t lengthOf(const char *text) { return listLength(text, strlen(text)); }

int main() {
  // END is the last line, with both newlines
  assert(lengthOf("JOURNAL\r\n1 a\r\nEND\r\n") == 19);
  assert(lengthOf("SETTINGS\nEND\n") == 13);

  // another line, or its first bytes, came just after END: it is not in the list
  assert(lengthOf("JOURNAL\r\nEND\r\nTARE\r\n") == 14);
  assert(lengthOf("JOURNAL\r\nEND\r\nNEWSH") == 14);

  // another line in the middle of the list: the list goes on
  assert(lengthOf("JOURNAL\nTARE\nEND\n") == 17);

  // not ended yet
  assert(lengthOf("") == 0);
  assert(lengthOf("JOURNAL\r\n1 a\r\n") == 0);
  assert(lengthOf("JOURNAL\r\nEND") == 0);
  assert(lengthOf("JOURNAL\r\nEND\r") == 0);

  // END is a whole line
  assert(lengthOf("JOURNAL\nBLEND\nEND 2\n") == 0);

  printf("list answer: all tests passed\n");
  return 0;
}
