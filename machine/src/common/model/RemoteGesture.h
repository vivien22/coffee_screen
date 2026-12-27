/*
  RemoteGesture: a gesture of the user made from the serial console (the line g), so that the machine can be driven from afar.

      line g ──> ConsoleCommands ──(ConsoleHost)──> CoffeeMachine ──> UserInterface ──> UserInput ──> UserEvent, as the hand

  And what the console reads back of the interface to answer: the snapshot (MachineSnapshot.h) says what the machine does, not where the
  user is in the menus.
*/

#pragma once
#include <stdint.h>
#include "Settings.h"

enum RemoteGesture : uint8_t {
  REMOTE_NONE,
  REMOTE_START,       // the start / stop button, to start or resume only...
  REMOTE_STOP,        // ...and to stop only: it can start nothing, whatever the machine does when it arrives
  REMOTE_FLUSH,       // short push of the select button
  REMOTE_WARM,        // long push of the select button
  REMOTE_DEFAULTS,    // the select button held in the settings mode: the profile takes its defaults
  REMOTE_TURN,        // detents of the encoder
  REMOTE_PUSH,        // short push of the encoder
  REMOTE_LONG,        // long push of the encoder
  REMOTE_STEAM_ON,    // the steam switch moves to closed
  REMOTE_STEAM_OFF    // the steam switch moves to open
};

// Where the user is in the menus, now
struct InterfaceState {
  bool profileScreen;       // a profile is being chosen
  bool settingsMode;
  bool editing;             // settings mode: a turn changes the value of the parameter, else it moves to another one
  const char *parameter;    // the parameter selected, by its name of the line s ("cal": the weight of the cup, which that line does not have)
  int16_t cupGrams;         // the weight entered in CAL
  const Settings &draft;    // the values as they are being set
};
