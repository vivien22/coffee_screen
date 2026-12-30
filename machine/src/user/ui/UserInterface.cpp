// UserInterface.cpp: the gestures of the user and the settings mode, then what the screen shows (see UserInterface.h).

#include "UserInterface.h"
#include "../../common/config/Config.h"

void UserInterface::begin(const Settings &settings, bool dark) {
  panel_.begin(settings, dark);   // the welcome picture is shown from here, for WELCOME_MS
}

void UserInterface::showFirstScreen() {
  if (snapshot_.temperatureValid) {
    screen_.showLiveTemperature(millis(), snapshot_.celsius);
  } else {
    screen_.showTemperatureError();
  }

  screen_.finishWelcome();   // the rest of the time of the picture, then the icons are drawn in the dark
  input_.begin();   // a button held or a switch closed at power-up does nothing
  screen_.update(millis());

  // Everything is drawn (icons, mode letter, the three values): only now does the backlight come on
  if (!snapshot_.machineOff) {
    screen_.show();
  }
}

// ------------------------------------------------------------
// User actions

// What each gesture does (ui/UserInput.h reads them, in the order of the pass). Every event but the hold of the encoder is an
// action: it counts as activity (the standby and the timeout of the settings mode start again), before it does its work.
void UserInterface::userEvent(const UserEvent &event) {
  if (event.type == USER_ENCODER_HOLD) {
    showHoldArc(event.at, (unsigned long)event.value);
    return;
  }
  noteActivity(event.at);

  // Every gesture but a turn ends the past coffees, then does what it does at rest. The push of the encoder does nothing more than that:
  // no tare of a scale whose weight is not on the screen.
  const bool pastCoffee = snapshot_.pastCoffee.open;
  if (pastCoffee && event.type != USER_PARAMETER_STEP) {
    requests_.pastCoffeesClosed();
  }

  switch (event.type) {
    case USER_WAKE:
      requests_.wake();   // the first action only wakes the machine
      break;
    case USER_BUTTON:
      screen_.leaveProfileScreen();   // any action but a turn at rest brings the usual screen back
      checkProfileChoice();           // before what this push does: it finds the profile that was on the screen
      break;
    case USER_PROFILE_CHOSEN:
      screen_.leaveProfileScreen();   // the profile shown is the one chosen
      checkProfileChoice();
      break;
    case USER_SETTINGS_TOGGLE:
      toggleSettingsMode();
      break;
    case USER_SETTINGS_LEAVE:
      leaveSettingsMode();
      break;
    case USER_TARE:
      if (!pastCoffee) {
        requests_.tareAsked();
      }
      break;
    case USER_NAVIGATE:
      navigateSettings((int16_t)event.value);
      break;
    case USER_PARAMETER_STEP:
      adjustActiveParameter((int16_t)event.value);
      break;
    case USER_SELECT_SHORT:
      handlePush(PUSH_SHORT);
      break;
    case USER_SETTINGS_RESET:
      resetProfile();
      break;
    case USER_SELECT_WARM:
      handlePush(PUSH_LONG);   // (a double push does the same)
      break;
    case USER_START:
      handleStartButton();
      break;
    case USER_STOP:
      requests_.stopAsked();
      break;
    case USER_STEAM_ON:
    case USER_STEAM_OFF:
      requests_.steamSwitched(event.type == USER_STEAM_ON);
      break;
    default:   // USER_ACTIVITY: nothing more
      break;
  }
}

InterfaceState UserInterface::state() const {
  return {screen_.profileScreen(), input_.settingsMode(), input_.editing(), editor_.activeName(), editor_.calibrationValue(), editor_.settings()};
}

bool UserInterface::showsRest() const {
  return !screen_.profileScreen() && !input_.settingsMode() && !input_.remotePending() && !feed_.resultShown() && !snapshot_.pastCoffee.open;
}

void UserInterface::noteActivity(uint32_t at) {
  lastActionAt_ = at;
  requests_.activity(at);
}

