/*
  WallClock: the date and the time, which the ESP32 gets from the internet: the network task asks for it once (link/WifiXiao.cpp), the Wi-Fi of the system
  keeps it right. Reading it is reading a counter of the chip: any task may, and nothing ever waits for it. A restart keeps it, a power cut does not.
*/

#pragma once
#include <stdint.h>

// Before the first answer of the network the clock of the chip counts from 1970: not a date
inline uint32_t dateOrNone(int64_t seconds) { return seconds > 1700000000 && seconds <= UINT32_MAX ? (uint32_t)seconds : 0; }

// Seconds since 1970, UTC; 0 = not known
uint32_t wallClock();
