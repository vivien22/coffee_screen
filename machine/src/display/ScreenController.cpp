// ScreenController.cpp: parameter cycle, dirty flags and the redraw rules (what is drawn, when).

#include "ScreenController.h"
#include "../Config.h"
#include "Display.h"
#include "Layout.h"                 // profileDotX()
#include "../settings/ShotProfile.h"   // the short names of the profiles (the profile screen)

// Starts the screen with the saved settings: the volume is selected and every field is drawn.
void ScreenController::begin(const Settings &settings) {
  editor_.begin(settings);
  volumeShown_ = editor_.readyVolume();
  durationShown_ = editor_.readyDuration();
  temperatureShown_ = 0.0;
  temperatureErrorShown_ = false;   // the screen is filled again by beginDisplay()
  dirty_ = DIRTY_ALL_VALUES;

  beginDisplay();
  beginWelcome();                // the welcome picture is shown (the backlight goes on)
  backlight_.reset(WELCOME_MS > 0 ? 255 : 0);   // beginDisplay() switched it off, beginWelcome() on
#if WELCOME_MS > 0
  welcomeStartedAt_ = millis();
#endif
}

// The end of the welcome picture: waits for what is left of WELCOME_MS (the caller has started the sensors
// meanwhile), then the picture is cleared in the dark and the fixed part of the real screen is drawn: the icons and the
// letter of the mode. The values are drawn by the next update() and the backlight comes on with show().
void ScreenController::finishWelcome() {
#if WELCOME_MS > 0
  const uint32_t shownFor = millis() - welcomeStartedAt_;
  if (shownFor < WELCOME_MS) {
    delay(WELCOME_MS - shownFor);
  }
#endif
  endWelcome();
  backlight_.reset(0);   // endWelcome() switched it off
  drawIcons();
  drawDrop(true, profileNumber());
}

// The backlight comes up after the first drawing: the whole screen appears at once, and fades in (BACKLIGHT_FADE_IN_MS) while the loop runs.
void ScreenController::show() {
  if (BACKLIGHT_FADE_IN_MS == 0) {
    backlight_.set(255);
    return;
  }
  backlight_.fadeIn();
}

// The screen is going to be replaced (steaming, standby): the old one must not be drawn on any more, and nothing of the new one may be
// drawn while the old one is lit. The standby picture is not to be drawn over either.
bool ScreenController::canDraw() const {
#if WELCOME_MS > 0
  if (standbyShown_) {
    return false;
  }
#endif
  if (profileScreen_) {
    return false;   // the profile screen replaces the usual one: what changes meanwhile is drawn when it comes back (in full)
  }
  return backlight_.phase() != BacklightFade::OUT;
}

// A big change of the screen. The state (steaming_, standbyShown_...) is already the new one. The backlight fades out, update() draws the new
// screen when it is off (drawNewScreen: the one of the state at that moment, so a second change during the fade only changes what is drawn)
// and fades the backlight in. Without fades (both durations 0) the new screen is drawn at once.
void ScreenController::changeScreen(bool fast) {
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    fade_[row] = Fade();   // the old screen goes away with what was fading and rolling
  }
  volumeRoll_ = DigitRoll();
  durationRoll_ = DigitRoll();

  const uint16_t outMs = fast ? (uint16_t)PROFILE_FADE_OUT_MS : (uint16_t)BACKLIGHT_FADE_OUT_MS;
  const uint16_t inMs = fast ? (uint16_t)PROFILE_FADE_IN_MS : (uint16_t)BACKLIGHT_FADE_IN_MS;
  if (outMs + inMs == 0) {
    backlight_.set(0);
    drawNewScreen();
    backlight_.set(255);
    return;
  }
  backlight_.fadeOut(outMs, inMs);
}

// The screen as the state describes it, over a cleared screen
void ScreenController::drawNewScreen() {
#if WELCOME_MS > 0
  if (standbyShown_) {
    showStandbyPicture();
    return;
  }
#endif
  clearScreen();
  if (profileScreen_) {
    drawProfileScreen();
    return;
  }
  redrawScreen();
}

// The standby: the picture replaces the screen. What changes meanwhile (the temperature...) only marks the fields
// dirty: leaveStandby() draws them all again.
void ScreenController::enterStandby() {
  dropProfileScreen();   // (the picture replaces it)
#if WELCOME_MS > 0
  standbyShown_ = true;
  changeScreen();   // the picture replaces what was fading
#endif
}

// The end of the standby: the picture goes dark, then the icons, the drop (as it is: the no-water error
// may be blinking) and every field are drawn again in the dark, and the screen is lit: it comes back complete, as at start-up.
void ScreenController::leaveStandby() {
  const bool wasOff = screenOff_;
  screenOff_ = false;
#if WELCOME_MS > 0
  (void)wasOff;
  standbyShown_ = false;
  changeScreen();
#else
  if (wasOff) {
    changeScreen();
  }
#endif
}

void ScreenController::standbyScreenOff() {
  if (screenOff_) {
    return;
  }
  screenOff_ = true;
  if (BACKLIGHT_FADE_OUT_MS + BACKLIGHT_FADE_IN_MS == 0) {
    backlight_.set(0);
  } else {
    backlight_.fadeOut();
  }
}

uint8_t ScreenController::profileNumber() const {
  return (uint8_t)(settings().profile + 1);
}

// The screen in full: the icons, the drop (as it is: the no-water error may be blinking) and every field, or the steaming
// temperature alone.
void ScreenController::redrawScreen() {
  if (steamScreen()) {
    drawSteamIcon();   // the thermometer stays
    drawSteamTag(cooldown_);
  } else {
    drawIcons();
    drawDrop(dropBlink_.visible(), profileNumber());
  }
  if (compact_ && !steamScreen()) {
    drawCompactIcons(true);   // over the big thermometer just drawn
  }
  dirty_ = steamScreen() ? (DIRTY_TEMPERATURE | DIRTY_HEATER) : (DIRTY_ALL_VALUES | DIRTY_HEATER);
  dirty_ |= DIRTY_PRESSURE;
  ringLevel_ = 255;
  arcShown_ = 0;                    // the ring is drawn again as it is wanted (the screen was cleared, or the ring is not on it)
  arcErase_ = false;
  temperatureErrorShown_ = false;   // ERR is gone with the rest of the screen
  temperatureKey_ = -1;             // the live temperature is drawn again at once
  volumeRoll_ = DigitRoll();             // the fields are drawn as they are: no roll goes on
  durationRoll_ = DigitRoll();
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    fade_[row] = Fade();            // nor fade
  }
  render(lastNow_);
  if (!steamScreen()) {
    stepArc(255);
  }
}

// Steaming mode: the screen is cleared, the temperature alone is drawn. The encoder sets the steaming temperature.
void ScreenController::enterSteaming() {
  dropProfileScreen();   // (the steaming screen replaces it)
  navPending_ = false;   // a navigation of the settings mode that was settling: the steaming setpoint is what the encoder sets now
  steaming_ = true;
  cooldown_ = false;   // entered again during the cooldown
  steamSetpointShown_ = false;
  editor_.select(PARAMETER_TEMPERATURE);
  temperatureShown_ = liveTemperature_;
  changeScreen();
}

// Out of the steaming mode. cooldown: the boiler is cooled down first, the steaming screen stays with COOLDOWN in place of STEAM (and the
// measured temperature), until endCooldown(). Otherwise back to the brewing at once.
void ScreenController::leaveSteaming(bool cooldown) {
  steaming_ = false;
  if (!cooldown) {
    showBrewing();
    return;
  }
  cooldown_ = true;
  steamSetpointShown_ = false;   // the measured temperature, not the steaming setpoint
  temperatureShown_ = liveTemperature_;
  dirty_ |= DIRTY_TEMPERATURE;
  if (canDraw()) {
    drawSteamTag(true);   // else the screen being drawn again will have it
  }
}

void ScreenController::endCooldown() {
  if (cooldown_) {
    showBrewing();
  }
}

// Back to the brewing: the volume is selected, the real screen is drawn again in full.
void ScreenController::showBrewing() {
  cooldown_ = false;
  activate(PARAMETER_VOLUME);
  showReady();
  changeScreen();
}

