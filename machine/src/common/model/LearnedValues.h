/*
  LearnedValues: what the machine learned from its extractions, as the serial console lists it (the line s).

      the control (control/ShotLearning) ──publishes──> LearnedValues ──read only──> the console (console/ConsoleCommands)

  Plain values, ONE instance, owned and filled by ShotLearning. They are the numbers the list of the settings prints: for each
  profile of the menu the stop delay of the flow sensors, the loss counted from 1 bar and the two values of the first drop; and the
  stop delay of the scale, shared by every profile. The value of the last extraction that is learned and not written yet is the one
  published (it is what the next extraction uses); the others are those kept in the data flash.

  Published when a value may change, never on every pass (model/MachineSnapshot.h is the one taken per pass): at start-up, when
  another profile is prepared, when a delay has just been learned, when a weight corrected the loss or taught the first drop, when a
  value is written (the data flash rounds it) and when the console sets one. So the console never asks the control a question
  whose answer it has to wait for: on the ESP32 this is a copy the communications task reads, as the snapshot.

  The console changes a value through model/ConsoleRequests.h (setLearnedValue()), which publishes before it returns.
*/

#pragma once
#include <stdint.h>
#include "Settings.h"   // PROFILE_SLOTS

struct LearnedValues {
  struct OfProfile {
    float flowStop = 0.0f;      // s: the stop delay of the flow sensors
    float barLoss = 0.0f;       // ml: the loss counted from 1 bar
    float dropDelay = -1.0f;    // s: the first drop; negative = not learned
    float dropVolume = -1.0f;   // ml
  };

  OfProfile profile[PROFILE_SLOTS];   // by the place of the profile in the menu
  float scaleStop = 0.0f;             // s: the stop delay of the scale

  const OfProfile &of(uint8_t index) const { return profile[index < PROFILE_SLOTS ? index : 0]; }
};
