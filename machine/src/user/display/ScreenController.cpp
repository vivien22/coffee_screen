// ScreenController.cpp: dirty flags and the redraw rules (what is drawn, when).

#include "ScreenController.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"   // the short names of the profiles
#include "Display.h"

// Starts the screen with the settings of the editor (begun by the machine: the volume is selected) and every field is drawn.
void ScreenController::begin(const DraftView &draft) {
  draft_ = &draft;
  profile_.begin(draft);
  shown_ = draft.active();
  setVolume(draft_->readyVolume());
  durationShown_ = draft_->readyDuration();
  temperatureShown_ = 0.0;
  temperatureErrorShown_ = false;   // the screen is filled again by beginDisplay()
  dirty_ = DIRTY_ALL_VALUES;

  beginDisplay();
  beginWelcome();                // the welcome picture is shown (the backlight goes on)
  backlight_.reset(255);   // beginDisplay() switched it off, beginWelcome() on
  welcomeStartedAt_ = millis();
}

// The end of the welcome picture: waits for what is left of WELCOME_MS (the caller has started the sensors
// meanwhile), then the picture is cleared in the dark and the fixed part of the real screen is drawn: the icons and the
// letter of the mode. The values are drawn by the next update() and the backlight comes on with show().
void ScreenController::finishWelcome() {
  const uint32_t shownFor = millis() - welcomeStartedAt_;
  if (shownFor < WELCOME_MS) {
    delay(WELCOME_MS - shownFor);
  }
  endWelcome();
  backlight_.reset(0);   // endWelcome() switched it off
  drawFixedParts();
}

// What the values leave alone on the main screen
void ScreenController::drawFixedParts() {
  drawIcons();
  drawDropNow();
  drawTopName(profileAt((uint8_t)settings().profile).shortName);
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
  if (standbyShown_) {
    return false;
  }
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
  if (standbyShown_) {
    showStandbyPicture();
    return;
  }
  clearScreen();
  if (profileScreen_) {
    profile_.draw();
    return;
  }
  redrawScreen();
}

// The standby: the picture replaces the screen. What changes meanwhile (the temperature...) only marks the fields
// dirty: leaveStandby() draws them all again.
void ScreenController::enterStandby() {
  dropProfileScreen();   // (the picture replaces it)
  standbyShown_ = true;
  changeScreen();   // the picture replaces what was fading
}

// The end of the standby: the picture goes dark, then the icons, the drop (as it is: the no-water error
// may be blinking) and every field are drawn again in the dark, and the screen is lit: it comes back complete, as at start-up.
void ScreenController::leaveStandby() {
  screenOff_ = false;
  standbyShown_ = false;
  changeScreen();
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

// The screen in full: the icons, the drop (as it is: the no-water error may be blinking) and every field, or the steaming
// temperature alone.
void ScreenController::redrawScreen() {
  if (steamScreen()) {
    drawSteamIcon();   // the thermometer stays
    drawSteamTag(cooldown_);
  } else {
    drawFixedParts();
  }
  if (compact_ && !steamScreen()) {
    drawCompactIcons(true);   // over the big thermometer just drawn
  }
  dirty_ = steamScreen() ? (DIRTY_TEMPERATURE | DIRTY_HEATER) : (DIRTY_ALL_VALUES | DIRTY_HEATER);
  dirty_ |= DIRTY_PRESSURE;
  ring_.redrawn();                  // the ring is drawn again as it is wanted (the screen was cleared, or the ring is not on it)
  graph_.leavePlace();              // gone with the rest of the screen, drawn again below if it is still wanted
  temperatureErrorShown_ = false;   // ERR is gone with the rest of the screen
  temperatureKey_ = -1;             // the live temperature is drawn again at once
  volumeRoll_ = DigitRoll();             // the fields are drawn as they are: no roll goes on
  durationRoll_ = DigitRoll();
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    fade_[row] = Fade();            // nor fade
  }
  updateGraph();
  render(lastNow_);
  if (!steamScreen()) {
    stepRing(255);
  }
}