// Called on every pass: runs the blinking of the tag and of the drop, then draws what changed.
// Nothing is drawn when nothing changed, which keeps the loop fast.
void ScreenController::update(uint32_t now) {
  lastNow_ = now;
  if (backlight_.step(now) && !screenOff_) {   // (switched off: it stays in the dark, at the end of its fade out)
    drawNewScreen();       // the backlight is off: the new screen, in the dark
    backlight_.fadeIn();
  }
  if (backlight_.phase() == BacklightFade::OUT) {
    return;             // the old screen is going dark: nothing is drawn on it
  }
#if WELCOME_MS > 0
  if (standbyShown_) {
    return;   // the picture of the standby is on the screen: nothing is drawn over it
  }
#endif

  if (profileScreen_) {   // the profile screen: its numbers scroll, then the name comes; long enough after the last one the usual screen comes back
    if ((int32_t)(now - profileNameUntil_) >= 0) {
      leaveProfileScreen();
    } else {
      stepProfileName(now);
      stepProfileRoll(now);
    }
    return;
  }

  if (steamScreen()) {   // the temperature alone: no tag, no drop
    if (steamSetpointShown_ && (int32_t)(now - steamSetpointUntil_) >= 0) {
      const RowLook before = lookOf(ROW_TEMPERATURE, editor_.active());
      steamSetpointShown_ = false;      // the setpoint was shown long enough: the measured temperature (or ERR) comes back
      temperatureKey_ = -1;
      temperatureShown_ = liveTemperature_;
      dirty_ |= DIRTY_TEMPERATURE;
      if (canDraw() && FADE_OUT_MS + FADE_IN_MS > 0) {
        fadeRow(ROW_TEMPERATURE, before, false);   // as a change of parameter: the setpoint fades out, the measured temperature fades in
      }
    }
    stepFades(now);
    render(now);
    return;
  }


  // Blinking tag: shown and hidden alternately, FLUSH_BLINK_MS each (not while the tag fades in: the blinking waits)
  if (tagBlink_.update(now, fade_[ROW_DURATION].active)) {
    dirty_ |= DIRTY_TAG;
  }

  // Blinking drop icon (no-water error): hidden at once, then toggled every DROP_BLINK_MS
  if (dropBlink_.update(now)) {
    drawDrop(dropBlink_.visible(), profileNumber());
  }

  if (navPending_ && (uint32_t)(now - navAt_) >= NAVIGATION_SETTLE_MS) {
    settleNavigation();   // the turning paused: the parameter reached is drawn
  }
  stepFades(now);
  stepSettingsBlink(now);
  render(now);
  stepRolls(now);
  stepArc(ARC_SEGMENTS_PER_UPDATE);
  breatheRing(now);
}

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ScreenController::stepArc(uint8_t most) {
  // In the settings mode the whole ring stays lit: it is what says that the mode is on (the navigation looks like the ready screen)
  const uint8_t wanted = settingsMode_ ? (uint8_t)ARC_SEGMENTS : arcTarget_;
  // (out of the mode a ring left dimmed by its breathing is drawn again as it should be)
  if (arcErase_ || wanted < arcShown_ || (!settingsMode_ && ringLevel_ != 255)) {
    eraseArc();
    arcShown_ = 0;
    arcErase_ = false;
    ringLevel_ = 255;
  }
  if (wanted > arcShown_) {
    if (arcShown_ == 0 && wanted < ARC_SEGMENTS && !settingsMode_) {
      drawArcTrack();   // the arc grows over the faint full circle
    }
    const uint8_t last = (wanted - arcShown_ > most) ? arcShown_ + most : wanted;
    drawArcSegments(arcShown_, last);
    arcShown_ = last;
  }
}

// The full ring of the settings mode blinks as the row being set does: SETTINGS_BLINK_ON_MS shown, fading out, SETTINGS_BLINK_OFF_MS
// hidden, fading in. In the edit it takes the brightness of that row itself (together, and a turn shows both at once); in the
// navigation, where no row blinks, it runs the same cycle alone. Only once the ring is complete: it starts at full brightness.
void ScreenController::breatheRing(uint32_t now) {
  const uint32_t fade = SETTINGS_BLINK_FADE_MS;
  if (!settingsMode_ || arcShown_ < ARC_SEGMENTS || fade == 0) {
    ringStarted_ = false;
    return;
  }
  uint8_t level = ringLevel_;
  if (settingsBlink_) {
    ringStarted_ = false;   // (the navigation starts its cycle again, shown first)
    if (blinkPhase_ == BLINK_SHOWN) {
      level = 255;
    } else if (blinkPhase_ == BLINK_HIDDEN) {
      level = 0;
    } else {
      level = blinkLevel_;
    }
  } else {
    if (!ringStarted_) {
      ringStarted_ = true;
      ringStart_ = now;
      ringFrameAt_ = now;
    }
    const uint32_t phase = (now - ringStart_) % (SETTINGS_BLINK_ON_MS + fade + SETTINGS_BLINK_OFF_MS + fade);
    if (phase < SETTINGS_BLINK_ON_MS) {
      level = 255;
    } else if (phase >= SETTINGS_BLINK_ON_MS + fade && phase < SETTINGS_BLINK_ON_MS + fade + SETTINGS_BLINK_OFF_MS) {
      level = 0;
    } else if ((int32_t)(now - ringFrameAt_) >= 0) {   // a frame of a fade, at most every FADE_FRAME_MS
      ringFrameAt_ = now + FADE_FRAME_MS;
      level = phase < SETTINGS_BLINK_ON_MS + fade
                ? (uint8_t)(255 - 255 * (phase - SETTINGS_BLINK_ON_MS) / fade)
                : (uint8_t)(255 * (phase - SETTINGS_BLINK_ON_MS - fade - SETTINGS_BLINK_OFF_MS) / fade);
    }
  }
  if (level != ringLevel_) {
    ringLevel_ = level;
    drawArcRing(level);
  }
}

// The arc follows the water that went through the machine (In - Out) against what the target needs: the target volume plus the loss
// (the cup holds In - Out - loss), plus the wait of the pre-infusion at ARC_WAIT_ML_PER_S. It moves from the first millilitre, even while the
// cup is still at 0, and it does not stop during the wait. AUTO only: in MANUAL there is no target.
void ScreenController::showWaterSent(float netMl, float waitSeconds, float waitTotalSeconds, float lossMl) {
  // The wait of the pre-infusion counts as water at ARC_WAIT_ML_PER_S: the arc does not stop while the pump is off
  if (waitTotalSeconds < 0.0f) {
    waitTotalSeconds = settings().usedPreinfusion() > 0 ? settings().usedWait() : 0.0f;
  }
  const float waitMl = waitTotalSeconds * ARC_WAIT_ML_PER_S;
  const float needed = settings().volume + (lossMl < 0.0f ? settings().loss : lossMl) + waitMl;
  if (editor_.manualLike() || needed < 1.0f) {
    return;
  }
  const float water = netMl + (waitMl > 0.0f ? waitSeconds * ARC_WAIT_ML_PER_S : 0.0f);
  showArcProgress(water / needed);
}

// The hold of the encoder (settings mode, nothing running): the ring fills with the time held. It uses the ring of the extraction, which is
// empty when nothing runs.
void ScreenController::showHoldArc(float done) {
  holdArc_ = true;
  showArcProgress(done);
}

void ScreenController::clearHoldArc() {
  if (holdArc_) {
    holdArc_ = false;
    arcTarget_ = 0;   // erased by the next stepArc()
  }
}

void ScreenController::startFlushArc() {
  arcTarget_ = 0;
}

void ScreenController::showArcProgress(float done) {
  const float segments = done <= 0.0f ? 0.0f : done * ARC_SEGMENTS;
  const uint8_t target = segments >= ARC_SEGMENTS ? ARC_SEGMENTS : (uint8_t)segments;
  if (target > arcTarget_ || target + 3 < arcTarget_) {   // it only goes back for a real drop (a new extraction), not for the noise of the sensors
    arcTarget_ = target;
  }
}

// The drop icon blinks while the no-water error lasts, and stays on again once it is cleared.
void ScreenController::showVolumeInGrams(bool grams) {
  if (grams == volumeInGrams_) {
    return;
  }
  volumeInGrams_ = grams;
  dirty_ |= DIRTY_VOLUME;   // another look of the field (drawVolume()): drawn whole, with its new unit
}

