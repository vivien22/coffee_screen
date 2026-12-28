// ParameterPanel.cpp: see ParameterPanel.h. Each method changes the editor first, then tells the screen.

#include "ParameterPanel.h"

void ParameterPanel::begin(const Settings &settings, bool dark) {
  editor_.begin(settings);
  screen_.begin(editor_, dark);
}

void ParameterPanel::select(ActiveParameter parameter, bool animate) {
  screen_.settleNavigation();   // a selection only known, not drawn yet, is drawn first: the fades start from what is on the screen
  editor_.select(parameter);
  screen_.showSelection(animate);
}

void ParameterPanel::selectNextParameter() {
  screen_.settleNavigation();   // (the next one of the parameter selected, drawn first)
  select(editor_.next(), true);
}

void ParameterPanel::selectVolume() {
  if (editor_.active() != PARAMETER_VOLUME) {
    select(PARAMETER_VOLUME, false);
  }
}

void ParameterPanel::selectFirstParameter() {
  selectVolume();
  if (!editor_.volumeAvailable()) {
    selectNextParameter();
  }
}

void ParameterPanel::resetProfile() {
  screen_.settleNavigation();
  screen_.prepareAdjust();
  editor_.resetProfile();
  screen_.profileReset();
  if (!editor_.activeAvailable()) {
    selectFirstParameter();
  }
}

void ParameterPanel::moveSelection(int16_t steps) {
  const ActiveParameter target = editor_.moved(editor_.active(), steps);
  if (target == editor_.active()) {
    return;   // (turned all the way round, or nothing else in the cycle)
  }
  editor_.select(target);
  screen_.selectionMoved();
}

bool ParameterPanel::adjustActiveParameter(int16_t delta) {
  screen_.prepareAdjust();
  if (!editor_.adjust(delta, screen_.steaming())) {
    return false;
  }
  screen_.parameterAdjusted(editor_.active());
  return true;
}

bool ParameterPanel::selectProfile(int16_t delta) {
  if (!screen_.profileScreen()) {
    coffee_ = editor_.settings().profile;
  }
  const int16_t profile = screen_.profileTurn(delta);
  if (profile == ScreenController::NO_PROFILE) {
    return false;
  }
  if (profileAt((uint8_t)profile).utility) {
    editor_.setUtility(profile, coffee_);   // over the coffee in use before the turns, not the last one they passed
  } else {
    editor_.setProfile(profile);
  }
  screen_.profileChosen();
  return true;
}

void ParameterPanel::applySettings(const Settings &settings) {
  selectVolume();
  editor_.replace(settings);
  screen_.settingsReplaced();
}

// CAL leaves the cycle without being validated. If it was the parameter selected, the volume is selected instead, as after a validated
// weight: a CAL left selected but no longer offered would be validated by the next exit of the settings mode or the next start, with a
// weight meant for an extraction that is no longer the last one.
void ParameterPanel::withdrawCalibration() {
  const bool selected = editor_.active() == PARAMETER_CALIBRATION;
  editor_.withdrawCalibration();
  if (selected) {
    select(PARAMETER_VOLUME, false);
  }
}

void ParameterPanel::closeCalibration(bool weightEntered) {
  editor_.withdrawCalibration();
  if (weightEntered) {
    select(PARAMETER_VOLUME, false);   // the calibration is done: back to the volume, not on to the next parameter
  }
}

// The order matters: the real screen is back from the standby before another mode is drawn, and the picture of a standby that begins comes
// over everything.
void ParameterPanel::followModes(const MachineSnapshot &s) {
  if (standby_ && !s.standby) {
    screen_.leaveStandby();
  }

  // (the steaming mode and the cooldown: the screen itself says what it shows)
  if (s.steaming && !screen_.steaming()) {
    endCooldown();   // the mode starts again during the cooldown (else nothing)
    enterSteaming();
  } else if (screen_.steaming() && !s.steaming) {
    leaveSteaming(s.cooldown);   // (no cooldown: over already in the same pass)
  } else if (screen_.coolingDown() && !s.cooldown) {
    endCooldown();
  }

  if (s.standby && !standby_) {
    screen_.enterStandby();
  }
  if (s.screenOff && !screenOff_) {
    screen_.standbyScreenOff();
  }

  standby_ = s.standby;
  screenOff_ = s.screenOff;
}

void ParameterPanel::enterSteaming() {
  editor_.select(PARAMETER_TEMPERATURE);   // the encoder sets the steaming temperature (a navigation that was settling is dropped)
  screen_.enterSteaming();
}

void ParameterPanel::leaveSteaming(bool cooldown) {
  if (!cooldown) {
    editor_.select(PARAMETER_VOLUME);   // the real screen comes back now, with the volume
  }
  screen_.leaveSteaming(cooldown);
}

void ParameterPanel::endCooldown() {
  if (screen_.coolingDown()) {
    editor_.select(PARAMETER_VOLUME);   // the real screen comes back now, with the volume
  }
  screen_.endCooldown();
}
