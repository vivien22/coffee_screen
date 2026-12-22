// FormatFixed.cpp: see FormatFixed.h

#include "FormatFixed.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

void formatFixed(char *out, size_t size, float value, uint8_t decimals) {
  const long scale = decimals >= 2 ? 100 : (decimals == 1 ? 10 : 1);
  const long scaled = lroundf(value * scale);
  const long whole = labs(scaled) / scale;
  const long part = labs(scaled) % scale;
  const char *sign = scaled < 0 ? "-" : "";
  if (decimals == 0) {
    snprintf(out, size, "%s%ld", sign, whole);
  } else {
    snprintf(out, size, decimals >= 2 ? "%s%ld.%02ld" : "%s%ld.%ld", sign, whole, part);
  }
}