void ScreenController::showWeight(int16_t tenths) {
  if (tenths == weightTenths_) {
    return;
  }
  weightTenths_ = tenths;
  dirty_ |= DIRTY_VOLUME_NUMBER;   // the unit and the zone follow the look of the field (drawVolume())
}

void ScreenController::showScaleBattery(int8_t percent) {
  if (percent == battery_) {
    return;
  }
  battery_ = percent;
  dirty_ |= DIRTY_VOLUME;   // another look of the field, with its own unit
}

void ScreenController::showNoWater(bool error) {
  if (error) {
    dropBlink_.start();
  } else if (dropBlink_.stop() && canDraw()) {
    drawDrop(true, profileNumber());   // the error is cleared: the drop stays on
  }
}

// ------------------------------------------------------------
// User actions

void ScreenController::applySettings(const Settings &settings) {
  selectVolume();
  editor_.replace(settings);
  temperatureKey_ = -1;   // the offset may have changed: the temperature is displayed again at once
  showReady();
}

// The cup weight entered in CAL is validated (see ParameterEditor::applyCalibration()). Returns the loss.
float ScreenController::applyCalibration(float netMl, float *loss) {
  if (editor_.applyCalibration(netMl, loss)) {
    activate(PARAMETER_VOLUME);   // the calibration is done: back to the volume, not on to the next parameter
  }
  return settings().loss;
}

// The next parameter of the cycle (see ParameterEditor::next())
void ScreenController::selectNextParameter() {
  activate(editor_.next(), true);
}

void ScreenController::moveSelection(int16_t steps) {
  const ActiveParameter target = editor_.moved(activeParameter(), steps);
  if (target == activeParameter()) {
    return;
  }
  if (FADE_OUT_MS + FADE_IN_MS == 0 || NAVIGATION_SETTLE_MS == 0 || steamScreen()) {
    activate(target, true);
    return;
  }
  navPending_ = true;   // the screen keeps showing editor_.active() until the turning pauses
  navTarget_ = target;
  navAt_ = lastNow_;
}

// The screen goes from the parameter it shows to the one selected: ONE change, whatever the parameters passed on the way
void ScreenController::settleNavigation() {
  if (!navPending_) {
    return;
  }
  navPending_ = false;
  if (navTarget_ != editor_.active()) {   // (else turned all the way round: nothing changed)
    activate(navTarget_, true);
  }
}

// Selects a parameter and sets what its field shows: the setpoint while the temperature is edited, the target
// volume when the volume is selected, the live temperature again when the temperature is left.
void ScreenController::activate(ActiveParameter next, bool animate, bool modeChange) {
  settleNavigation();   // a selection that is only known, not drawn yet, is drawn first: the rows below start from what is on the screen
  // What the rows show now. A row that was fading shows its final look at once: the next change starts from it.
  RowLook before[ROW_COUNT];
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    before[row] = lookOf((Row)row, editor_.active());
  }
  finishFades();
  showSettingsRow();   // the blinking starts again on the new parameter, shown first

  const ActiveParameter previous = editor_.active();
  editor_.select(next);

  if (previous == PARAMETER_TEMPERATURE) {
    temperatureShown_ = liveTemperature_;
    temperatureKey_ = -1;               // the live temperature is displayed again at once
  }
  if (editor_.active() == PARAMETER_TEMPERATURE) {
    temperatureShown_ = settings().temperature;   // the setpoint is shown while it is edited
  }
  if (editor_.active() == PARAMETER_VOLUME) {
    volumeShown_ = editor_.readyVolume();                // the target volume, not the last extraction
    if (editor_.timed()) {
      durationShown_ = editor_.readyDuration();          // "Time": its target is the duration
    }
  }

  if (!animate || FADE_OUT_MS + FADE_IN_MS == 0 || steamScreen()) {
    dirty_ |= DIRTY_ALL_VALUES;         // the size of the digits changes
    return;
  }

  if (modeChange) {
    // The rows as they are when the machine is ready in the new mode (showReady() does the same, just after): the fades go to them
    durationShown_ = 0;
    volumeTagShown_ = PHASE_TAG_NONE;
    durationTagShown_ = PHASE_TAG_NONE;
  }

  // The rows that do not change are not touched, the ones that only change their number are drawn again, the others fade
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    const RowLook after = lookOf((Row)row, editor_.active());
    if (after == before[row]) {
      continue;
    }
    // The row takes another look: a roll of its number in progress stops (its frames would be drawn over the new look)
    if (row == ROW_VOLUME) {
      volumeRoll_ = DigitRoll();
    } else if (row == ROW_DURATION) {
      durationRoll_ = DigitRoll();
    }
    if (after.sameShape(before[row]) && !modeChange) {   // at a change of mode a new number fades too
      dirty_ |= dirtyOf((Row)row);
      continue;
    }
    if (!modeChange && row == rowOf(previous) && row != rowOf(next)) {
      // The row of the parameter that was selected goes back to its normal size at once, without a fade: the eye follows the new parameter
      dirty_ |= dirtyOf((Row)row);
      if (row == ROW_TEMPERATURE) {
        temperatureErrorShown_ = false;
      }
      continue;
    }
    fade_[row] = Fade();
    fade_[row].active = true;
    fade_[row].from = before[row];
    fade_[row].to = after;
    if (row == ROW_TEMPERATURE) {
      temperatureErrorShown_ = false;   // "ERR" is drawn again when the fades are over
    }
  }
}

// Changes the selected parameter by delta, kept between its limits (ParameterEditor). Returns true if the value changed: its field
// shows the new value at once.
bool ScreenController::adjustActiveParameter(int16_t delta) {
  finishFades();   // a value is set on a row that shows its final look
  showSettingsRow();   // the value being set is seen while it is set
  const ActiveParameter active = editor_.active();
  const RowLook before = lookOf(ROW_TEMPERATURE, active);
  if (!editor_.adjust(delta, steaming_)) {
    return false;
  }

  if (active == PARAMETER_VOLUME && editor_.timed()) {
    durationShown_ = settings().timeSeconds;
  } else if (active == PARAMETER_VOLUME) {
    volumeShown_ = settings().volume;
  } else if (active == PARAMETER_TEMPERATURE) {
    temperatureShown_ = editor_.temperatureSetting(steaming_);
    if (steaming_) {
      steamSetpointShown_ = true;
      steamSetpointUntil_ = millis() + STEAM_SETPOINT_SHOW_MS;
      // The first turn: the measured temperature fades out and the setpoint fades in, as at a change of parameter (the next turns only
      // change the number, which the fade in follows)
      if (canDraw() && FADE_OUT_MS + FADE_IN_MS > 0) {
        fadeRow(ROW_TEMPERATURE, before, false);
      }
    }
  }
  dirty_ |= dirtyOfSetting(active);
  return true;
}

bool ScreenController::selectProfile(int16_t delta) {
  const int16_t count = profileCount();
  if (count < 2 || delta == 0) {
    return false;
  }
  const uint32_t turnedAt = millis();
  profileTurnedAt_ = turnedAt;
  profileNameUntil_ = turnedAt + PROFILE_NAME_SHOW_MS;
  if (!profileScreen_) {
    // The first turn opens the screen on the profile in use, without changing it (asked by the user 2026-12-07): the whole screen goes
    // dark, the profile screen is drawn in the dark (drawNewScreen) and lit
    profileScreen_ = true;
    profileFading_ = false;
    profileMoved_ = false;
    profileNamePending_ = false;
    profileNameIndex_ = (uint8_t)settings().profile;
    changeScreen(true);
    return false;
  }
  profileDirection_ = delta > 0 ? 1 : -1;
  // One profile per notch: the notches that came together (a quick turn) all count
  const int16_t notches = delta / ENCODER_STEP != 0 ? delta / ENCODER_STEP : (delta > 0 ? 1 : -1);
  const int16_t next = (int16_t)(((settings().profile + notches) % count + count) % count);
  editor_.setProfile(next);
  volumeShown_ = editor_.readyVolume();       // the targets of this profile, for the usual screen that comes back
  durationShown_ = editor_.readyDuration();

  // Only the dots and the numbers scroll, the name stays; it follows after the last turn (stepProfileName). While the screen goes dark,
  // the one drawn in the dark will have the dots of the profile of the settings.
  profileNamePending_ = true;
  profileMoved_ = backlight_.phase() != BacklightFade::OUT;
  return true;
}

