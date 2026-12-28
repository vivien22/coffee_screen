/*
  LogXiao: the last events of the network and of the scale (Wi-Fi lost and back, Bluetooth errors, uploads), as on the bridge (bridge/lib/EventLog): in the
  RTC memory, so that what came just before a crash or a restart is still there after it. A power cut clears it. The causes of the starts are elsewhere, in the
  data flash, by the machine (storage/BootLog.h): the page /log shows both.

  For the tasks of the link only: a lock is taken, which the main loop never waits for.
*/

#pragma once
#include <Arduino.h>

void logBegin();   // the main loop, once, before the tasks; keeps the text of the causes of the starts
void logEvent(const char *format, ...) __attribute__((format(printf, 1, 2)));

Print &scaleLogPrint();   // what the library of the scale says, line by line

void addLogText(String &text);   // the page /log