// Steaming mode: the screen is cleared, the temperature alone is drawn. The encoder sets the steaming temperature.
void ScreenController::enterSteaming() {
  dropProfileScreen();   // (the steaming screen replaces it)
  graph_.clear();        // the result is over
  navPending_ = false;   // a navigation of the settings mode that was settling: the steaming setpoint is what the encoder sets now
  steaming_ = true;
  cooldown_ = false;   // entered again during the cooldown
  steamSetpointShown_ = false;
  shown_ = PARAMETER_TEMPERATURE;   // (selected in the editor by the caller)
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

// Back to the brewing: the volume (selected in the editor by the caller) is drawn large, the real screen is drawn again in full.
void ScreenController::showBrewing() {
  cooldown_ = false;
  activate(draft_->active());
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
  if (standbyShown_) {
    return;   // the picture of the standby is on the screen: nothing is drawn over it
  }

  if (profileScreen_) {   // the profile screen: its numbers scroll, then the name comes; long enough after the last one the usual screen comes back
    if (profile_.over(now)) {
      leaveProfileScreen();
    } else {
      profile_.step(now);
    }
    return;
  }

  if (steamScreen()) {   // the temperature alone: no tag, no drop
    if (steamSetpointShown_ && (int32_t)(now - steamSetpointUntil_) >= 0) {
      const RowLook before = lookOf(ROW_TEMPERATURE, shown_);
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

  // The whole ring erased or drawn again is long (30 ms), and so are the rows and the graph: they wait for the next pass. The graph never
  // shares the screen with an arc that has ended (asked by the user 2026-12-23).
  if (ring_.changesAtOnce(settingsMode_)) {
    stepRing(ARC_SEGMENTS_PER_UPDATE);
    return;
  }

  // Blinking tag: shown and hidden alternately, FLUSH_BLINK_MS each (not while the tag fades in: the blinking waits)
  if (tagBlink_.update(now, fade_[ROW_DURATION].active)) {
    dirty_ |= DIRTY_TAG;
  }

  // Blinking drop icon (no-water error): hidden at once, then toggled every DROP_BLINK_MS
  if (dropBlink_.update(now)) {
    drawDropNow();
  }

  if (navPending_ && (uint32_t)(now - navAt_) >= NAVIGATION_SETTLE_MS) {
    settleNavigation();   // the turning paused: the parameter reached is drawn
  }
  updateGraph();   // before the rows: what they draw finds its place
  const bool fadeDrawn = stepFades(now);
  stepSettingsBlink(now);
  render(now);
  stepRolls(now);
  if (!fadeDrawn) {   // (a frame of a row and a frame of the ring: not in the same pass)
    stepRing(ARC_SEGMENTS_PER_UPDATE);
  }
}

void ScreenController::stepRing(uint8_t most) {
  const uint32_t start = micros();
  ring_.step(most, settingsMode_);
  ringMicros_ += micros() - start;
}

uint32_t ScreenController::takeRingMicros() {
  const uint32_t taken = ringMicros_;
  ringMicros_ = 0;
  return taken;
}

// The arc of an AUTO extraction (see ProgressRing::showWaterSent())
void ScreenController::showWaterSent(float netMl, float waitSeconds, float waitTotalSeconds, float lossMl) {
  ring_.showWaterSent(*draft_, netMl, waitSeconds, waitTotalSeconds, lossMl);
}

// The hold of the encoder (settings mode, nothing running): the ring fills with the time held. It uses the ring of the extraction, which is
// empty when nothing runs.
void ScreenController::showHoldArc(float done) {
  ring_.showHold(done);
}

void ScreenController::clearHoldArc() {
  ring_.clearHold();
}

void ScreenController::startFlushArc() {
  ring_.clear();
}

void ScreenController::showArcProgress(float done) {
  ring_.showProgress(done);
}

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

// The drop as it is now: hidden half of the time while it blinks, with the level of the tank in it when it is known
void ScreenController::drawDropNow() {
  drawDrop(dropBlink_.visible(), dropInside_, dropValue_);
}

// Only the state changes on a screen without the drop: redrawScreen() draws it when it comes back
void ScreenController::showWaterLevel(int8_t percent) {
  DropInside inside = DROP_EMPTY;
  uint8_t value = 0;
  if (percent >= 0 && settings().waterLook == WATER_LOOK_FILL) {
    inside = DROP_WATER;
    value = dropWaterRows((uint8_t)percent);
  } else if (percent >= 0) {
    inside = DROP_NUMBER;
    value = (uint8_t)percent;
  }
  if (inside == dropInside_ && value == dropValue_) {
    return;
  }
  dropInside_ = inside;
  dropValue_ = value;
  if (dropBlink_.visible() && canDraw() && !steamScreen()) {
    drawDropNow();
  }
}

// The drop blinks while there is no water (an error, or the tank at 0 %), and stays on again after.
void ScreenController::showNoWater(bool none) {
  if (none) {
    dropBlink_.start();
  } else if (dropBlink_.stop() && canDraw() && !steamScreen()) {   // (the level can come back in the steaming mode)
    drawDropNow();
  }
}

// ------------------------------------------------------------
// User actions

void ScreenController::settingsReplaced() {
  temperatureKey_ = -1;   // the offset may have changed: the temperature is displayed again at once
  showReady();
}

// The selection of the editor moved (navigation of the settings mode, see ParameterPanel::moveSelection())
void ScreenController::selectionMoved() {
  if (FADE_OUT_MS + FADE_IN_MS == 0 || NAVIGATION_SETTLE_MS == 0 || steamScreen()) {
    activate(draft_->active(), true);
    return;
  }
  navPending_ = true;   // the screen keeps showing shown_ until the turning pauses
  navAt_ = lastNow_;
}

// The screen goes from the parameter it shows to the one selected: ONE change, whatever the parameters passed on the way
void ScreenController::settleNavigation() {
  if (!navPending_) {
    return;
  }
  navPending_ = false;
  if (draft_->active() != shown_) {   // (else turned all the way round: nothing changed)
    activate(draft_->active(), true);
    for (Fade &fade : fade_) {
      fade.comesAtOnce = true;   // (those of this change: activate() ended the others)
    }
  }
}

// Selects a parameter and sets what its field shows: the setpoint while the temperature is edited, the target
// volume when the volume is selected, the live temperature again when the temperature is left.
void ScreenController::activate(ActiveParameter next, bool animate, bool modeChange) {
  settleNavigation();   // a selection that is only known, not drawn yet, is drawn first: the rows below start from what is on the screen
  // What the rows show now. A row that was fading shows its final look at once: the next change starts from it.
  RowLook before[ROW_COUNT];
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    before[row] = lookOf((Row)row, shown_);
  }
  finishFades();
  showSettingsRow();   // the blinking starts again on the new parameter, shown first

  const ActiveParameter previous = shown_;
  shown_ = next;

  if (previous == PARAMETER_TEMPERATURE) {
    temperatureShown_ = liveTemperature_;
    temperatureKey_ = -1;               // the live temperature is displayed again at once
  }
  if (shown_ == PARAMETER_TEMPERATURE) {
    temperatureShown_ = settings().temperature;   // the setpoint is shown while it is edited
  }
  if (shown_ == PARAMETER_VOLUME) {
    setVolume(draft_->readyVolume());                    // the target volume, not the last extraction
    if (draft_->timed()) {
      durationShown_ = draft_->readyDuration();          // "Time": its target is the duration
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
    const RowLook after = lookOf((Row)row, shown_);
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

// Before a turn sets the selected parameter (whether its value changes or not)
void ScreenController::prepareAdjust() {
  finishFades();   // a value is set on a row that shows its final look
  showSettingsRow();   // the value being set is seen while it is set
}

// The value of the parameter adjusted changed in the editor (kept between its limits, ParameterEditor::adjust()): its field shows
// the new value at once.
void ScreenController::parameterAdjusted(ActiveParameter active) {
  const RowLook before = lookOf(ROW_TEMPERATURE, active);   // (the temperature row: from what the screen shows, not the editor)

  if (active == PARAMETER_VOLUME && draft_->timed()) {
    durationShown_ = settings().timeSeconds;
  } else if (active == PARAMETER_VOLUME) {
    setVolume(settings().volume);
  } else if (active == PARAMETER_TEMPERATURE) {
    temperatureShown_ = draft_->temperatureSetting(steaming_);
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
}

int16_t ScreenController::profileTurn(int16_t delta) {
  if (!profile_.turned(delta)) {
    return NO_PROFILE;
  }
  if (!profileScreen_) {
    // The first turn opens the screen on the profile in use, without changing it (asked by the user 2026-12-07): the whole screen goes
    // dark, the profile screen is drawn in the dark (drawNewScreen) and lit
    profileScreen_ = true;
    profile_.open();
    changeScreen(true);
    return NO_PROFILE;
  }
  return profile_.chosenBy(delta);
}

// The profile of the editor was changed by a turn (profileTurn())
void ScreenController::profileChosen() {
  setVolume(draft_->readyVolume());           // the targets of this profile, for the usual screen that comes back
  durationShown_ = draft_->readyDuration();

  // While the screen goes dark, the one drawn in the dark will have the dots of the profile of the settings
  profile_.chosen(backlight_.phase() != BacklightFade::OUT);
}

// The profile screen is replaced by another one (standby, steaming, or leaveProfileScreen()): nothing of it is awaited any more
void ScreenController::dropProfileScreen() {
  profileScreen_ = false;
  profile_.drop();
}

void ScreenController::leaveProfileScreen() {
  if (!profileScreen_) {
    return;
  }
  dropProfileScreen();
  setTextBrightness(255);
  changeScreen(true);   // the usual screen, drawn in the dark (every field: what changed meanwhile too)
}

// The volume and the temperature are drawn whole; a setting shown with its tag (pre-infusion, limit, CAL, wait, flush) only has its number
// drawn again.
uint8_t ScreenController::dirtyOfSetting(ActiveParameter parameter) const {
  switch (parameter) {
    case PARAMETER_VOLUME:           return draft_->timed() ? DIRTY_DURATION : DIRTY_VOLUME;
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
  if (steamScreen() ? steamSetpointShown_ : shown_ == PARAMETER_TEMPERATURE) {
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
  setVolume(0, true);
  durationShown_ = 0;
  volumeTagShown_ = PHASE_TAG_NONE;
  durationTagShown_ = PHASE_TAG_NONE;
  tagBlink_.stop();
  dirty_ |= DIRTY_VOLUME | DIRTY_DURATION;
  if (!keepArc) {
    ring_.clear();   // the ring of the last extraction (if it is still there) goes, the new one starts empty
  }
}

// Nothing is going on: the fields show the target volume (0 in MANUAL) and 0 s.
void ScreenController::showReady() {
  showPressureGraph(PressureCurve(), 0);   // the result is over: the temperature row fades in with the others
  ring_.clear();                  // nothing is going on: no ring
  // The target volume, not the last extraction. The unit, the weight and the battery stay as they are.
  fadeToValues(draft_->readyVolume(), false, draft_->readyDuration(), volumeInGrams_, weightTenths_, battery_);
}

void ScreenController::showPastCoffee(uint16_t volumeTenths, uint16_t durationSeconds, bool grams, uint8_t number, const char *profile) {
  graph_.showPastCoffee(number, profile);
  finishFades();   // from one coffee to the next: a row that was fading shows its final look, the next fade starts from it
  fadeToValues((int16_t)volumeTenths, true, (int16_t)durationSeconds, grams, NO_WEIGHT, NO_BATTERY);
}

// The volume and the duration of something that does not run, no tag
void ScreenController::fadeToValues(int16_t volume, bool inTenths, int16_t duration, bool grams, int16_t weightTenths, int8_t battery) {
  // The rows that change (their tag, or their number: "27 s" -> "0 s") fade, as at a change of parameter. A row that is in a fade already
  // (a change of mode) goes on with it.
  const bool animate = canAnimate();
  RowLook before[2] = {lookOf(ROW_VOLUME, shown_), lookOf(ROW_DURATION, shown_)};
  if (tagBlink_.blinking() && !tagBlink_.visible() && blinkingTag(before[1].tag)) {
    before[1].tag = PHASE_TAG_NONE;   // the tag is hidden by its blinking: nothing of it to fade out
  }

  setVolume(volume, inTenths);
  durationShown_ = duration;
  volumeInGrams_ = grams;
  weightTenths_ = weightTenths;
  battery_ = battery;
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
void ScreenController::showExtractionProgress(uint16_t volumeTenths, uint16_t durationSeconds) {
  showExtractionValues(volumeTenths, PHASE_TAG_NONE, durationSeconds, PHASE_TAG_NONE);
}

// Pre-infusion: the millilitres left to send, tag "PRE".
void ScreenController::showPreinfusion(uint16_t mlLeft, uint16_t durationSeconds) {
  showExtractionValues(mlLeft, PHASE_TAG_PREINFUSION, durationSeconds, PHASE_TAG_NONE, false);
}

// Pre-infusion wait: the seconds left, tag "WAIT".
void ScreenController::showPreinfusionWait(uint16_t volumeTenths, uint16_t secondsLeft) {
  showExtractionValues(volumeTenths, PHASE_TAG_NONE, secondsLeft, PHASE_TAG_PREINFUSION_WAIT);
}

// Flush: the tag "FLUSH" is fixed while waiting for the push, and blinks while flushing.
void ScreenController::showFlush(uint16_t volume, uint16_t secondsLeft, bool flushing, bool inTenths) {
  showExtractionValues(volume, PHASE_TAG_NONE, secondsLeft, PHASE_TAG_FLUSH, inTenths);

  // The tag blinks while flushing; it is shown again (and stops blinking) otherwise
  if (flushing) {
    tagBlink_.start();
  } else if (tagBlink_.stop()) {
    dirty_ |= DIRTY_TAG;
  }
}

// Warm up of the cup: the water and the time, the tag "WARM" blinking.
void ScreenController::showWarm(uint16_t volumeTenths, uint16_t seconds) {
  showExtractionValues(volumeTenths, PHASE_TAG_NONE, seconds, PHASE_TAG_WARM);
  tagBlink_.start();
}

// A whole field is redrawn when its tag changes; when only the number changes (countdown,
// elapsed time, volume), the tag is left alone.
// A tag that appears or disappears (PRE, WAIT, FLUSH) fades like a change of parameter (the look of the row changes).
void ScreenController::showExtractionValues(uint16_t volumeValue, PhaseTag volumeTag, uint16_t durationValue, PhaseTag durationTag, bool inTenths) {
  const bool animate = (volumeTag != volumeTagShown_ || durationTag != durationTagShown_) && canAnimate();
  RowLook before[2];
  if (animate) {
    before[0] = lookOf(ROW_VOLUME, shown_);
    before[1] = lookOf(ROW_DURATION, shown_);
    if (tagBlink_.blinking() && !tagBlink_.visible() && blinkingTag(before[1].tag)) {
      before[1].tag = PHASE_TAG_NONE;   // the tag is hidden by its blinking: nothing of it to fade out
    }
    finishFades();   // a row that was fading shows its final look: the next change starts from it
  }

  if (volumeTag != volumeTagShown_) {
    setVolume((int16_t)volumeValue, inTenths);
    volumeTagShown_ = volumeTag;
    if (!(animate && fadeRow(ROW_VOLUME, before[0], false))) {
      dirty_ |= DIRTY_VOLUME;
    }
  } else if ((int16_t)volumeValue != volumeShown_ || inTenths != volumeInTenths_) {
    volumeRoll_.request(volumeShown_);                // (a roll in progress ends at once, then the new one starts)
    setVolume((int16_t)volumeValue, inTenths);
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
      drawCompactTemperature(temperatureShown_, temperatureError_ && shown_ != PARAMETER_TEMPERATURE);
    }
    if (dirty & (DIRTY_HEATER | DIRTY_TEMPERATURE)) {
      drawCompactHeaterIndicator(heaterShown_);
    }
    dirty &= ~(DIRTY_TEMPERATURE | DIRTY_HEATER);
  }

  // The graph has the place of the temperature row, of its icon and of the dot (see updateGraph()). While the row fades out before it, the
  // dot is still the one of the heater.
  if (graphShown(shown_)) {
    dirty &= ~DIRTY_TEMPERATURE;
  }
  if (graph_.holdsPlace()) {
    dirty &= ~DIRTY_HEATER;
  }

  if ((dirty & DIRTY_TEMPERATURE) && temperatureError_ && shown_ != PARAMETER_TEMPERATURE) {
    // "ERR" erases its zone before it is drawn: it is drawn again only if something else was drawn there since,
    // not each time the field is marked dirty without a change (a change to the next parameter)
    if (!temperatureErrorShown_) {
      drawTemperatureError();
      temperatureErrorShown_ = true;
    }
  } else if (dirty & DIRTY_TEMPERATURE) {
    drawTemperature(temperatureShown_, shown_ == PARAMETER_TEMPERATURE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL);
    temperatureErrorShown_ = false;
  }
  if (dirty & (DIRTY_VOLUME | DIRTY_VOLUME_NUMBER)) {
    // The tag is redrawn only if the whole field is dirty (not when only the number changed).
    const bool redrawTag = (dirty & DIRTY_VOLUME) != 0;

    // While the pre-infusion volume (or the cup weight of the calibration) is selected, the field shows that
    // setting (large digits, with its tag).
    // Otherwise it shows the volume (or the countdown of the pre-infusion volume).
    if (shown_ == PARAMETER_PREINFUSION) {
      volumeRoll_ = DigitRoll();   // a setting is drawn as it is: its number does not roll
      drawPreinfusionSetting(settings().usedPreinfusion(), redrawTag);   // "Off", "Auto" or the volume
    } else if (shown_ == PARAMETER_WARM) {
      volumeRoll_ = DigitRoll();
      drawVolume(settings().warm, TEXT_SIZE_LARGE, PHASE_TAG_WARM, redrawTag);
    } else if (shown_ == PARAMETER_FLOW_LIMIT) {
      volumeRoll_ = DigitRoll();
      drawFlowLimit(settings().usedFlowLimit(), redrawTag);
    } else if (shown_ == PARAMETER_CALIBRATION) {
      volumeRoll_ = DigitRoll();
      drawVolume(draft_->calibrationValue(), TEXT_SIZE_LARGE, PHASE_TAG_CALIBRATION, redrawTag);   // the weight of the cup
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
    if (shown_ == PARAMETER_PREINFUSION_WAIT) {
      durationRoll_ = DigitRoll();
      drawDuration(settings().usedWait(), TEXT_SIZE_LARGE, PHASE_TAG_PREINFUSION_WAIT, redrawTag);
    } else if (shown_ == PARAMETER_FLUSH) {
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
  if ((dirty & DIRTY_TAG) && blinkingTag(durationTagShown_) && (rowOf(shown_) != ROW_DURATION || shown_ == PARAMETER_VOLUME)) {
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
    if (graphShown(shown_)) {
      graph_.takePlace();            // the end of an extraction: the graph is drawn over the small rows (updateGraph())
    } else {
      leaveGraph();
    }
    dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
  }
}

// ------------------------------------------------------------
// The graph of the result, in place of the temperature row

void ScreenController::showPressureGraph(const PressureCurve &curve, uint16_t total, bool awaited) {
  const RowLook before = lookOf(ROW_TEMPERATURE, shown_);
  graph_.show(curve, total, awaited);
  const RowLook after = lookOf(ROW_TEMPERATURE, shown_);
  if ((before.kind == LOOK_GRAPH) == (after.kind == LOOK_GRAPH)) {
    return;   // the row stays what it is (a graph with a new end is drawn by updateGraph())
  }

  // The row leaves with its fade and the graph follows it, or the graph goes at once and the row comes in with its fade
  if (!(canAnimate() && fadeRow(ROW_TEMPERATURE, before, false))) {
    dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
  }
}

// Called before the rows are drawn. The graph is drawn in one go (the pump is off), once per change.
void ScreenController::updateGraph() {
  if (!graphShown(shown_)) {
    if (graph_.holdsPlace() && !steamScreen() && !compact_) {
      restoreTemperatureRow();
    }
    return;
  }

  if (graph_.ready() && !fade_[ROW_TEMPERATURE].active) {   // (the row that fades out first is still on the screen)
    graph_.draw();
  }
}

// The place erased and the icons of the rows that come back, with the name of the profile in use when a past coffee had taken its place
void ScreenController::leaveGraph() {
  const bool nameHidden = graph_.pastLinesShown();
  graph_.leavePlace();
  drawCompactIcons(compact_);
  if (nameHidden) {
    drawTopName(profileAt((uint8_t)settings().profile).shortName, true);
  }
}

void ScreenController::restoreTemperatureRow() {
  leaveGraph();
  temperatureErrorShown_ = false;
  dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
}

// ------------------------------------------------------------
// Rolling digits

// The volume field as it shows the extraction (see render()), with the progress of a roll
void ScreenController::drawVolumeValue(int16_t value, bool redrawTag, uint8_t progress) {
  drawVolume(volumeField(value), shown_ == PARAMETER_VOLUME && !timeBeingSet(shown_) ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL, volumeTag(), redrawTag, progress);
}

void ScreenController::drawDurationValue(int16_t value, bool redrawTag, uint8_t progress) {
  drawDuration(value, durationSize(shown_), durationTagShown_, redrawTag, progress);
}

// "Time": the volume stays in large digits as with the other profiles; the duration takes them only while it is being set
bool ScreenController::timeBeingSet(ActiveParameter active) const {
  return settingsMode_ && draft_->timed() && active == PARAMETER_VOLUME;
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
    } else if (graphShown(active)) {
      look.kind = LOOK_GRAPH;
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
      look.kind = LOOK_CALIBRATION; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_CALIBRATION; look.value = draft_->calibrationValue();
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
  if (look.kind == LOOK_GRAPH) {
    return;   // drawn and erased by updateGraph(), in one go
  }
  if (row == ROW_TEMPERATURE && graph_.holdsPlace() && !steamScreen()) {
    restoreTemperatureRow();   // (a row finished at once by a gesture, before the next update())
  }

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
  const RowLook after = lookOf(row, shown_);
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
  if (profile_.fading() || (profileScreen_ && profile_.moving())) {
    return true;   // the name of the profile screen is awaited or fades in, its number rolls
  }
  if (blinkPhase_ == BLINK_FADE_OUT || blinkPhase_ == BLINK_FADE_IN) {
    return true;   // the blinking row of the settings mode fades
  }
  if (canDraw() && settingsMode_ && ring_.fading()) {
    return true;
  }
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      return true;
    }
  }
  if (canDraw() && graphShown(shown_) && graph_.pending()) {
    return true;   // the graph of the result is about to be drawn, in one long go: not in a pass that writes too
  }
  return volumeRoll_.busy() || durationRoll_.busy();
}

// The rows in a fade show what they show now (the final look), as it is
void ScreenController::finishFades() {
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      fade_[row].active = false;
      drawLook((Row)row, lookOf((Row)row, shown_), 255);
      if (row == ROW_TEMPERATURE) {
        temperatureErrorShown_ = false;
      }
    }
  }
}

// Draws the next frame of each fade in progress, when it is due; at the end of a fade the row is drawn as it is.
bool ScreenController::stepFades(uint32_t now) {
  bool drawn = false;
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
    if (fade.to.kind == LOOK_GRAPH && elapsed >= FADE_OUT_MS) {
      // The row has gone: the graph does not fade in, the next updateGraph() draws it. The row is marked all the same: it is what comes
      // if the graph is no longer to be shown (a probe fault during the fade)
      fade.active = false;
      forgetField(row);
      temperatureErrorShown_ = false;
      dirty_ |= DIRTY_TEMPERATURE;
      continue;
    }
    // A row that comes at once does it after the dark frame of the old one
    if (elapsed >= FADE_OUT_MS + (fade.comesAtOnce ? FADE_FRAME_MS : FADE_IN_MS)) {
      fade.active = false;
      // The row as it is, whole, at full brightness. Drawn over the last frame, without erasing, when it is the look of that frame (an erase
      // followed by the drawing would blink at the very end of the fade); erased first when something changed meanwhile.
      if (!fade.comesAtOnce && lookOf((Row)row, shown_) == fade.to) {
        repaintField(row);
      } else {
        forgetField(row);
      }
      dirty_ |= dirtyOf((Row)row);
      drawn = true;   // (by render(), in this pass)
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
      const RowLook now = lookOf((Row)row, shown_);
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
    drawn = true;
  }
  return drawn;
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
  const RowLook volumeBefore = lookOf(ROW_VOLUME, shown_);
  const RowLook durationBefore = lookOf(ROW_DURATION, shown_);
  settingsMode_ = on;
  // "Time": the digits of the two rows change size with the mode (see timeBeingSet())
  resizeRow(ROW_VOLUME, volumeBefore);
  resizeRow(ROW_DURATION, durationBefore);
}

void ScreenController::resizeRow(Row row, const RowLook &before) {
  if (lookOf(row, shown_).sameShape(before)) {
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
  const Row row = rowOf(shown_);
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
        drawLook(row, lookOf(row, shown_), 0, SETTINGS_BLINK_FADE_MS == 0);   // at brightness 0: the row is gone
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
          drawLook(row, lookOf(row, shown_), 255, false);   // over the last frame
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
  drawLook((Row)settingsRow_, lookOf((Row)settingsRow_, shown_), level, false);
}
