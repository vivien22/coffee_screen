// ExtractionState.h: the phases of an extraction, apart from ExtractionController so that the journal does not depend on it.

#pragma once
#include <stdint.h>

// The states PREINFUSION..MANUAL are what the screen and the machine see of the phases of the profile (ShotProfile.h, made by
// makeAutoProfile() / makeManualProfile()): a pre-infusion phase whose pump runs is PREINFUSION, one whose pump is off is
// PREINFUSION_WAIT, a brew phase is RUNNING (MANUAL in a MANUAL extraction). WARMING and FLUSHING are not in the profile.
// Keep these states together and in this order (the journal stores the number of the phase).
enum ExtractionState : uint8_t {
  EXTRACTION_IDLE,
  EXTRACTION_PREINFUSION,        // pump on, valve open: the puck is wetted
  EXTRACTION_PREINFUSION_WAIT,   // pump off, valve open: the puck soaks
  EXTRACTION_RUNNING,            // pump on, valve open: main extraction
  EXTRACTION_WARMING,            // pump on, valve open: water into the cup to warm it
  EXTRACTION_FLUSHING,           // pump on, valve open: the grouphead is rinsed
  EXTRACTION_MANUAL,             // pump on, valve open, until stop(): MANUAL mode. Or a utility profile: both follow its phases
  EXTRACTION_FINISHED,
  EXTRACTION_ERROR,              // extraction too long
  EXTRACTION_ERROR_NO_WATER      // no water entering the boiler: kept until clearError()
};
