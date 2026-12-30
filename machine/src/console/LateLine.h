/*
  LateLine: may this text, given to the console as if typed on the USB port, start the pump or open the valve? The web server asks it for a line that waited before
  it was read (link/HeldServer.h): whoever sent it may have given up, and a pump must not start on its own. When in doubt: yes. What stops something is never refused.

  The letters are those of SerialConsole::update(): one that takes a line takes all the rest; the others are commands by themselves, so a line may hold
  several ("jg start" is j, then g start). test/test_machine_link.cpp gives them all to the real console.

  Pure logic.
*/

#pragma once
#include <string.h>

inline bool lateLineMayStart(const char *line) {
  for (; *line != '\0'; line++) {
    switch (*line) {
      case 's': case 'S': case 'w': case 'W': case 'a': case 'A': case 't': case 'T':
        return false;   // a setting, a weight, the battery of the scale, the trace of the boiler
      case 'g': case 'G':
        return strcmp(line + 1, " stop") != 0;
      case 'c': case 'C':
        return strcmp(line + 1, " stop") != 0;
      case 'o': case 'O': {
        const char *side = line + 1;
        while (*side == ' ') {
          side++;
        }
        return *side != '0' && *side != 'c' && *side != 'C';
      }
      default:
        break;
    }
  }
  return false;
}
