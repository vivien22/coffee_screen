/*
  HeatLine: the answer to the command h, "HEAT <degrees C at the grouphead> <boiler 0/1>", "-" without a valid temperature. The home page of the app asks it
  every 2 s: on the ESP32 the web server answers it itself (link/), from what the main loop has told it, with this same text.
*/

#pragma once
#include <stddef.h>
#include <stdio.h>

inline int heatDegrees(float celsius) {
  return (int)(celsius + 0.5f);
}

inline void heatLine(char *line, size_t size, bool valid, int degrees, bool boiler) {
  if (valid) {
    snprintf(line, size, "HEAT %d %d", degrees, boiler ? 1 : 0);
  } else {
    snprintf(line, size, "HEAT - %d", boiler ? 1 : 0);
  }
}