// The progress arc while the encoder is held (asked by the user 2026-12-08), to enter or to leave the settings mode: it appears empty after
// ENCODER_HOLD_ARC_AFTER_MS of hold and is full when the long push fires (LONG_PUSH_MS). Its progress counts from its appearance, not from
// the press: it would start with a part already filled. It goes at the release or when the long push fires (the driver gives 0 then). Only when nothing runs: the ring is the one of the extraction, flush and warm up (and of the drops measured after the stop:
// settlePending).
// A hold is an action: the settings mode does not time out under it.
void UserInterface::showHoldArc(uint32_t now, unsigned long held) {
  const bool idle = atRest() && !snapshot_.settlePending && !steamingOrCooldown() && !snapshot_.standby;
  if (!idle) {
    screen_.dropHoldArc();   // an extraction has taken the ring (or starts with it empty): leave it alone
    return;
  }
  const bool longPushWorks = !screen_.profileScreen() && !editor_.utility();   // (UserInput::encoderMoved(), toggleSettingsMode())
  if (held >= ENCODER_HOLD_ARC_AFTER_MS && longPushWorks) {
    noteActivity(now);
    screen_.showHoldArc((float)(held - ENCODER_HOLD_ARC_AFTER_MS) / (float)(LONG_PUSH_MS - ENCODER_HOLD_ARC_AFTER_MS));
  } else {
    screen_.clearHoldArc();
  }
}

// What each push of the select button does (nothing in the steaming mode and its cooldown).
// Normal mode: short = flush (or stops the flush / warm up), double or long = warm up of the cup: the control does it
// (MachineControl::selectPushed()), what was being set is validated first when the water may start.
// Settings mode: short = start the edit of the parameter shown / validate it (toggleEdit()), nothing else (the double push that
// leaves the mode is handled by UserInput::pollSelectButton()).
void UserInterface::handlePush(PushEvent pushEvent) {
  const bool warm = pushEvent != PUSH_SHORT;
  if (!snapshot_.calibrating) {   // (else the push stops the calibration of the pressure, nothing else: the control does it)
    if (steamingOrCooldown()) {
      return;
    }
    if (input_.settingsMode()) {
      if (!warm) {
        toggleEdit();
      }
      return;
    }
    if (snapshot_.programmePaused && !editor_.utility()) {
      return;   // the profile this push chose has just ended the programme (checkProfileChoice()): no water with it, the blind basket may be there
    }
    // Not over something that runs (the push stops it, or the warm up replaces the flush), nor for a warm up that will be refused: the
    // water of the last stop is still counted
    if (atRest() && !(warm && snapshot_.settlePending)) {
      keepWhatIsSet();
    }
  }
  requests_.selectPushed(warm);
}

// The push of the start / stop button. The control does what the state of the machine asks (MachineControl::startPushed()); here: the
// settings mode is left and what was being set is validated, whatever the push does next (a start refused too): the screen must not show
// a value that is not in force. The volume is selected again only when an extraction may start: a push during the measure of the
// drops leaves the mode with the parameter that was selected.
void UserInterface::handleStartButton() {
  const MachineSnapshot &s = snapshot_;
  if (s.steaming) {
    return;   // the steaming mode has no extraction
  }
  const bool wasSetting = input_.settingsMode();
  endSettingsMode();
  if (!s.calibrating && !s.cooldown && !s.settlePending && atRest()) {
    keepWhatIsSet();
  } else if (wasSetting) {
    validateDraft();
  }
  requests_.startPushed();
}

// The weight of CAL, then the settings, before the push that may start the pump: the control writes them before it does (nothing is
// written while the pump runs).
void UserInterface::keepWhatIsSet() {
  if (calibrationSelected()) {
    validateCalibration();
  }
  panel_.selectVolume();
  validateDraft();
}