// The profile screen is replaced by another one (standby, steaming, or leaveProfileScreen()): nothing of it is awaited any more. Its
// fade left on would keep animating() true, and the data flash would never be written.
void ScreenController::dropProfileScreen() {
  profileScreen_ = false;
  profileFading_ = false;
  profileRolling_ = false;
  profileMoved_ = false;
  profileNamePending_ = false;
}

void ScreenController::leaveProfileScreen() {
  if (!profileScreen_) {
    return;
  }
  dropProfileScreen();
  setTextBrightness(255);
  changeScreen(true);   // the usual screen, drawn in the dark (every field: what changed meanwhile too)
}

// The profile screen, over a cleared screen: "PROFILE", the dots of the profile of the settings, and the name at full brightness (the
// one of the profile before the turns, if its follower is still awaited: see stepProfileName)
void ScreenController::drawProfileScreen() {
  profileIndexShown_ = (uint8_t)settings().profile;
  profileFading_ = false;
  profileMoved_ = false;
  setTextBrightness(255);
  drawProfileTitle();
  drawProfileName(profileAt(profileNameIndex_).shortName, false);
  drawProfileDots(profileIndexShown_, (uint8_t)profileCount());
  profileRolling_ = false;
  numberShown_ = profileNumber();
  numberX_ = profileDotX(profileIndexShown_, (uint8_t)profileCount());
  drawProfileNumber(numberX_, numberShown_, numberShown_, 1, 255);
}

// The dots show the profile of the settings and its number rolls there from where it is
void ScreenController::showProfilePosition() {
  drawProfileDots(profileIndexShown_, (uint8_t)profileCount());
  numberPrevious_ = numberShown_;
  numberShown_ = profileNumber();
  numberFrom_ = numberX_;
  numberTo_ = profileDotX(profileIndexShown_, (uint8_t)profileCount());
  if (PROFILE_ROLL_MS == 0 || (numberShown_ == numberPrevious_ && numberTo_ == numberFrom_)) {
    profileRolling_ = false;
    numberX_ = numberTo_;
    drawProfileNumber(numberX_, numberShown_, numberShown_, 1, 255);
    return;
  }
  profileRolling_ = true;
  profileRollStarted_ = false;
}

void ScreenController::stepProfileRoll(uint32_t now) {
  if (!profileRolling_) {
    return;
  }
  if (!profileRollStarted_) {
    profileRollStarted_ = true;
    profileRollStart_ = now;
    profileRollFrameAt_ = now;
  }
  if ((int32_t)(now - profileRollFrameAt_) < 0) {
    return;
  }
  profileRollFrameAt_ = now + PROFILE_ROLL_FRAME_MS;
  const uint32_t elapsed = now - profileRollStart_;
  const uint32_t duration = PROFILE_ROLL_MS > 0 ? PROFILE_ROLL_MS : 1;
  const uint32_t remaining = elapsed >= duration ? 0 : 255 - elapsed * 255 / duration;
  const uint8_t progress = (uint8_t)(255 - remaining * remaining / 255);   // fast first, slow at the end
  numberX_ = numberFrom_ + (int16_t)((int32_t)(numberTo_ - numberFrom_) * progress / 255);
  drawProfileNumber(numberX_, numberShown_, numberPrevious_, profileDirection_, progress);
  if (elapsed >= duration) {
    profileRolling_ = false;
  }
}

// After a turn: the dots and the number move, the name stays. PROFILE_NAME_DELAY_MS after the last turn it gives way to the name of the
// chosen profile as at a change of parameter: down to dark in FADE_OUT_MS, then the new one from FADE_IN_START_PERCENT up (ease-out) in
// FADE_IN_MS, a frame every FADE_FRAME_MS at most. A turn during that fade brings the name on the screen back to full brightness.
void ScreenController::stepProfileName(uint32_t now) {
  if (profileMoved_) {
    profileMoved_ = false;
    profileIndexShown_ = (uint8_t)settings().profile;
    showProfilePosition();
    if (profileFading_) {
      profileFading_ = false;
      drawProfileName(profileAt(profileNameIndex_).shortName, false);
    }
  }
  if (profileNamePending_) {
    if ((int32_t)(now - profileTurnedAt_) < (int32_t)PROFILE_NAME_DELAY_MS) {
      return;
    }
    profileNamePending_ = false;
    profileFading_ = true;   // (nothing to do if the turns came back to the name on the screen: it ends at once)
    profileFadeStart_ = now;
    profileFrameAt_ = now;
    if (profileNameIndex_ == (uint8_t)settings().profile) {
      profileFading_ = false;
    }
  }
  if (!profileFading_ || (int32_t)(now - profileFrameAt_) < 0) {
    return;
  }
  profileFrameAt_ = now + FADE_FRAME_MS;

  const uint32_t elapsed = now - profileFadeStart_;
  const bool outgoing = profileNameIndex_ != (uint8_t)settings().profile;
  uint8_t level = 255;
  bool swap = false;
  if (outgoing && elapsed < FADE_OUT_MS) {
    level = (uint8_t)(255 - elapsed * 255 / FADE_OUT_MS);
  } else {
    swap = outgoing;   // dark: the new name replaces the old one
    profileNameIndex_ = (uint8_t)settings().profile;
    const uint32_t inElapsed = elapsed > FADE_OUT_MS ? elapsed - FADE_OUT_MS : 0;
    if (inElapsed >= FADE_IN_MS) {
      profileFading_ = false;
    } else {
      const uint32_t start = 255 * FADE_IN_START_PERCENT / 100;
      const uint32_t remaining = 255 - inElapsed * 255 / FADE_IN_MS;
      const uint32_t eased = 255 - remaining * remaining * remaining / (255 * 255);   // 0 to 255, fast first
      level = (uint8_t)(start + eased * (255 - start) / 255);
    }
  }
  setTextBrightness(level);
  drawProfileName(profileAt(profileNameIndex_).shortName, swap);
  setTextBrightness(255);
}

// The volume and the temperature are drawn whole; a setting shown with its tag (pre-infusion, limit, CAL, wait, flush) only has its number
// drawn again.
uint8_t ScreenController::dirtyOfSetting(ActiveParameter parameter) const {
  switch (parameter) {
    case PARAMETER_VOLUME:           return editor_.timed() ? DIRTY_DURATION : DIRTY_VOLUME;
    case PARAMETER_PREINFUSION:
    case PARAMETER_WARM:
    case PARAMETER_FLOW_LIMIT:
    case PARAMETER_CALIBRATION:      return DIRTY_VOLUME_NUMBER;
    case PARAMETER_PREINFUSION_WAIT:
    case PARAMETER_FLUSH:            return DIRTY_DURATION_NUMBER;
    default:                         return DIRTY_TEMPERATURE;
  }
}

// ------------------------------------------------------------
// Machine state to show

// The probe is faulty: "ERR" replaces the temperature.
void ScreenController::showTemperatureError() {
  if (!temperatureError_) {
    temperatureError_ = true;
    dirty_ |= DIRTY_TEMPERATURE;
  }
}

// The measured temperature (water temperature, offset already removed). Refreshed at most every
// TEMPERATURE_DISPLAY_MS, and redrawn only if the displayed text changes.
void ScreenController::showLiveTemperature(uint32_t now, double celsius) {
  liveTemperature_ = celsius;
  if (temperatureError_) {
    temperatureError_ = false;
    temperatureKey_ = -1;               // the temperature is displayed again at once
  }

  // While the temperature setpoint is edited, the setpoint is shown instead (steaming: for STEAM_SETPOINT_SHOW_MS after the
  // last turn)
  if (steamScreen() ? steamSetpointShown_ : editor_.active() == PARAMETER_TEMPERATURE) {
    return;
  }

  if (temperatureKey_ >= 0 && (uint32_t)(now - lastTemperatureAt_) < TEMPERATURE_DISPLAY_MS) {
    return;
  }
  lastTemperatureAt_ = now;

  // One decimal below 100 degrees, integer above: redraw only when the displayed text changes
  const int16_t key = (celsius < 100.0)
    ? (int16_t)(celsius * 10.0 + 0.5)
    : (int16_t)((int)(celsius + 0.5) * 10);

  if (key != temperatureKey_) {
    temperatureKey_ = key;
    temperatureShown_ = celsius;
    dirty_ |= DIRTY_TEMPERATURE;
  }
}

