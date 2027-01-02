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

// Why an extraction is paused. The start button resumes it, whatever the reason; all but the first are of the programme of a utility
enum PauseReason : uint8_t {
  PAUSE_NONE,
  PAUSE_NO_WATER,      // the pump runs and no water comes in (an AUTO / profile extraction too)
  PAUSE_BY_HAND,       // the start button
  PAUSE_WAND_CLOSED,   // the steam wand, the only way out of the water, is closed
  PAUSE_LOW_FLOW,      // the phase has reached its duration before its water
  PAUSE_FILL_TANK,     // a phase of the programme that waits for the owner, without a time limit: the tank to fill...
  PAUSE_CLOSE_WAND,    // ...or, before a phase with the valve open, the steam wand to close
  // A fault while the machine is locked in "Descale" (ExtractionController::descaling()): nothing resumes while it is there
  PAUSE_NO_DIMMER,     // the pump dimmer does not answer
  PAUSE_NO_BUTTONS     // the buttons are not read
};
inline bool pausedByFault(PauseReason reason) { return reason >= PAUSE_NO_DIMMER; }