// Long push of the encoder: into the settings mode, in NAVIGATION on the volume, and out of it (asked by the user 2026-12-08). Only
// when nothing runs: not during an extraction, a flush or a warm up. The volume stays selected at the entry (asked by the user
// 2026-12-06). Not over a utility (decided by the user 2026-12-27): it has no settings, and those of the machine would come with the
// temperature of the coffee under it.
void UserInterface::toggleSettingsMode() {
  if (steamingOrCooldown()) {
    return;
  }
  if (input_.settingsMode()) {
    leaveSettingsMode();
  } else if (atRest() && !editor_.utility()) {
    input_.enterSettingsMode();   // the navigation: the volume is shown
    panel_.selectFirstParameter();
    feed_.endResult(snapshot_);   // the mode looks the same over a result as from the rest screen (asked by the user 2026-12-24)
  }
}

void UserInterface::endSettingsMode() {
  input_.endSettingsMode();
  screen_.setSettingsMode(false);
}

// Long push of the encoder or SETTINGS_MODE_TIMEOUT_MS without any action: what was being set is kept, the volume is selected again.
void UserInterface::leaveSettingsMode() {
  endSettingsMode();
  keepWhatIsSet();
}

// Without any action of the user, nor anything else the machine counts as one (a calibration, an extraction: the snapshot)
void UserInterface::checkSettingsTimeout(uint32_t now) {
  if (input_.settingsTimedOut(now, lastActionAt_) && input_.settingsTimedOut(now, snapshot_.lastActivityAt)) {
    leaveSettingsMode();
  }
}

// In the pause of a utility the profiles turn past without a word to the control: it ends the programme for good when another one is validated
// (MachineControl::settingsValidated()), and the user may come back to the one that is paused. The choice is the one the screen closes on.
void UserInterface::checkProfileChoice() {
  if (choiceWaits_ && !(screen_.profileScreen() && snapshot_.programmePaused)) {
    choiceWaits_ = false;
    validateDraft();
  }
}

// PAST_COFFEE_SHOW_MS after the last action the rest screen comes back
void UserInterface::checkPastCoffeeTimeout(uint32_t now) {
  if (snapshot_.pastCoffee.open && (uint32_t)(now - lastActionAt_) >= PAST_COFFEE_SHOW_MS) {
    requests_.pastCoffeesClosed();
  }
}

// A turn at rest (asked by the user 2026-12-23): to the left, the past coffees, from the last one (or from the result on the screen) back;
// to the right, towards the most recent one again, and past it the rest screen. From the rest screen a turn to the right is the one of the
// profiles, but not the end of the gesture that has just closed the past coffees.
bool UserInterface::turnPastCoffees(int16_t delta) {
  const uint32_t now = millis();
  if (snapshot_.pastCoffee.open || delta < 0) {
    turnedBack_ = delta > 0;
    pastTurnedAt_ = now;
    requests_.pastCoffeesTurned((int16_t)-delta, feed_.resultShown());
    return true;
  }
  if (turnedBack_ && (uint32_t)(now - pastTurnedAt_) < PAST_COFFEE_TURN_END_MS) {
    pastTurnedAt_ = now;
    return true;
  }
  turnedBack_ = false;
  return false;
}