// The heater indicator is redrawn only when the heater switches.
void ScreenController::showHeaterState(bool on) {
  if (heaterKnown_ && on == heaterShown_) {
    return;
  }
  heaterKnown_ = true;
  heaterShown_ = on;
  dirty_ |= DIRTY_HEATER;
}

// An extraction starts: volume and duration start again at 0, without tag.
void ScreenController::showExtractionStarted(bool keepArc) {
  leaveProfileScreen();   // (the usual screen comes back with the fast fade, the values of the extraction on it)
  volumeShown_ = 0;
  durationShown_ = 0;
  volumeTagShown_ = PHASE_TAG_NONE;
  durationTagShown_ = PHASE_TAG_NONE;
  tagBlink_.stop();
  dirty_ |= DIRTY_VOLUME | DIRTY_DURATION;
  if (!keepArc) {
    arcTarget_ = 0;   // the ring of the last extraction (if it is still there) goes, the new one starts empty
  }
}

// Nothing is going on: the fields show the target volume (0 in MANUAL) and 0 s.
void ScreenController::showReady() {
  arcTarget_ = 0;                 // nothing is going on: no ring
  // The rows that change (their tag, or their number: "27 s" -> "0 s") fade, as at a change of parameter. A row that is in a fade already
  // (a change of mode) goes on with it.
  const bool animate = canAnimate();
  RowLook before[2] = {lookOf(ROW_VOLUME, editor_.active()), lookOf(ROW_DURATION, editor_.active())};
  if (tagBlink_.blinking() && !tagBlink_.visible() && blinkingTag(before[1].tag)) {
    before[1].tag = PHASE_TAG_NONE;   // the tag is hidden by its blinking: nothing of it to fade out
  }

  volumeShown_ = editor_.readyVolume();   // the target volume, not the last extraction
  durationShown_ = editor_.readyDuration();
  volumeTagShown_ = PHASE_TAG_NONE;
  durationTagShown_ = PHASE_TAG_NONE;
  tagBlink_.stop();
  if (!(animate && !fade_[ROW_VOLUME].active && fadeRow(ROW_VOLUME, before[0], true))) {
    dirty_ |= DIRTY_VOLUME;
  }
  if (!(animate && !fade_[ROW_DURATION].active && fadeRow(ROW_DURATION, before[1], true))) {
    dirty_ |= DIRTY_DURATION;
  }
}

// The next four functions give the screen the values of the phase in progress, each with its tag.
// Main extraction (or the final values of a finished one): volume and elapsed time, no tag.
void ScreenController::showExtractionProgress(uint16_t volumeMl, uint16_t durationSeconds) {
  showExtractionValues(volumeMl, PHASE_TAG_NONE, durationSeconds, PHASE_TAG_NONE);
}

// Pre-infusion: the millilitres left to send, tag "PRE".
void ScreenController::showPreinfusion(uint16_t mlLeft, uint16_t durationSeconds) {
  showExtractionValues(mlLeft, PHASE_TAG_PREINFUSION, durationSeconds, PHASE_TAG_NONE);
}

// Pre-infusion wait: the seconds left, tag "WAIT".
void ScreenController::showPreinfusionWait(uint16_t volumeMl, uint16_t secondsLeft) {
  showExtractionValues(volumeMl, PHASE_TAG_NONE, secondsLeft, PHASE_TAG_PREINFUSION_WAIT);
}

// Flush: the tag "FLUSH" is fixed while waiting for the push, and blinks while flushing.
void ScreenController::showFlush(uint16_t volumeMl, uint16_t secondsLeft, bool flushing) {
  showExtractionValues(volumeMl, PHASE_TAG_NONE, secondsLeft, PHASE_TAG_FLUSH);

  // The tag blinks while flushing; it is shown again (and stops blinking) otherwise
  if (flushing) {
    tagBlink_.start();
  } else if (tagBlink_.stop()) {
    dirty_ |= DIRTY_TAG;
  }
}

// Warm up of the cup: the water and the time, the tag "WARM" blinking.
void ScreenController::showWarm(uint16_t volumeMl, uint16_t seconds) {
  showExtractionValues(volumeMl, PHASE_TAG_NONE, seconds, PHASE_TAG_WARM);
  tagBlink_.start();
}

// A whole field is redrawn when its tag changes; when only the number changes (countdown,
// elapsed time, volume), the tag is left alone.
// A tag that appears or disappears (PRE, WAIT, FLUSH) fades like a change of parameter (the look of the row changes).
void ScreenController::showExtractionValues(uint16_t volumeValue, PhaseTag volumeTag, uint16_t durationValue, PhaseTag durationTag) {
  const bool animate = (volumeTag != volumeTagShown_ || durationTag != durationTagShown_) && canAnimate();
  RowLook before[2];
  if (animate) {
    before[0] = lookOf(ROW_VOLUME, editor_.active());
    before[1] = lookOf(ROW_DURATION, editor_.active());
    if (tagBlink_.blinking() && !tagBlink_.visible() && blinkingTag(before[1].tag)) {
      before[1].tag = PHASE_TAG_NONE;   // the tag is hidden by its blinking: nothing of it to fade out
    }
    finishFades();   // a row that was fading shows its final look: the next change starts from it
  }

  if (volumeTag != volumeTagShown_) {
    volumeShown_ = (int16_t)volumeValue;
    volumeTagShown_ = volumeTag;
    if (!(animate && fadeRow(ROW_VOLUME, before[0], false))) {
      dirty_ |= DIRTY_VOLUME;
    }
  } else if ((int16_t)volumeValue != volumeShown_) {
    volumeRoll_.request(volumeShown_);                // (a roll in progress ends at once, then the new one starts)
    volumeShown_ = (int16_t)volumeValue;
    dirty_ |= DIRTY_VOLUME_NUMBER;
  }
  if (durationTag != durationTagShown_) {
    durationShown_ = (int16_t)durationValue;
    durationTagShown_ = durationTag;
    tagBlink_.stop();     // a new tag is drawn whole, and visible
    if (!(animate && fadeRow(ROW_DURATION, before[1], false))) {
      dirty_ |= DIRTY_DURATION;
    }
  } else if ((int16_t)durationValue != durationShown_) {
    durationRoll_.request(durationShown_);
    durationShown_ = (int16_t)durationValue;
    dirty_ |= DIRTY_DURATION_NUMBER;
  }
}

// ------------------------------------------------------------
// Drawing: only the dirty fields

