/*
  Journal: the last JOURNAL_COUNT coffees, a line each, and their curves. How they are kept depends on the board, and this is the only place that chooses; the
  class has the same name and the same functions on both, so nothing above it knows which one it has. What records the curve is chosen in the same way
  (control/CurveRecorder.h).

    Nano R4    JournalR4.h, Journal.cpp      the 8 KB of its data flash: one curve every 500 ms, a ring that keeps those that fit
    ESP32-S3   JournalXiao.h, .cpp           a file per curve, one for every line, each value at its own period (CurveFile.h)
*/

#pragma once
#ifdef JOURNAL_IN_FILES   // (platformio.ini, test/run.sh)
#include "JournalXiao.h"
#else
#include "JournalR4.h"
#endif
