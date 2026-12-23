// How the answer of a console command of the R4 ends, told from the command line alone. No Arduino in it: tested on the PC
// (test/test_command_kind.cpp).
#pragma once
#include <ctype.h>
#include <string.h>

static inline bool isDigits(const char *text, size_t length) {
  if (length == 0) {
    return false;
  }
  for (size_t i = 0; i < length; i++) {
    if (!isdigit((unsigned char)text[i])) {
      return false;
    }
  }
  return true;
}

// The commands of the phone app (MainActivity.Bridge) have a known end: j, s, "s @N", "s [@N ]name value", and p (the performance
// line of the R4, to read its loop time over the Wi-Fi: it also starts the maxima again, as on the serial line), h (the temperature and
// the boiler, asked every 2 s by the home page).
// Returns 0 if it is none of them, 1 for those answered by a list ending with END, 2 for a change answered by OK or ERR, 3 for p (a PERF line),
// 5 for h (a HEAT line).
static inline int knownCommandKind(const char *command) {
  if (strcmp(command, "p") == 0) {
    return 3;
  }
  if (strcmp(command, "h") == 0) {
    return 5;
  }
  if (strcmp(command, "j") == 0 || strcmp(command, "s") == 0) {
    return 1;
  }
  if (strncmp(command, "s ", 2) != 0) {
    return 0;
  }
  const char *rest = command + 2;
  if (rest[0] == '@' && rest[1] >= '0' && rest[1] <= '8') {
    if (rest[2] == '\0') {
      return 1;   // the list of a profile
    }
    if (rest[2] != ' ') {
      return 0;
    }
    rest += 3;
  }
  // name: 1 to 16 lower case letters
  size_t nameLength = 0;
  while (rest[nameLength] >= 'a' && rest[nameLength] <= 'z') {
    nameLength++;
  }
  if (nameLength == 0 || nameLength > 16 || rest[nameLength] != ' ') {
    return 0;
  }
  // value: 1 to 6 digits, maybe one or two decimals after a point or a comma, as the app and the page send and the R4 reads
  // (console/RemoteSettings.cpp: two for the learned values, one for the others, whose ERR ends the answer too)
  const char *value = rest + nameLength + 1;
  const char *point = strpbrk(value, ".,");
  if (point == nullptr) {
    return strlen(value) <= 6 && isDigits(value, strlen(value)) ? 2 : 0;
  }
  return point - value <= 6 && isDigits(value, point - value) && strlen(point + 1) <= 2 && isDigits(point + 1, strlen(point + 1)) ? 2 : 0;
}