// A turn of the encoder changes the selected parameter. During an extraction it changes the pressure, for this extraction only, when the phase
// allows it ("Flat", asked by the user 2026-12-26); in any other phase or profile it does nothing.
// At rest and over the result of an extraction (outside the settings mode, nothing running, no error) a turn to the left shows the past
// coffees (turnPastCoffees()), a turn to the right chooses the profile (asked by the user 2026-12-06, and over the result 2026-12-08: it
// ends the display of the result, and CAL is set in the settings mode only). In the pause of a utility the profiles only (asked by the user 2026-12-28):
// a past coffee would take the screen of the programme that waits. On the profile screen both directions choose. The target volume is set in the settings mode only.
void UserInterface::adjustActiveParameter(int16_t delta) {
  if (snapshot_.descaling) {
    return;   // locked in it: no other profile, no past coffee
  }
  if (snapshot_.pressureAdjustable) {
    requests_.pressureTurned(delta / ENCODER_STEP);   // in notches
    return;
  }
  if (snapshot_.programmePaused) {
    if ((screen_.profileScreen() || delta > 0) && panel_.selectProfile(delta)) {
      choiceWaits_ = true;
    }
    return;
  }

  if (!input_.settingsMode() && atRest() && !steamingOrCooldown() && editor_.active() == PARAMETER_VOLUME) {
    if (snapshot_.settlePending) {
      return;   // the water after the stop is still being counted, for this profile: its result stays
    }
    if (!screen_.profileScreen() && turnPastCoffees(delta)) {
      return;
    }
    feed_.endResult(snapshot_);   // the target is what comes back after the profile screen
    if (panel_.selectProfile(delta)) {
      withdrawCalibration();   // the weight of that cup must not correct the loss of another profile
      validateDraft();   // written a moment after the last turn; the setpoint and the loss of this profile are applied
    }
    return;
  }

  // The duration of "Time" is set in the settings mode only: not by a turn over the result (asked by the user 2026-12-07)
  if (!input_.settingsMode() && editor_.active() == PARAMETER_VOLUME &&
      profileStyle((uint8_t)editor_.settings().profile) == PROFILE_STYLE_TIME) {
    return;
  }

  // Only the temperature can be changed during an extraction (flush included): the volume and
  // the times are read when it starts
  if (editor_.active() != PARAMETER_TEMPERATURE && snapshot_.active) {
    return;
  }
  if (snapshot_.cooldown) {
    return;   // the cooldown screen shows the temperature alone: nothing to set there
  }
  if (editor_.active() == PARAMETER_VOLUME && !snapshot_.active) {
    feed_.targetTurned(millis());   // the target is seen, then the weight of the scale comes back
  }
  // Validated at each turn in the steaming mode (SteamingTemp is applied to the heater at once and saved when the turning stops)
  if (panel_.adjustActiveParameter(delta) && snapshot_.steaming) {
    validateDraft();
  }
}

// Settings mode, navigation (asked by the user 2026-12-08): a turn goes to the next / previous parameter of the cycle, wrapping around (the
// list and the availability are those of ParameterEditor::moved()). The parameter is shown in large digits, not
// blinking. Ignored while something runs (extraction, flush, warm up) or after a no-water error.
void UserInterface::navigateSettings(int16_t steps) {
  if (atRest()) {
    panel_.moveSelection(steps);
  }
}

// Settings mode, push of the select button (at its release): in navigation it starts the edit of the parameter shown (the ring becomes its gauge, a
// turn changes the value); in edit it validates it and goes back to the navigation on the same parameter. Ignored while something runs.
void UserInterface::toggleEdit() {
  if (!atRest()) {
    return;   // the error: ignored until it is cleared by the start button
  }
  if (!input_.editing()) {
    screen_.settleNavigation();   // the parameter the turns reached is the one on the screen
    input_.setEditing(true);
    return;
  }
  input_.setEditing(false);
  if (validateParameter() && editor_.active() == PARAMETER_CALIBRATION) {
    panel_.selectVolume();   // the weight was not changed: CAL has left the list, the volume is shown
  }
}

// Settings mode, navigation: all the settings of the chosen profile take their defaults (asked by the user 2026-12-27). Validated at once, as
// at the push that ends an edit: the loss is the control's, the draft would take the old one back from the snapshot. Not while the last
// drops are counted (ScreenFeed shows no hold then): that cup is counted with the loss it began with.
void UserInterface::resetProfile() {
  if (!atRest() || snapshot_.settlePending) {
    return;
  }
  withdrawCalibration();   // its estimate was made with the old loss
  panel_.resetProfile();
  requests_.lossReset();
  validateDraft();
}

// The parameter being edited is validated: written (only if it changed) and applied; the weight entered in CAL corrects the loss, used by the
// next extractions. False when CAL went back to the volume (a weight was entered: CAL is done).
bool UserInterface::validateParameter() {
  bool calDone = false;
  if (calibrationSelected()) {
    validateCalibration();
    calDone = editor_.active() == PARAMETER_VOLUME;
  }
  validateDraft();   // the parameter that was edited is validated (written only if it changed)
  return !calDone;
}