// Draws the fields marked dirty. The size of the digits shows which parameter is selected (large = selected),
// and the field of a parameter being edited shows that parameter instead of the extraction values.
void ScreenController::render(uint32_t now) {
  if (dirty_ == DIRTY_NONE) {
    return;
  }

  // The rows in a fade are drawn by stepFades(), and again as they are when it is over
  uint8_t dirty = dirty_ & ~fadingRows();
  dirty_ = DIRTY_NONE;
  if (blinkPhase_ != BLINK_SHOWN) {   // the blinking row of the settings mode is fading or hidden: what it has to draw waits
    const uint8_t numberToo = settingsRow_ == ROW_VOLUME ? DIRTY_VOLUME_NUMBER : (settingsRow_ == ROW_DURATION ? DIRTY_DURATION_NUMBER : DIRTY_HEATER);
    const uint8_t held = dirty & (dirtyOf((Row)settingsRow_) | numberToo);
    dirty &= ~held;
    dirty_ |= held;
  }

  if (steamScreen()) {   // the temperature alone, and the heater dot
    if (dirty & DIRTY_TEMPERATURE) {
      const bool error = temperatureError_ && !steamSetpointShown_;
      drawSteamTemperature(temperatureShown_, error);
    }
    if (dirty & (DIRTY_HEATER | DIRTY_TEMPERATURE)) {   // after the temperature: its zone can erase the edge of the dot
      drawHeaterIndicator(heaterShown_, true);
    }
    if (dirty & DIRTY_PRESSURE) {
      drawSteamPressure(pressureShown_, pressureValidShown_, pressurePresent_);
    }
    return;
  }

  if (compact_) {   // the compact top: the pressure and the temperature in small rows (the volume and the duration as usual, below)
    if (dirty & DIRTY_PRESSURE) {
      drawCompactPressure(pressureShown_, pressureValidShown_);
    }
    if (dirty & DIRTY_TEMPERATURE) {
      drawCompactTemperature(temperatureShown_, temperatureError_ && editor_.active() != PARAMETER_TEMPERATURE);
    }
    if (dirty & (DIRTY_HEATER | DIRTY_TEMPERATURE)) {
      drawCompactHeaterIndicator(heaterShown_);
    }
    dirty &= ~(DIRTY_TEMPERATURE | DIRTY_HEATER);
  }

  if ((dirty & DIRTY_TEMPERATURE) && temperatureError_ && editor_.active() != PARAMETER_TEMPERATURE) {
    // "ERR" erases its zone before it is drawn: it is drawn again only if something else was drawn there since,
    // not each time the field is marked dirty without a change (a change to the next parameter)
    if (!temperatureErrorShown_) {
      drawTemperatureError();
      temperatureErrorShown_ = true;
    }
  } else if (dirty & DIRTY_TEMPERATURE) {
    drawTemperature(temperatureShown_, editor_.active() == PARAMETER_TEMPERATURE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL);
    temperatureErrorShown_ = false;
  }
  if (dirty & (DIRTY_VOLUME | DIRTY_VOLUME_NUMBER)) {
    // The tag is redrawn only if the whole field is dirty (not when only the number changed).
    const bool redrawTag = (dirty & DIRTY_VOLUME) != 0;

    // While the pre-infusion volume (or the cup weight of the calibration) is selected, the field shows that
    // setting (large digits, with its tag).
    // Otherwise it shows the volume (or the countdown of the pre-infusion volume).
    if (editor_.active() == PARAMETER_PREINFUSION) {
      volumeRoll_ = DigitRoll();   // a setting is drawn as it is: its number does not roll
      drawPreinfusionSetting(settings().usedPreinfusion(), redrawTag);   // "Off", "Auto" or the volume
    } else if (editor_.active() == PARAMETER_WARM) {
      volumeRoll_ = DigitRoll();
      drawVolume(settings().warm, TEXT_SIZE_LARGE, PHASE_TAG_WARM, redrawTag);
    } else if (editor_.active() == PARAMETER_FLOW_LIMIT) {
      volumeRoll_ = DigitRoll();
      drawFlowLimit(settings().usedFlowLimit(), redrawTag);
    } else if (editor_.active() == PARAMETER_CALIBRATION) {
      volumeRoll_ = DigitRoll();
      drawVolume(editor_.calibrationValue(), TEXT_SIZE_LARGE, PHASE_TAG_CALIBRATION, redrawTag);   // the weight of the cup
    } else if (!redrawTag && volumeRoll_.requested()) {
      // A new number during an extraction: it rolls. The screen shows the old one until the first frame.
      int16_t finished;
      if (volumeRoll_.start(now, ROLL_VOLUME_MS, finished)) {
        drawVolumeValue(finished, false, DISPLAY_ROLL_DONE);
      }
      if (!volumeRoll_.active()) {
        drawVolumeValue(volumeShown_, false, DISPLAY_ROLL_DONE);
      }
    } else {
      volumeRoll_ = DigitRoll();
      drawVolumeValue(volumeShown_, redrawTag, DISPLAY_ROLL_DONE);
    }
  }
  if (dirty & (DIRTY_DURATION | DIRTY_DURATION_NUMBER)) {
    // The tag is redrawn only if the whole field is dirty (not when only the number changed).
    const bool redrawTag = (dirty & DIRTY_DURATION) != 0;

    // While the wait or flush time is selected, the field shows that setting (large digits, with its tag).
    // Otherwise it shows the duration of the extraction (or the countdown of the wait or of the flush).
    if (editor_.active() == PARAMETER_PREINFUSION_WAIT) {
      durationRoll_ = DigitRoll();
      drawDuration(settings().usedWait(), TEXT_SIZE_LARGE, PHASE_TAG_PREINFUSION_WAIT, redrawTag);
    } else if (editor_.active() == PARAMETER_FLUSH) {
      durationRoll_ = DigitRoll();
      drawDuration(settings().flush, TEXT_SIZE_LARGE, PHASE_TAG_FLUSH, redrawTag);
    } else if (!redrawTag && durationRoll_.requested()) {
      int16_t finished;
      if (durationRoll_.start(now, ROLL_DURATION_MS, finished)) {
        drawDurationValue(finished, false, DISPLAY_ROLL_DONE);
      }
      if (!durationRoll_.active()) {
        drawDurationValue(durationShown_, false, DISPLAY_ROLL_DONE);
      }
    } else {
      durationRoll_ = DigitRoll();
      drawDurationValue(durationShown_, redrawTag, DISPLAY_ROLL_DONE);
    }
  }
  // The blinking tag, after the duration: it also gives the right state to a tag just redrawn. Not while the duration row shows a setting
  // (wait, flush): the tag of that setting is on the screen.
  if ((dirty & DIRTY_TAG) && blinkingTag(durationTagShown_) && (rowOf(editor_.active()) != ROW_DURATION || editor_.active() == PARAMETER_VOLUME)) {
    drawPhaseTag(durationTagShown_, tagBlink_.visible());
  }
  if (dirty & DIRTY_HEATER) {
    drawHeaterIndicator(heaterShown_);
  }
}

// ------------------------------------------------------------
// The pressure transducer

// The text of a pressure as a number (redrawn only when it changes): always the tenths, as drawCompactPressure()
int16_t ScreenController::pressureKeyOf(float bar, bool valid) {
  if (!valid) {
    return -1;
  }
  const int16_t tenths = (int16_t)((bar < 0.0f ? 0.0f : bar) * 10.0f + 0.5f);
  return tenths > 999 ? 999 : tenths;
}

void ScreenController::showPressure(uint32_t now, bool present, bool extracting, float bar, bool valid) {
  // The steaming screen: the pressure under STEAM (it appears or goes when the transducer starts or fails to)
  if (present != pressurePresent_) {
    pressurePresent_ = present;
    pressureKey_ = -2;
  }

  // The layout of the top of the screen (not on the steaming screen, which has its own)
  setCompact(present && extracting && !steamScreen());

  if (!present) {
    return;
  }
  const int16_t key = pressureKeyOf(bar, valid);
  if (key == pressureKey_) {
    return;
  }
  // A change of the number at most every PRESSURE_DISPLAY_MS (the "--" of a fault and the first value at once)
  if (pressureKey_ >= 0 && key >= 0 && (uint32_t)(now - lastPressureAt_) < PRESSURE_DISPLAY_MS) {
    return;
  }
  lastPressureAt_ = now;
  pressureKey_ = key;
  pressureShown_ = bar;
  pressureValidShown_ = valid;
  dirty_ |= DIRTY_PRESSURE;
}

// The top of the screen changes layout: its zone is erased and its icons drawn, the temperature and the dot drawn again in the new layout.
// On a screen about to be replaced (canDraw() false) only the state changes: redrawScreen() will draw it.
void ScreenController::setCompact(bool compact) {
  if (compact == compact_) {
    return;
  }
  compact_ = compact;
  fade_[ROW_TEMPERATURE] = Fade();   // a fade of the big temperature does not go on in the small row (nor the other way)
  temperatureErrorShown_ = false;
  temperatureKey_ = -1;
  pressureKey_ = -2;                 // drawn again at once
  if (canDraw() && !steamScreen()) {
    drawCompactIcons(compact_);
    dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
  }
}

// ------------------------------------------------------------
// Rolling digits

// The volume field as it shows the extraction (see render()), with the progress of a roll
void ScreenController::drawVolumeValue(int16_t value, bool redrawTag, uint8_t progress) {
  drawVolume(volumeField(value), editor_.active() == PARAMETER_VOLUME && !timeBeingSet(editor_.active()) ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL, volumeTag(), redrawTag, progress);
}

void ScreenController::drawDurationValue(int16_t value, bool redrawTag, uint8_t progress) {
  drawDuration(value, durationSize(editor_.active()), durationTagShown_, redrawTag, progress);
}

