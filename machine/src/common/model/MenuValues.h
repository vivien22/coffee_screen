/*
  MenuValues: the settings of the menu that are put in the copy of a profile marked "menu" when an extraction starts. They reach it by this
  one structure: Settings::menuValues() fills it, ExtractionController::start() receives it, makeMenuProfile() reads it. A 0 always means
  "as the profile says", but for the first two, where it removes the phase.

  Not in it: the target volume. It is no part of the profile that starts: ExtractionController::update() receives the one of the settings on every
  pass, so it follows a change made while the extraction runs, and it replaces the volume targets of every profile, "menu" or not.
*/

#pragma once
#include <stdint.h>

struct MenuValues {
  // No default and no other constructor, on purpose: with a value more, what does not give it does not compile
  MenuValues(uint16_t preinfusionMl, uint16_t waitSeconds, float flowLimitMlPerS, uint8_t preinfusionPump, uint16_t timeoutSeconds, float pressureBar)
      : preinfusionMl(preinfusionMl), waitSeconds(waitSeconds), timeoutSeconds(timeoutSeconds), preinfusionPump(preinfusionPump),
        flowLimitMlPerS(flowLimitMlPerS), pressureBar(pressureBar) {}

  // Water of the pre-infusion; 0 = no pre-infusion and no wait (both phases are removed); PREINFUSION_AUTO = "Auto": the pre-infusion ends
  // when the puck resists (a PROFILE_TARGET_RESISTANCE replaces its pumped volume); at its timeout without that, the extraction goes
  // on to the main phase, without the wait (the pump keeps running). A profile that ends on the resistance itself has "Auto" as its
  // default: a volume takes the place of that target
  uint16_t preinfusionMl;
  // The wait after it; 0 = no wait (the phase is removed)
  uint16_t waitSeconds;
  // Duration of the pre-infusion (in volume as in "Auto"); 0 = the one of the profile
  uint16_t timeoutSeconds;
  // Level (%) of the pump in the pre-infusion; 0 = the one of the profile
  uint8_t preinfusionPump;
  // ml/s (the setting is in tenths of it): puts the main extraction in FLOW mode at that flow (a CONSTANT_FLOW pump keeps its mode: the
  // limit caps the flow it measures); 0 = the pump of the profile
  float flowLimitMlPerS;
  // The pressure a main extraction in PRESSURE mode holds (and so the limit of pressure it keeps under a flow limit); 0 = the one of the
  // profile
  float pressureBar;
};
