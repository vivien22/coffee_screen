// How the answer of a command ends (src/bridge/CommandKind.h)
#include <assert.h>
#include <stdio.h>

#include "CommandKind.h"

int main() {
  // lists
  assert(knownCommandKind("j") == 1);
  assert(knownCommandKind("s") == 1);
  assert(knownCommandKind("s @0") == 1);
  assert(knownCommandKind("s @8") == 1);
  // single lines
  assert(knownCommandKind("p") == 3);
  assert(knownCommandKind("h") == 5);
  // changes, answered OK or ERR
  assert(knownCommandKind("s temp 93") == 2);
  assert(knownCommandKind("s @0 temp 93") == 2);
  assert(knownCommandKind("s @8 loss 45.5") == 2);
  assert(knownCommandKind("s flowstop 0.45") == 2);
  assert(knownCommandKind("s @8 dropvolume 1,25") == 2);
  assert(knownCommandKind("s @8 defaults 1") == 2);
  assert(knownCommandKind("s steamtimeout 123456.78") == 2);
  // free commands: what the R4 reads as no value, and every other line
  assert(knownCommandKind("s @9") == 0);
  assert(knownCommandKind("s @9 temp 93") == 0);
  assert(knownCommandKind("s flowstop 0.455") == 0);
  assert(knownCommandKind("s flowstop 1.") == 0);
  assert(knownCommandKind("s flowstop .5") == 0);
  assert(knownCommandKind("s flowstop 1.2.3") == 0);
  assert(knownCommandKind("s temp -1") == 0);
  assert(knownCommandKind("s temp 1234567") == 0);
  assert(knownCommandKind("s temp ") == 0);
  assert(knownCommandKind("c filter") == 0);
  assert(knownCommandKind("t 1") == 0);
  printf("command kinds: OK\n");
  return 0;
}
