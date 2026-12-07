/*
  RemoteSettings: the settings that can be read and changed over the USB serial line (the command s of drivers/SerialConsole.h, used
  by the Android app): the ones of the menu of the machine, and those that have no place on its screen (temperature offset, loss,
  standby, steaming timeout, level of the pump in the pre-infusion).

  The command s alone prints the list:   SETTINGS
                                         SET <name> <value> <min> <max> <default> <lowest>     (one line per setting)
                                         END
  The two stop delays the machine learns by itself (coffee/StopDelay.h: "flowstop" for the flow meters, "scalestop" for the scale)
  are in the list too, in seconds with two decimals, and can be changed like the others: they are not in Settings (they have their
  own place in the EEPROM, the machine reads and writes them), so they have their own functions below.
  "s <name> <value>" changes one and answers "OK <name> <value>" or "ERR <reason>" (the machine does it, CoffeeMachine).
  <lowest> is not 0 for a setting that is either 0 (off) or at least that value.

  Pure logic on a Settings object (and the printing on Serial): test/test_remote_settings.cpp.
*/

#pragma once
#include <Arduino.h>
#include "Settings.h"

enum RemoteResult : uint8_t { REMOTE_OK, REMOTE_UNKNOWN_NAME, REMOTE_BAD_VALUE, REMOTE_OUT_OF_RANGE };

// Changes the setting "name" of settings to the text "value" ("93", "45.5" or "45,5"). Nothing changes unless REMOTE_OK.
RemoteResult setRemoteSetting(Settings &settings, const char *name, const char *value);

// A stop delay learned by the machine, as it is now
struct LearnedDelay {
  const char *name;   // "flowstop" or "scalestop"
  float seconds;
};

// True for the name of one of the stop delays
bool isDelaySetting(const char *name);

// Changes the delay "name" to the text "value" ("0.45", "1,2" or "1": at most two decimals), seconds. REMOTE_OK: seconds is the new one.
RemoteResult setDelaySetting(const char *name, const char *value, float &seconds);

// The whole list, as described above, the learned delays included (none given: they are left out)
void printRemoteSettings(const Settings &settings, const LearnedDelay *delays = 0, uint8_t delayCount = 0);

// "OK <name> <value>", or "ERR unknown name" when there is no such setting
void printRemoteSetting(const Settings &settings, const char *name);

// The same for a stop delay: "OK <name> <seconds>"
void printRemoteDelay(const char *name, float seconds);