// "Time": the volume stays in large digits as with the other profiles; the duration takes them only while it is being set
bool ScreenController::timeBeingSet(ActiveParameter active) const {
  return settingsMode_ && editor_.timed() && active == PARAMETER_VOLUME;
}

TextSize ScreenController::durationSize(ActiveParameter active) const {
  return timeBeingSet(active) && durationTagShown_ == PHASE_TAG_NONE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL;
}

// Draws the next frame of each roll in progress, when it is due, and the end of a roll (the new number as it is).
void ScreenController::stepRolls(uint32_t now) {
  uint8_t progress;
  if (volumeRoll_.frame(now, ROLL_VOLUME_MS, progress)) {
    drawVolumeValue(volumeShown_, false, progress);
  }
  if (durationRoll_.frame(now, ROLL_DURATION_MS, progress)) {
    drawDurationValue(durationShown_, false, progress);
  }
}

// ------------------------------------------------------------
// Change of parameter: the rows fade out, then in

// What a row shows when the parameter 'active' is selected (see render())
ScreenController::RowLook ScreenController::lookOf(Row row, ActiveParameter active) const {
  RowLook look;
  if (row == ROW_TEMPERATURE && steamScreen()) {
    // The steaming mode: large digits, the setpoint being set or the measured temperature (or ERR)
    look.size = TEXT_SIZE_LARGE;
    look.kind = steamSetpointShown_ ? LOOK_STEAM_SETPOINT : (temperatureError_ ? LOOK_ERROR : LOOK_VALUE);
    look.value = temperatureShown_;
  } else if (row == ROW_TEMPERATURE) {
    if (temperatureError_ && active != PARAMETER_TEMPERATURE) {
      look.kind = LOOK_ERROR;
    } else {
      look.size = active == PARAMETER_TEMPERATURE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL;
      look.value = temperatureShown_;
    }
  } else if (row == ROW_VOLUME) {
    if (active == PARAMETER_PREINFUSION) {
      look.kind = LOOK_PREINFUSION; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_PREINFUSION; look.value = settings().usedPreinfusion();
    } else if (active == PARAMETER_WARM) {
      look.kind = LOOK_WARM; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_WARM; look.value = settings().warm;
    } else if (active == PARAMETER_FLOW_LIMIT) {
      look.kind = LOOK_FLOW_LIMIT; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_LIMIT; look.value = settings().usedFlowLimit();
    } else if (active == PARAMETER_CALIBRATION) {
      look.kind = LOOK_CALIBRATION; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_CALIBRATION; look.value = editor_.calibrationValue();
    } else {
      look.size = active == PARAMETER_VOLUME && !timeBeingSet(active) ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL; look.tag = volumeTag(); look.value = volumeField(volumeShown_);
    }
  } else {
    if (active == PARAMETER_PREINFUSION_WAIT) {
      look.kind = LOOK_WAIT; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_PREINFUSION_WAIT; look.value = settings().usedWait();
    } else if (active == PARAMETER_FLUSH) {
      look.kind = LOOK_FLUSH; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_FLUSH; look.value = settings().flush;
    } else {
      look.size = durationSize(active); look.tag = durationTagShown_; look.value = durationShown_;
    }
  }
  return look;
}

// Draws a row as the look says, whole, with its text at the brightness given. Its zone is erased first, unless erase is false (the next
// frame of a fade with the same look: the text is drawn over the last frame).
void ScreenController::drawLook(Row row, const RowLook &look, uint8_t brightness, bool erase) {
  if (erase) {
    forgetField(row);   // the whole row is drawn: the pixels on the screen are at another brightness
  } else {
    repaintField(row);
  }
  setTextBrightness(brightness);
  if (row == ROW_TEMPERATURE && steamScreen()) {
    drawSteamTemperature(look.value, look.kind == LOOK_ERROR);
    setTextBrightness(255);
    drawHeaterIndicator(heaterShown_, true);   // the zone of the temperature reaches the edge of the dot
    return;
  }
  if (row == ROW_TEMPERATURE) {
    if (look.kind == LOOK_ERROR) {
      drawTemperatureError();
    } else {
      drawTemperature(look.value, (TextSize)look.size);
    }
  } else if (row == ROW_VOLUME) {
    if (look.kind == LOOK_FLOW_LIMIT) {
      drawFlowLimit((uint16_t)look.value, true);
    } else if (look.kind == LOOK_PREINFUSION) {
      drawPreinfusionSetting((uint16_t)look.value, true);
    } else {
      drawVolume((uint16_t)(int32_t)look.value, (TextSize)look.size, (PhaseTag)look.tag, true);   // (a weight can be negative)
    }
  } else {
    drawDuration((uint16_t)look.value, (TextSize)look.size, (PhaseTag)look.tag, true);
  }
  setTextBrightness(255);
}

ScreenController::Row ScreenController::rowOf(ActiveParameter parameter) const {
  if (timeBeingSet(parameter)) {
    return ROW_DURATION;
  }
  if (parameter == PARAMETER_TEMPERATURE) {
    return ROW_TEMPERATURE;
  }
  if (parameter == PARAMETER_PREINFUSION_WAIT || parameter == PARAMETER_FLUSH) {
    return ROW_DURATION;
  }
  return ROW_VOLUME;   // the volume, the calibration, the pre-infusion, the flow limit
}

uint8_t ScreenController::dirtyOf(Row row) const {
  return row == ROW_TEMPERATURE ? DIRTY_TEMPERATURE : (row == ROW_VOLUME ? DIRTY_VOLUME : DIRTY_DURATION);
}

bool ScreenController::canAnimate() const {
  return !steamScreen() && canDraw() && FADE_OUT_MS + FADE_IN_MS > 0;
}

bool ScreenController::fadeRow(Row row, const RowLook &before, bool numberToo) {
  if (row == ROW_TEMPERATURE && compact_) {
    return false;   // the small temperature row of the compact top does not fade: it is drawn at once
  }
  const RowLook after = lookOf(row, editor_.active());
  if (numberToo ? after == before : after.sameShape(before)) {
    return false;
  }
  if (row == ROW_VOLUME) {
    volumeRoll_ = DigitRoll();   // its number is drawn as it is, by the fade
  } else if (row == ROW_DURATION) {
    durationRoll_ = DigitRoll();
  }
  fade_[row] = Fade();
  fade_[row].active = true;
  fade_[row].from = before;
  fade_[row].to = after;
  return true;
}

// The dirty flags of the rows that are in a fade
uint8_t ScreenController::fadingRows() const {
  uint8_t flags = DIRTY_NONE;
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      flags |= (row == ROW_TEMPERATURE) ? DIRTY_TEMPERATURE : (row == ROW_VOLUME ? (DIRTY_VOLUME | DIRTY_VOLUME_NUMBER)
                                                                               : (DIRTY_DURATION | DIRTY_DURATION_NUMBER));
    }
  }
  return flags;
}

// A fade (of a row or of the backlight) or a roll is going on or has just been asked for: the frames come from update(), a block operation of the data flash now would
// make them jerk
bool ScreenController::animating() const {
  if (backlight_.phase() != BacklightFade::STEADY && !(screenOff_ && backlight_.level() == 0)) {
    return true;   // the backlight fades at a big change of the screen (switched off in standby: once dark it stays at the end of its fade out)
  }
  if (profileFading_ || (profileScreen_ && (profileRolling_ || profileNamePending_))) {
    return true;   // the name of the profile screen is awaited or fades in, its number rolls
  }
  if (blinkPhase_ == BLINK_FADE_OUT || blinkPhase_ == BLINK_FADE_IN) {
    return true;   // the blinking row of the settings mode fades
  }
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      return true;
    }
  }
  return volumeRoll_.busy() || durationRoll_.busy();
}

// The rows in a fade show what they show now (the final look), as it is
void ScreenController::finishFades() {
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      fade_[row].active = false;
      drawLook((Row)row, lookOf((Row)row, editor_.active()), 255);
      if (row == ROW_TEMPERATURE) {
        temperatureErrorShown_ = false;
      }
    }
  }
}

