// WallClockXiao.cpp: see WallClock.h. NOT TRIED ON A BOARD YET.
#include "WallClock.h"
#include <time.h>

uint32_t wallClock() { return dateOrNone(time(nullptr)); }