// The weight entered in CAL is validated: in the settings mode, push of the select button, start button, leaving the mode. The control
// corrects the loss with it (MachineControl::cupWeightEntered()); a weight left as the estimate corrects nothing.
void UserInterface::validateCalibration() {
  const bool weightEntered = editor_.calibrationChanged();
  requests_.cupWeightEntered((uint8_t)editor_.calibrationValue(), weightEntered);
  panel_.closeCalibration(weightEntered);
}

// The weight of CAL may be sent only while CAL is offered: a CAL that is selected but withdrawn (it cannot stay so, withdrawCalibration()
// moves the selection; this is the second guard) belongs to an extraction that is no longer the last one. The control checks it again.
bool UserInterface::calibrationSelected() const {
  return editor_.active() == PARAMETER_CALIBRATION && editor_.calibrationAvailable();
}

// CAL leaves the cycle without being validated: the control no longer offers it (another extraction started: followMachine()), another
// profile was chosen, or the settings were replaced. The single place of every withdrawal of the interface: if CAL was being set, its
// edit ends (the navigation goes on in the settings mode) and the volume is selected, as after a validated weight.
void UserInterface::withdrawCalibration() {
  if (editor_.active() == PARAMETER_CALIBRATION) {
    input_.setEditing(false);
  }
  panel_.withdrawCalibration();
}

// Settings changed from the console, in force already: what was being set on the machine is kept (it is in them), the volume is selected
void UserInterface::settingsReplaced(const Settings &settings) {
  endSettingsMode();
  withdrawCalibration();   // its estimate was made with the old values
  requests_.pastCoffeesClosed();
  panel_.applySettings(settings);
  feed_.showTarget(snapshot_);
}

void UserInterface::keepLockedProfile(const Settings &inForce) {
  if (snapshot_.descaling && editor_.settings().chosenProfile() != inForce.chosenProfile()) {
    settingsReplaced(inForce);
    screen_.leaveProfileScreen();
  }
}

void UserInterface::profilesReplaced(const Settings &settings) {
  settingsReplaced(settings);
  screen_.profilesReplaced();
}

// ------------------------------------------------------------
// What the screen shows: fed by the snapshot alone

void UserInterface::showMachine() {
  followMachine();   // first: the screen of the mode, then what it shows
  if (!snapshot_.steaming) {
    feed_.showExtraction(snapshot_);
  }
}

// What the control changed by itself since the last call: the draft and the screen follow it
void UserInterface::followMachine() {
  const MachineSnapshot &s = snapshot_;
  editor_.setLoss(s.settingsLossMl);   // corrected by a weighing (CAL or the scale), or the one of the profile chosen

  // CAL is offered after an extraction, and withdrawn by the next one. Followed when it changes only: what the interface withdrew itself
  // (CAL validated, another profile) does not come back while the control still offers it.
  if (s.calOffered != calOfferSeen_) {
    calOfferSeen_ = s.calOffered;
    if (s.calOffered) {
      editor_.offerCalibration(s.calEstimateMl);
    } else {
      withdrawCalibration();   // (if CAL was being set, the settings mode goes on, on the volume)
    }
  }

  // The scale has just connected: its battery is shown a moment, counted from the time its line came. Seen once however often the
  // snapshot is followed (twice in a pass when the steaming mode starts).
  if (s.scaleBatteryLines != batteryLinesSeen_) {
    batteryLinesSeen_ = s.scaleBatteryLines;
    feed_.scaleBatteryArrived(s.scaleBatteryAt);
  }

  // A utility never outlasts the standby: nobody must start a cleaning in the morning in place of a coffee
  if (s.standby && editor_.settings().utility) {
    editor_.leaveUtility();
    validateDraft();
    feed_.showTarget(s);
  }

  if (s.steaming && !screen_.steaming()) {   // the steaming mode starts: the settings mode is over, what was being set is validated
    endSettingsMode();
    validateDraft();
  }

  // The machine is switched off (a board that stays powered): the same. The restart, when it is switched on again, writes what is in force.
  if (s.machineOff && input_.settingsMode()) {
    leaveSettingsMode();
  }
  panel_.followModes(s);
}