// Draws the next frame of each fade in progress, when it is due; at the end of a fade the row is drawn as it is.
void ScreenController::stepFades(uint32_t now) {
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    Fade &fade = fade_[row];
    if (!fade.active) {
      continue;
    }
    if (!fade.started) {
      fade.started = true;
      fade.start = now;
      fade.nextFrame = now + FADE_FRAME_MS;
      continue;
    }
    const uint32_t elapsed = now - fade.start;
    if (elapsed >= FADE_OUT_MS + FADE_IN_MS) {
      fade.active = false;
      // The row as it is, whole, at full brightness. Drawn over the last frame, without erasing, when it is the look of that frame (an erase
      // followed by the drawing would blink at the very end of the fade); erased first when something changed meanwhile.
      if (lookOf((Row)row, editor_.active()) == fade.to) {
        repaintField(row);
      } else {
        forgetField(row);
      }
      dirty_ |= dirtyOf((Row)row);
      if (row == ROW_TEMPERATURE) {
        temperatureErrorShown_ = false;
      }
      continue;
    }
    if ((int32_t)(now - fade.nextFrame) < 0) {
      continue;
    }
    fade.nextFrame = now + FADE_FRAME_MS;

    // The out phase ends on its dark frame, even if that one is due at FADE_OUT_MS or just after
    const bool dimming = elapsed < FADE_OUT_MS || (FADE_OUT_MS > 0 && fade.dimming && fade.level != 0);
    uint8_t level;
    if (dimming) {
      // the old row goes dark linearly, and is dark (0) for the last frame of its phase
      level = elapsed >= FADE_OUT_MS ? 0 : (uint8_t)(255 - 255 * elapsed / (FADE_OUT_MS ? FADE_OUT_MS : 1));
    } else {
      // the new row comes up, ease-out: fast first, slow at the end
      const uint32_t remaining = 255 - (elapsed - FADE_OUT_MS) * 255 / FADE_IN_MS;
      const uint32_t eased = 255 - remaining * remaining * remaining / (255 * 255);   // 0 to 255
      const uint32_t start = 255 * FADE_IN_START_PERCENT / 100;
      level = (uint8_t)(start + eased * (255 - start) / 255);
    }
    // The look that comes in shows the number as it is now (the countdown of a phase goes on while its tag fades in). A new number has
    // another width: that frame is drawn whole, erased first, like the first one of a phase.
    bool numberChanged = false;
    if (!dimming) {
      const RowLook now = lookOf((Row)row, editor_.active());
      if (now.sameShape(fade.to) && now.value != fade.to.value) {
        fade.to = now;
        numberChanged = true;
      }
    }
    const int16_t step = (int16_t)level - (int16_t)fade.level;
    if (dimming == fade.dimming && step < 8 && step > -8 && level != 0 && !numberChanged) {
      continue;   // hardly different from the last frame: nothing is drawn
    }
    // The first frame of a phase is drawn whole, erased first: in the first one of the fade the screen may not show the old look yet (a value
    // that was set just before is still waiting to be drawn), and the first of the fade in replaces the (dark) old look by a new one. The next
    // frames of a phase are drawn over the last one.
    const bool newPhase = (dimming != fade.dimming) || !fade.drawn || numberChanged;
    fade.drawn = true;
    fade.dimming = dimming;
    fade.level = level;
    drawLook((Row)row, dimming ? fade.from : fade.to, level, newPhase);
  }
}

// ------------------------------------------------------------
// The blinking of the row being set in the settings mode

void ScreenController::setSettingsBlink(bool on) {
  if (on == settingsBlink_) {
    return;
  }
  showSettingsRow();
  settingsBlink_ = on;
  settingsBlinkAt_ = lastNow_;
}

// The settings mode as a whole (navigation or edit): "Time" shows its duration large in it (see timeBeingSet()). Leaving it stops the blinking.
void ScreenController::setSettingsMode(bool on) {
  if (on == settingsMode_) {
    return;
  }
  if (!on) {
    setSettingsBlink(false);
  }
  showSettingsRow();
  const RowLook volumeBefore = lookOf(ROW_VOLUME, editor_.active());
  const RowLook durationBefore = lookOf(ROW_DURATION, editor_.active());
  settingsMode_ = on;
  // "Time": the digits of the two rows change size with the mode (see timeBeingSet())
  resizeRow(ROW_VOLUME, volumeBefore);
  resizeRow(ROW_DURATION, durationBefore);
}

void ScreenController::resizeRow(Row row, const RowLook &before) {
  if (lookOf(row, editor_.active()).sameShape(before)) {
    return;
  }
  if (!canAnimate() || !fadeRow(row, before, false)) {
    dirty_ |= dirtyOf(row);
  }
}

// At once, whatever the phase (a turn, another parameter, the end of the mode): the row is drawn whole again
void ScreenController::showSettingsRow() {
  settingsBlinkAt_ = lastNow_;
  if (blinkPhase_ == BLINK_SHOWN) {
    return;
  }
  blinkPhase_ = BLINK_SHOWN;
  forgetField(settingsRow_);
  dirty_ |= dirtyOf((Row)settingsRow_);
  if (settingsRow_ == ROW_TEMPERATURE) {
    dirty_ |= DIRTY_HEATER;
    temperatureErrorShown_ = false;
  }
}

// Shown, fade out, hidden, fade in. The frames of a fade are drawn over the last one, without erasing (no blank moment).
void ScreenController::stepSettingsBlink(uint32_t now) {
  if (!settingsBlink_ || steamScreen() || !canDraw()) {
    return;
  }
  const Row row = rowOf(editor_.active());
  if (fade_[row].active) {
    settingsBlinkAt_ = now;   // the row fades in after a change of parameter: the time shown starts after it
    return;
  }
  const uint32_t elapsed = now - settingsBlinkAt_;

  switch (blinkPhase_) {
    case BLINK_SHOWN:
      if (elapsed >= SETTINGS_BLINK_ON_MS) {
        render(now);   // what the row still had to draw is drawn first (nothing is left waiting for the hidden row)
        blinkPhase_ = BLINK_FADE_OUT;
        settingsRow_ = (uint8_t)row;
        settingsBlinkAt_ = now;
        blinkLevel_ = 255;
        blinkFrameAt_ = now + FADE_FRAME_MS;
      }
      break;

    case BLINK_FADE_OUT:
      if (elapsed >= SETTINGS_BLINK_FADE_MS) {
        drawLook(row, lookOf(row, editor_.active()), 0, SETTINGS_BLINK_FADE_MS == 0);   // at brightness 0: the row is gone
        blinkPhase_ = BLINK_HIDDEN;
        blinkLevel_ = 0;
        settingsBlinkAt_ = now;
      } else {
        stepBlinkFrame(now, (uint8_t)(255 - 255 * elapsed / (SETTINGS_BLINK_FADE_MS ? SETTINGS_BLINK_FADE_MS : 1)));
      }
      break;

    case BLINK_HIDDEN:
      if (elapsed >= SETTINGS_BLINK_OFF_MS) {
        blinkPhase_ = BLINK_FADE_IN;
        settingsBlinkAt_ = now;
        blinkFrameAt_ = now + FADE_FRAME_MS;
      }
      break;

    case BLINK_FADE_IN:
      if (elapsed >= SETTINGS_BLINK_FADE_MS) {
        if (SETTINGS_BLINK_FADE_MS == 0) {
          showSettingsRow();
        } else {
          blinkPhase_ = BLINK_SHOWN;
          drawLook(row, lookOf(row, editor_.active()), 255, false);   // over the last frame
          if (row == ROW_TEMPERATURE) {
            dirty_ |= DIRTY_HEATER;   // its zone was drawn over
            temperatureErrorShown_ = false;
          }
        }
        settingsBlinkAt_ = now;
      } else {
        stepBlinkFrame(now, (uint8_t)(255 * elapsed / (SETTINGS_BLINK_FADE_MS ? SETTINGS_BLINK_FADE_MS : 1)));
      }
      break;
  }
}

// A frame of a fade of the blinking, at most every FADE_FRAME_MS
void ScreenController::stepBlinkFrame(uint32_t now, uint8_t level) {
  if ((int32_t)(now - blinkFrameAt_) < 0) {
    return;
  }
  blinkFrameAt_ = now + FADE_FRAME_MS;
  const int16_t step = (int16_t)level - (int16_t)blinkLevel_;
  if (step < 8 && step > -8) {
    return;
  }
  blinkLevel_ = level;
  drawLook((Row)settingsRow_, lookOf((Row)settingsRow_, editor_.active()), level, false);
}
