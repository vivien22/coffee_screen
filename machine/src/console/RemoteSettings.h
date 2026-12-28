/*
  RemoteSettings: the settings that can be read and changed over the USB serial line (the command s of console/SerialConsole.h, used
  by the Android app): the ones of the menu of the machine, and those that have no place on its screen (temperature offset, loss,
  standby, steaming timeout, level of the pump in the pre-infusion).

  The command s alone prints the list:   SETTINGS
                                         PROFILE <slot> <1 = chosen on the machine> <name>     (one line per profile)
                                         EDIT <slot>                                          (the profile listed)
                                         SET <name> <value> <min> <max> <default> <lowest>     (those of that profile)
                                         MACHINE
                                         SET ...                                              (those common to the machine)
                                         END
  "s @<slot>" lists another profile than the chosen one, and "s @<slot> <name> <value>" changes a value of that profile.
  The two stop delays the machine learns by itself (volume/StopDelay.h: "flowstop" for the flow meters, "scalestop" for the scale)
  and the loss counted from 1 bar of the puck pressure ("barloss", volume/FlowVolume.h, in ml) are in the list too, with two decimals,
  and can be changed like the others: they are not in Settings (they have their own place in the EEPROM, the machine reads and writes
  them), so they have their own functions below. So do "dropdelay" (s) and "dropvolume" (ml), the values learned for the first drop
  (volume/FirstDrop.h), listed only for a profile that uses it; 0 = not learned.
  "s <name> <value>" changes one and answers "OK <name> <value>" or "ERR <reason>" (ConsoleCommands::handleSettingsLine() does it).
  "s @<slot> defaults 1" puts all the settings of that profile, and only those, back to their defaults (Settings::resetProfile()) and answers
  "OK defaults 1". It is not in the list; the profile must be named.
  <lowest> is not 0 for a setting that is either 0 (off) or at least that value.

  Pure logic on a Settings object (and the printing on Serial): test/test_remote_settings.cpp.
*/

#pragma once
#include <Arduino.h>
#include "../common/model/Settings.h"

enum RemoteResult : uint8_t { REMOTE_OK, REMOTE_UNKNOWN_NAME, REMOTE_BAD_VALUE, REMOTE_OUT_OF_RANGE };

// Changes the setting "name" of settings to the text "value" ("93", "45.5" or "45,5"). Nothing changes unless REMOTE_OK.
RemoteResult setRemoteSetting(Settings &settings, const char *name, const char *value);

// A stop delay learned by the machine, as it is now
struct LearnedDelay {
  const char *name;   // "flowstop", "scalestop", "barloss", "dropdelay" or "dropvolume"
  float seconds;
};

// True for the name of one of the stop delays
bool isDelaySetting(const char *name);

// Changes the delay "name" to the text "value" ("0.45", "1,2" or "1": at most two decimals), seconds. REMOTE_OK: seconds is the new one.
RemoteResult setDelaySetting(const char *name, const char *value, float &seconds);

// The whole list, as described above, for the profile the settings are on; the learned delays included (none given: they are left
// out). chosenSlot: the profile chosen on the machine (255: the one listed). waterSensor: the sensor of the tank was
// detected, its settings are listed: the page shows what is listed, so that is how it knows.
void printRemoteSettings(const Settings &settings, const LearnedDelay *delays = 0, uint8_t delayCount = 0, uint8_t chosenSlot = 255,
                         bool waterSensor = false);

// "OK <name> <value>", or "ERR unknown name" when there is no such setting
void printRemoteSetting(const Settings &settings, const char *name);

// "<name> <value>" alone, as that line has it. false (and nothing written): there is no such setting
bool remoteSettingText(const Settings &settings, const char *name, char *text, size_t size);

// The same for a stop delay: "OK <name> <seconds>"
void printRemoteDelay(const char *name, float seconds);
