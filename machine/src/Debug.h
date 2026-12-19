// Debug.h: serial traces, removed from the build when SERIAL_DEBUG is not defined.
// The USB write of the R4 waits with no limit for the host (see platform/ConsoleOut.h): a trace is dropped when the buffer has not room
// for it, so a host that does not read never blocks the loop. The serial console opens the port (SerialConsole::begin()).

#pragma once
#include <Arduino.h>

//#define SERIAL_DEBUG

#ifdef SERIAL_DEBUG
#define DEBUG_ROOM         64   // bytes free in the USB buffer for a trace to be written
#define DEBUG_PRINT(...)   do { if (Serial.availableForWrite() >= DEBUG_ROOM) Serial.print(__VA_ARGS__); } while (0)
#define DEBUG_PRINTLN(...) do { if (Serial.availableForWrite() >= DEBUG_ROOM) Serial.println(__VA_ARGS__); } while (0)
#else
#define DEBUG_PRINT(...)   do { } while (0)
#define DEBUG_PRINTLN(...) do { } while (0)
#endif
