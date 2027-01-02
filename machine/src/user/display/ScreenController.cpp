// ScreenController.cpp: dirty flags and the redraw rules (what is drawn, when).

#include "ScreenController.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"   // the short names of the profiles
#include "Display.h"
#include "FadeCurve.h"

// Starts the screen with the settings of the editor (begun by the machine: the volume is selected) and every field is drawn.
void ScreenController::begin(const DraftView &draft, bool dark) {
  draft_ = &draft;
  profile_.begin(draft);
  shown_ = draft.active();
  setTarget();
  durationShown_ = draft_->readyDuration();
  temperatureShown_ = 0.0;
  dirty_ = DIRTY_ALL_VALUES;

  beginDisplay();
  if (dark) {
    backlight_.reset(0);
  } else {
    beginWelcome();          // the welcome picture is shown (the backlight goes on)
    backlight_.reset(255);   // beginDisplay() switched it off, beginWelcome() on
  }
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

// What the values leave alone on the main screen, over a cleared screen: from here on it has the layout of the moment
void ScreenController::drawFixedParts() {
  utilityLayoutShown_ = utilityLayout();
  topShown_ = utilityLayoutShown_ ? TOP_NOTHING : TOP_TEMPERATURE;   // its icons are here; what else is wanted comes over them (updateTop())
  drawIcons(utilityLayoutShown_);
  drawDropNow();
  drawTop(false);
}

// The profile chosen, or what the machine has to say in its place: "Clean" ended because its blind basket is not there (it stays until the next
// start or another profile: the user who comes back later still reads it), or cannot run without a pressure to trust; what "Descale" waits for. Of any
// profile: it needs the pressure and the transducer gives nothing, or the buttons are not read any more: it does not start.
void ScreenController::drawTop(bool erase) const {
  const bool alert = utilityAlert_ >= ANY_PRESSURE_LOST || (utilityAlert_ != UTILITY_READY && draft_->utility());
  static const char *const REASONS[] = {"", "No basket", "No sensor", "Open wand", "Low flow", "Fill tank", "Close wand", "Error", "No sensor", "No button"};   // in the order of UtilityAlert
  drawTopName(alert ? REASONS[utilityAlert_] : profileAt(settings().chosenProfile()).shortName, erase, alert);
}

void ScreenController::showUtilityAlert(UtilityAlert alert) {
  if (alert == utilityAlert_) {
    return;
  }
  utilityAlert_ = alert;
  if (canDraw() && !steamScreen() && !replacesName(topShown_)) {
    drawTop(true);
  }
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
// drawn while the old one is lit. The standby picture is not to be drawn over either. Nor the other layout of the main screen.
// The profile screen replaces the usual one: what changes meanwhile is drawn when it comes back (in full).
bool ScreenController::canDraw() const {
  const Page current = page();
  return (current == PAGE_STEAMING || current == PAGE_MAIN) && backlight_.phase() != BacklightFade::OUT && !layoutChanges();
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
  const Page wanted = page();
  if (wanted == PAGE_STANDBY) {
    showStandbyPicture();
    return;
  }
  clearScreen();
  if (wanted == PAGE_PROFILE) {
    profile_.draw();
  } else {
    redrawScreen();
  }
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
  const bool steam = page() == PAGE_STEAMING;
  if (steam) {
    drawSteamIcon();   // the thermometer stays
    topShown_ = TOP_TEMPERATURE;
  } else {
    drawFixedParts();
  }
  graph_.erased();
  wordShown_ = WORD_NONE;
  dirty_ = steam ? (DIRTY_TEMPERATURE | DIRTY_HEATER) : (DIRTY_ALL_VALUES | DIRTY_HEATER);
  dirty_ |= DIRTY_PRESSURE | DIRTY_WORD;
  ring_.redrawn();                  // the ring is drawn again as it is wanted (the screen was cleared, or the ring is not on it)
  temperatureKey_ = -1;             // the live temperature is drawn again at once
  volumeRoll_ = DigitRoll();             // the fields are drawn as they are: no roll goes on
  durationRoll_ = DigitRoll();
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    fade_[row] = Fade();            // nor fade
  }
  updateTop();
  if (topShown_ == TOP_LIVE && graph_.ready()) {
    graph_.draw(false);             // whole, in the dark with the rest: this pass is long anyway
  }
  render(lastNow_);
  if (!steam) {
    stepRing(255);
    frameWithArc();
  }
}

// The frame of the graph in live comes with the arc, empty or not, without waiting for the two samples that make its first curve
void ScreenController::frameWithArc() {
  if (topShown_ == TOP_LIVE && ring_.hasArc()) {
    graph_.drawFrame();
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

// Out of the steaming mode. cooldown: the boiler is cooled down first, the steaming screen stays (with the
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
  const Page current = page();
  if (current == PAGE_STANDBY) {
    return;   // the picture of the standby is on the screen: nothing is drawn over it
  }

  if (current == PAGE_PROFILE) {   // the profile screen: its numbers scroll, then the name comes; long enough after the last one the usual screen comes back
    if (profile_.over(now)) {
      leaveProfileScreen();
    } else {
      profile_.step(now);
    }
    return;
  }

  if (current == PAGE_STEAMING) {   // the temperature alone: no tag, no drop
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

  if (layoutChanges()) {   // a past coffee over a utility comes or goes: their rows are not at the same places
    changeScreen(true);
    return;
  }

  // The whole ring erased or drawn again is long (30 ms), and so are the rows and the graph: they wait for the next pass
  if (ring_.changesAtOnce(settingsMode_)) {
    stepRing(ARC_SEGMENTS_PER_UPDATE);
    return;
  }

  // Blinking tag: shown and hidden alternately, FLUSH_BLINK_MS each (not while the tag fades in: the blinking waits)
  if (tagBlink_.update(now, fade_[tagRow()].active)) {
    dirty_ |= DIRTY_TAG;
  }

  // Blinking drop icon (no-water error): hidden at once, then toggled every DROP_BLINK_MS
  if (dropBlink_.update(now)) {
    drawDropNow();
  }

  bool rowDrawn = liveTopDrawn_;   // by setLive(), before this update(): the whole ring of a coffee that starts waits for the next pass
  liveTopDrawn_ = false;
  if (navPending_ && (uint32_t)(now - navAt_) >= NAVIGATION_SETTLE_MS) {
    rowDrawn = true;
    settleNavigation();   // the turning paused: the parameter reached is drawn
  }
  const Top topBefore = topShown_;
  const bool graphDue = ring_.hasScale() && graph_.ready();
  updateTop();   // before the rows: what they draw finds its place
  if (topShown_ != topBefore || (graphDue && !graph_.ready())) {
    rowDrawn = true;   // (at a stop the whole graph of the result, 26 ms: a ring that still has steps to draw goes on in the next pass)
  }
  if (leftRowFirst_) {
    leftRowFirst_ = false;   // render() draws the row that is left: the fades wait for the next pass
    rowDrawn = true;
  } else {
    rowDrawn = stepFades(now) || rowDrawn;
  }
  if (ring_.leaving() && dirty_ != DIRTY_NONE) {
    rowDrawn = true;   // drawn by render(): the fade of the ring waits for the next pass
  }
  render(now);
  stepRolls(now);
  if (!rowDrawn) {   // (a row and a frame of the ring: not in the same pass)
    stepRing(ARC_SEGMENTS_PER_UPDATE);
    frameWithArc();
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

void ScreenController::showWaterSent(float netMl, float lossMl) {
  const float needed = settings().volume + (lossMl < 0.0f ? settings().loss : lossMl);
  if (!draft_->manualLike() && needed >= 1.0f) {
    ring_.fill(ProgressRing::BY_WATER, netMl, needed);
  }
}

void ScreenController::showEmptyArc() {
  if (!draft_->manualLike() && settings().volume + settings().loss >= 1.0f) {   // (as showWaterSent() at the start)
    ring_.showEmpty();
  }
}

void ScreenController::showCupWeight(uint16_t tenths) {
  if (!draft_->manualLike() && settings().volume > 0) {
    ring_.fill(ProgressRing::BY_WEIGHT, tenths, settings().volume * 10.0f);
  }
}

// The hold of the encoder (settings mode, nothing running): the ring fills with the time held. It uses the ring of the extraction, which is
// empty when nothing runs.
void ScreenController::showHoldArc(float done) {
  ring_.showHold(done);
}

void ScreenController::clearHoldArc() {
  ring_.clearHold();
}

void ScreenController::showArcProgress(float done) {
  ring_.showProgress(done);
}

void ScreenController::showStepProgress(float done) {
  ring_.showStep(done);
}

void ScreenController::showVolumeInGrams(bool grams) {
  if (grams == volumeInGrams_) {
    return;
  }
  volumeInGrams_ = grams;
  volumeChanged(DIRTY_VOLUME);   // another look of the field (drawVolume()): drawn whole, with its new unit
}

void ScreenController::showWeight(int16_t tenths) {
  if (tenths == weightTenths_) {
    return;
  }
  weightTenths_ = tenths;
  volumeChanged(DIRTY_VOLUME_NUMBER);   // the unit and the zone follow the look of the field (drawVolume())
}

void ScreenController::showScaleBattery(int8_t percent) {
  if (percent == battery_) {
    return;
  }
  battery_ = percent;
  volumeChanged(DIRTY_VOLUME);   // another look of the field, with its own unit
}

// The drop as it is now: hidden half of the time while it blinks, with the level of the tank in it when it is known
void ScreenController::drawDropNow() {
  drawDrop(dropBlink_.visible(), dropInside_, dropValue_, utilityLayoutShown_);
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
}

void ScreenController::profilesReplaced() {
  if (canDraw() && !steamScreen() && !replacesName(topShown_)) {
    drawTop(true);
  }
}

// The selection of the editor moved (navigation of the settings mode, see ParameterPanel::moveSelection())
void ScreenController::selectionMoved() {
  if (FADE_OUT_MS + FADE_IN_MS == 0 || NAVIGATION_SETTLE_MS == 0 || steamScreen()) {
    activate(draft_->active());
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
    const Row left = rowOf(shown_);
    dropFade(left);   // the parameter left goes at once, on the same row too: nothing of it to finish
    activate(draft_->active(), true);
    // The row reached only fades in: the eye follows it, the fade out of the look it replaces would only delay it
    for (Fade &fade : fade_) {
      fade.inOnly = true;
      fade.dimming = false;
    }
    // The row that is left is small again before the first frame of that fade (asked by the user 2026-12-24): it has the pass for itself, the
    // two rows in one would be a long pass too
    leftRowFirst_ = leftRowFirst_ || left != rowOf(shown_);
  }
}

// Selects a parameter and sets what its field shows: the setpoint while the temperature is edited, the target
// volume when the volume is selected, the live temperature again when the temperature is left.
void ScreenController::activate(ActiveParameter next, bool animate) {
  settleNavigation();   // a selection that is only known, not drawn yet, is drawn first: the rows below start from what is on the screen
  const bool fades = animate && FADE_OUT_MS + FADE_IN_MS > 0 && !steamScreen();

  // The row of the parameter that is left takes its new look at once, without a fade
  const Row leaving = rowOf(shown_);
  if (next != shown_ && (!fades || rowOf(next) != leaving)) {
    dropFade(leaving);
  }

  // What the rows show now. A row that was fading shows its final look at once: the next change starts from it.
  RowLook before[ROW_COUNT];
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    before[row] = lookOf((Row)row, shown_);
  }
  finishFades();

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
    setTarget();                                         // the target volume, not the last extraction
    if (draft_->timed()) {
      durationShown_ = draft_->readyDuration();          // "Time": its target is the duration
    }
  }

  // The rows that do not change are not touched. The others are drawn again at once, or fade if their look changes (animate)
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
    // The row of the parameter that was selected goes back to its normal size at once: the eye follows the new parameter
    const bool left = row == rowOf(previous) && row != rowOf(next);
    if (!fades || left || !fadeRow((Row)row, before[row], false)) {
      dirty_ |= dirtyOf((Row)row);
    }
  }
}

// Before a turn sets the selected parameter (whether its value changes or not)
void ScreenController::prepareAdjust() {
  finishFades();   // a value is set on a row that shows its final look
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

void ScreenController::profileReset() {
  setTarget();
  durationShown_ = draft_->readyDuration();
  if (shown_ == PARAMETER_TEMPERATURE) {
    temperatureShown_ = settings().temperature;
  }
  dirty_ |= DIRTY_ALL_VALUES;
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
  setTarget();                                // the targets of this profile, for the usual screen that comes back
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
    case PARAMETER_PRESSURE:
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

// What the volume field shows when nothing is going on: the target volume (0 without one), or the steps of a utility, none done
void ScreenController::setTarget() {
  stepCount_ = draft_->readySteps();
  if (stepCount_ > 0) {
    setVolume(0);
    volumeTagShown_ = PHASE_TAG_STEPS;
    return;
  }
  setVolume(draft_->readyVolume());
  if (stepsShown()) {
    volumeTagShown_ = PHASE_TAG_NONE;
  }
}

// An extraction starts: volume and duration start again at 0, without tag. A utility starts from its steps, none done: the first one comes in
// from what is on the screen.
void ScreenController::showExtractionStarted(bool keepArc) {
  leaveProfileScreen();   // (the usual screen comes back with the fast fade, the values of the extraction on it)
  setVolume(0, true);
  durationShown_ = 0;
  volumeTagShown_ = PHASE_TAG_NONE;
  if (draft_->utility()) {
    setTarget();
  }
  durationTagShown_ = PHASE_TAG_NONE;
  tagBlink_.stop();
  dirty_ |= DIRTY_VOLUME | DIRTY_DURATION;
  if (!keepArc) {
    ring_.clear();   // the ring of the last extraction (if it is still there) goes, the new one starts empty
  }
}

void ScreenController::showFlushStarted(bool overResult) {
  ring_.clear();
  if (!overResult && !utilityLayout()) {   // (the steps of a utility fade out when showFlush() gives the water)
    // The number, its unit and the zone of it change: the field is drawn whole, not rolled from the target ("40" would roll as 4.0)
    setVolume(0, true);
    dirty_ |= DIRTY_VOLUME;
  }
}

// Nothing is going on: the fields show the target volume (0 in MANUAL) and 0 s.
void ScreenController::showReady(bool grams, int16_t weightTenths, int8_t battery) {
  showPressureGraph(PressureCurve());   // the result is over: the temperature row fades in with the others
  ring_.clear();                  // nothing is going on: no ring
  // The target volume, not the last extraction
  fadeToValues(TARGET, draft_->readyDuration(), grams, weightTenths, battery, Verdict(), PHASE_TAG_NONE);
}

void ScreenController::showPastCoffee(uint16_t volumeTenths, uint16_t durationSeconds, bool grams, uint8_t number, const char *profile, const Verdict &verdict,
                                      bool endedOnTime) {
  graph_.showPastCoffee(number, profile);
  finishFades();   // from one coffee to the next: a row that was fading shows its final look, the next fade starts from it
  fadeToValues((int16_t)volumeTenths, (int16_t)durationSeconds, grams, NO_WEIGHT, NO_BATTERY, verdict,
               endedOnTime ? PHASE_TAG_TIME : PHASE_TAG_NONE);
}

// What the word says and where: the pressure that was missing comes before the flow, but for a fast coffee, which it goes with
static ScaleWord wordOf(const Verdict &verdict) {
  switch (verdict.speed) {
    case Verdict::SLOW:   return verdict.lowPressure ? WORD_SLOW_LOW_PRESSURE : WORD_SLOW;
    case Verdict::NORMAL: return verdict.lowPressure ? WORD_LOW_PRESSURE : WORD_NORMAL;
    case Verdict::FAST:   return WORD_FAST;
    default:              return WORD_NONE;
  }
}

// "Fast" has the place of the tag "TIME", which stays: the scale on the ring still says fast. No built-in profile gives both (its last phase would
// be over in less than a minute), one loaded on the ESP32 can.
ScaleWord ScreenController::wordNow() const {
  const ScaleWord word = wordOf(verdict_);
  return word == WORD_FAST && durationTagShown_ == PHASE_TAG_TIME ? WORD_NONE : word;
}

void ScreenController::setVerdict(const Verdict &verdict) {
  verdict_ = verdict;
  ring_.showScale(verdict);
}

void ScreenController::showVerdict(const Verdict &verdict, bool animate) {
  if (verdict == verdict_) {
    return;
  }
  const RowLook before = lookOf(ROW_WORD, shown_);
  setVerdict(verdict);
  fade_[ROW_WORD] = Fade();
  if (animate && canAnimate() && fadeRow(ROW_WORD, before, false)) {
    fade_[ROW_WORD].inOnly = before.tag == WORD_NONE;   // nothing goes out before it
    fade_[ROW_WORD].dimming = before.tag != WORD_NONE;
  } else {
    dirty_ |= DIRTY_WORD;
  }
}

// The word on the screen gives way to this one, or is drawn again over itself
void ScreenController::drawWord(ScaleWord word) {
  if (word != wordShown_) {
    drawScaleWord(wordShown_, false);
  }
  drawScaleWord(word, true);
  wordShown_ = word;
}

// A tag that its blinking hides has nothing to fade out
void ScreenController::dropHiddenTag(RowLook looks[2]) const {
  RowLook &look = looks[tagRow() == ROW_VOLUME ? 0 : 1];
  if (tagBlink_.blinking() && !tagBlink_.visible() && blinkingTag(look.tag)) {
    look.tag = PHASE_TAG_NONE;
  }
}

// The volume and the duration of something that does not run: a past coffee, or the target
void ScreenController::fadeToValues(int16_t pastTenths, int16_t duration, bool grams, int16_t weightTenths, int8_t battery,
                                    const Verdict &verdict, PhaseTag durationTag) {
  // The rows that change (their tag, or their number: "27 s" -> "0 s") fade, as at a change of parameter. A row that is in a fade already
  // (a change of mode) goes on with it.
  const bool animate = canAnimate();
  RowLook before[2] = {lookOf(ROW_VOLUME, shown_), lookOf(ROW_DURATION, shown_)};
  dropHiddenTag(before);
  const RowLook wordBefore = lookOf(ROW_WORD, shown_);

  setVerdict(verdict);
  volumeTagShown_ = PHASE_TAG_NONE;
  if (pastTenths == TARGET) {
    setTarget();
  } else {
    setVolume(pastTenths, true, true);
  }
  durationShown_ = duration;
  volumeInGrams_ = grams;
  weightTenths_ = weightTenths;
  battery_ = battery;
  durationTagShown_ = durationTag;
  tagBlink_.stop();
  if (!(animate && !fade_[ROW_VOLUME].active && fadeRow(ROW_VOLUME, before[0], true))) {
    dirty_ |= DIRTY_VOLUME;
  }
  if (!(animate && !fade_[ROW_DURATION].active && fadeRow(ROW_DURATION, before[1], true))) {
    dirty_ |= DIRTY_DURATION;
  }

  // The word goes with the duration, whose zone may hold it: the two fade together, even when the word stays the same. One that was still in a
  // fade goes at once
  const bool wordFading = fade_[ROW_WORD].active;
  const bool wordChanges = !lookOf(ROW_WORD, shown_).sameShape(wordBefore);
  fade_[ROW_WORD] = Fade();
  if (animate && !wordFading && (wordChanges || (wordBefore.tag != WORD_NONE && fade_[ROW_DURATION].active))) {
    startFade(ROW_WORD, wordBefore);
  } else {
    dirty_ |= DIRTY_WORD;
  }
}

// The next four functions give the screen the values of the phase in progress, each with its tag.
// Main extraction (or the final values of a finished one): volume and elapsed time, no tag but the one of its end.
void ScreenController::showExtractionProgress(uint16_t volumeTenths, uint16_t durationSeconds, bool endedOnTime) {
  showExtractionValues(volumeTenths, PHASE_TAG_NONE, durationSeconds, endedOnTime ? PHASE_TAG_TIME : PHASE_TAG_NONE);
}

void ScreenController::showEndedOnTime(bool on) {
  if (on ? durationTagShown_ == PHASE_TAG_NONE : durationTagShown_ == PHASE_TAG_TIME) {   // (never over the tag of a phase)
    showExtractionValues(volumeShown_, volumeTagShown_, durationShown_, on ? PHASE_TAG_TIME : PHASE_TAG_NONE, volumeInTenths_);
  }
}

// The programme of a utility: the step in progress, tag "PUMP", or the one just done, tag "WAIT" ("PAUSE" for both while it is paused); the time left.
void ScreenController::showSteps(uint8_t step, uint8_t count, bool pumping, bool paused, uint16_t secondsLeft) {
  if (count != stepCount_) {
    stepCount_ = count;
    dirty_ |= DIRTY_VOLUME;
  }
  const PhaseTag tag = paused ? PHASE_TAG_STEPS_PAUSE : pumping ? PHASE_TAG_STEPS_PUMP : PHASE_TAG_STEPS_WAIT;
  showExtractionValues(step, tag, secondsLeft, PHASE_TAG_NONE, false);
}

void ScreenController::showStepWater(uint16_t tenthsLeft, bool paused, uint16_t seconds) {
  showExtractionValues((uint16_t)((tenthsLeft + 9) / 10), PHASE_TAG_NONE, seconds, paused ? PHASE_TAG_WATER_PAUSE : PHASE_TAG_WATER_PUMP, false);
}

// Pre-infusion: the water left to send ("Auto": sent), tag "PRE".
void ScreenController::showPreinfusion(uint16_t volumeTenths, uint16_t durationSeconds) {
  showExtractionValues(volumeTenths, PHASE_TAG_PREINFUSION_TENTHS, durationSeconds, PHASE_TAG_NONE);
}

// Pre-infusion wait: the seconds left, tag "WAIT".
void ScreenController::showPreinfusionWait(uint16_t volumeTenths, uint16_t secondsLeft) {
  showExtractionValues(volumeTenths, PHASE_TAG_NONE, secondsLeft, PHASE_TAG_PREINFUSION_WAIT);
}

// Flush: the tag "FLUSH" is fixed while waiting for the push, and blinks while flushing.
void ScreenController::showFlush(uint16_t volume, uint16_t secondsLeft, bool flushing, bool inTenths) {
  if (utilityLayout() && inTenths) {   // whole ml, in large digits
    volume = (volume + 5) / 10;
    inTenths = false;
  }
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
  const bool durationTagChanges = durationTag != durationTagShown_;
  const bool volumeTagChanges = volumeTag != volumeTagShown_ || (durationTagChanges && tagRow() == ROW_VOLUME);
  const bool animate = (volumeTagChanges || durationTagChanges) && canAnimate();
  RowLook before[2];
  if (animate) {
    before[0] = lookOf(ROW_VOLUME, shown_);
    before[1] = lookOf(ROW_DURATION, shown_);
    dropHiddenTag(before);
    finishFades();   // a row that was fading shows its final look: the next change starts from it
  }

  if (durationTagChanges) {   // (first: the look of the row that holds it follows)
    durationTagShown_ = durationTag;
    tagBlink_.stop();     // a new tag is drawn whole, and visible
  }
  if (volumeTagChanges) {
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
  if (durationTagChanges) {
    durationShown_ = (int16_t)durationValue;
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
  uint16_t dirty = dirty_ & ~fadingRows();
  dirty_ = DIRTY_NONE;
  if (steamScreen()) {   // the temperature alone, and the heater dot
    if (dirty & DIRTY_TEMPERATURE) {
      drawContent(ROW_TEMPERATURE, lookOf(ROW_TEMPERATURE, shown_), true);
    }
    if (dirty & (DIRTY_HEATER | DIRTY_TEMPERATURE)) {   // after the temperature: its zone can erase the edge of the dot
      drawHeaterIndicator(heaterShown_, true);
    }
    if ((dirty & DIRTY_PRESSURE) && pressurePresent_) {
      drawSteamPressure(pressureShown_, pressureValidShown_);
    }
    return;
  }

  const Top wanted = topWanted(shown_);
  if (wanted == TOP_LIVE) {   // the pressure and the temperature in one row, over the graph (drawn by updateTop())
    if (dirty & DIRTY_PRESSURE) {
      drawLivePressure(pressureShown_, pressureValidShown_);
    }
    if (dirty & DIRTY_TEMPERATURE) {
      drawLiveTemperature(temperatureShown_, temperatureError_ && shown_ != PARAMETER_TEMPERATURE);
    }
    dirty &= ~(DIRTY_TEMPERATURE | DIRTY_HEATER);
  }

  // A graph has the place of the temperature row, of its icon and of the dot. While the row fades out before it, the dot is still the one of
  // the heater.
  if (isGraph(wanted) || wanted == TOP_NOTHING) {
    dirty &= ~DIRTY_TEMPERATURE;
  }
  if (topShown_ != TOP_TEMPERATURE) {
    dirty &= ~DIRTY_HEATER;
  }

  if (dirty & DIRTY_TEMPERATURE) {
    drawContent(ROW_TEMPERATURE, lookOf(ROW_TEMPERATURE, shown_), true);
  }
  if (dirty & (DIRTY_VOLUME | DIRTY_VOLUME_NUMBER)) {
    // The tag is redrawn only if the whole field is dirty (not when only the number changed).
    const bool redrawTag = (dirty & DIRTY_VOLUME) != 0;
    const RowLook look = lookOf(ROW_VOLUME, shown_);
    if (look.kind == LOOK_VALUE && !redrawTag && volumeRoll_.requested()) {   // (the number of a setting does not roll)
      // A new number during an extraction: it rolls. The screen shows the old one until the first frame.
      int16_t finished;
      if (volumeRoll_.start(now, ROLL_VOLUME_MS, finished)) {
        drawVolumeValue(finished, DISPLAY_ROLL_DONE);
      }
      if (!volumeRoll_.active()) {
        drawVolumeValue(volumeShown_, DISPLAY_ROLL_DONE);
      }
    } else {
      volumeRoll_ = DigitRoll();
      drawContent(ROW_VOLUME, look, redrawTag);
    }
  }
  if (dirty & (DIRTY_DURATION | DIRTY_DURATION_NUMBER)) {
    const bool redrawTag = (dirty & DIRTY_DURATION) != 0;   // (as for the volume)
    const RowLook look = lookOf(ROW_DURATION, shown_);
    if (look.kind == LOOK_VALUE && !redrawTag && durationRoll_.requested()) {
      int16_t finished;
      if (durationRoll_.start(now, ROLL_DURATION_MS, finished)) {
        drawDurationValue(finished, DISPLAY_ROLL_DONE);
      }
      if (!durationRoll_.active()) {
        drawDurationValue(durationShown_, DISPLAY_ROLL_DONE);
      }
    } else {
      durationRoll_ = DigitRoll();
      drawContent(ROW_DURATION, look, redrawTag);
    }
  }
  // The blinking tag, after the duration: it also gives the right state to a tag just redrawn. Not while the duration row shows a setting
  // (wait, flush): the tag of that setting is on the screen.
  if ((dirty & DIRTY_TAG) && blinkingTag(durationTagShown_) && (rowOf(shown_) != ROW_DURATION || shown_ == PARAMETER_VOLUME)) {
    if (utilityLayout()) {
      drawUtilityTag(durationTagShown_, tagBlink_.visible());
    } else {
      drawPhaseTag(durationTagShown_, tagBlink_.visible());
    }
  }
  if (dirty & DIRTY_HEATER) {
    drawHeaterIndicator(heaterShown_);
  }
  if ((dirty & (DIRTY_WORD | DIRTY_DURATION | DIRTY_DURATION_NUMBER)) && !fade_[ROW_WORD].active) {   // after the duration, whose zone may hold it
    drawWord(wordNow());
  }
}

// ------------------------------------------------------------
// The pressure transducer

// The text of a pressure as a number (redrawn only when it changes): always the tenths, as drawLivePressure()
int16_t ScreenController::pressureKeyOf(float bar, bool valid) {
  if (!valid) {
    return -1;
  }
  const int16_t tenths = (int16_t)((bar < 0.0f ? 0.0f : bar) * 10.0f + 0.5f);
  return tenths > 999 ? 999 : tenths;
}

void ScreenController::showPressure(uint32_t now, bool present, bool live, float bar, bool valid, bool setpoint) {
  if (present != pressurePresent_) {
    pressurePresent_ = present;
    pressureKey_ = -2;
    if (steamScreen() && canDraw()) {
      drawNewScreen();   // the pressure comes, or its place is empty again
    }
  }

  // The layout of the top of the screen (not on the steaming screen, which has its own)
  setLive(present && live && !steamScreen());

  if (!present) {
    return;
  }
  const bool atOnce = setpoint || setpointShown_;   // (the last one: the measure comes back)
  setpointShown_ = setpoint;
  const int16_t key = pressureKeyOf(bar, valid);
  if (key == pressureKey_) {
    return;
  }
  // A change of the number at most every PRESSURE_DISPLAY_MS (the "--" of a fault, the first value and a setpoint at once)
  if (!atOnce && pressureKey_ >= 0 && key >= 0 && (uint32_t)(now - lastPressureAt_) < PRESSURE_DISPLAY_MS) {
    return;
  }
  lastPressureAt_ = now;
  pressureKey_ = key;
  pressureShown_ = bar;
  pressureValidShown_ = valid;
  dirty_ |= DIRTY_PRESSURE;
}

// The top of the screen changes layout, for the graph in live or back from it: its zone is erased, then the values are drawn in the new layout.
// On a screen about to be replaced (canDraw() false) only the state changes: redrawScreen() will draw it.
void ScreenController::setLive(bool live) {
  if (live == live_) {
    return;
  }
  live_ = live;
  graph_.drawAgain();                // the graph of what ran becomes the one of the result: its row goes, the name comes back
  fade_[ROW_TEMPERATURE] = Fade();   // a fade of the big temperature does not go on in the row over the graph (nor the other way)
  temperatureKey_ = -1;
  pressureKey_ = -2;                 // drawn again at once
  const Top wanted = topWanted(shown_);
  // (the end of an extraction: updateTop() draws the graph of the result over the one in live)
  if (canDraw() && !steamScreen() && !isGraph(wanted)) {
    showTop(wanted);
    liveTopDrawn_ = wanted == TOP_LIVE;
  }
}

// ------------------------------------------------------------
// The top of the main screen: the temperature row, the graph of what runs or the one of a result

void ScreenController::showPressureGraph(const PressureCurve &curve, bool awaited) {
  const RowLook before = lookOf(ROW_TEMPERATURE, shown_);
  graph_.show(curve, awaited);
  const RowLook after = lookOf(ROW_TEMPERATURE, shown_);
  if ((before.kind == LOOK_GRAPH) == (after.kind == LOOK_GRAPH)) {
    return;   // the row stays what it is (a graph with a new end is drawn by updateTop())
  }

  // The row leaves with its fade and the graph follows it, or the graph goes at once and the row comes in with its fade
  if (!(canAnimate() && fadeRow(ROW_TEMPERATURE, before, false))) {
    dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
  }
}

// What the top should hold when the parameter 'active' is selected. The temperature being set and a probe fault take it back from a graph. A
// utility has no settings mode, so no temperature to set.
ScreenController::Top ScreenController::topWanted(ActiveParameter active) const {
  if (steamScreen()) {
    return TOP_TEMPERATURE;
  }
  if (utilityLayout()) {
    return TOP_NOTHING;
  }
  if (live_) {
    return TOP_LIVE;
  }
  if (!graph_.wanted() || temperatureError_ || active == PARAMETER_TEMPERATURE) {
    return TOP_TEMPERATURE;
  }
  return graph_.ofPastCoffee() ? TOP_PAST_COFFEE : TOP_GRAPH;
}

// Called before the rows are drawn. The graph of a result is drawn without a fade (the pump is off), once per change: whole, or the end
// that its tail has just gained. The one of an extraction that runs goes on by parts, one per pass: the pump is on.
void ScreenController::updateTop() {
  const Top wanted = topWanted(shown_);
  if (wanted == TOP_LIVE) {
    if (topShown_ != TOP_LIVE || graph_.leftOver()) {   // (an extraction started in the pass that another one ended)
      showTop(TOP_LIVE);
    } else if (graph_.ready()) {
      graph_.drawPart();
    }
  } else if (isGraph(wanted)) {
    // (the row that fades out first is still on the screen; the graph does not come next to the ring of a mode that is left)
    if (graph_.ready() && !fade_[ROW_TEMPERATURE].active && !ring_.leaving()) {
      showTop(wanted);
    }
  } else if (wanted != topShown_) {
    showTop(wanted);
  }
}

// The top goes from what it holds to this: the only place where it changes on a screen that stays. A graph is drawn over what was there; the
// temperature row comes over an erased place, with its icon, and render() draws its value.
void ScreenController::showTop(Top top) {
  const bool nameComesBack = replacesName(topShown_) && !replacesName(top);
  if (topShown_ == TOP_LIVE && top != TOP_LIVE) {
    eraseLiveRow();
  }

  if (top == TOP_LIVE) {
    graph_.erased();
    drawLiveTop();
    dirty_ |= DIRTY_TEMPERATURE;
    if (pressureKey_ > -2) {   // (none yet: showPressure() gives it in this pass)
      dirty_ |= DIRTY_PRESSURE;
    }
  } else if (isGraph(top)) {
    graph_.draw(!holdsGraph(topShown_));
  } else {
    graph_.erased();
    drawTemperatureTop();
    dirty_ |= DIRTY_TEMPERATURE | DIRTY_HEATER;
  }
  topShown_ = top;

  if (nameComesBack) {
    drawTop(true);
  }
}

// A row drawn by a fade does not always come after updateTop(): a gesture finishes the fades at once, and a graph taken away and given back
// in one pass is still on the screen when the row goes out.
void ScreenController::makeRoomFor(Row row, const RowLook &look) {
  if (row != ROW_TEMPERATURE || look.kind == LOOK_GRAPH || steamScreen()) {
    return;
  }
  const Top values = live_ ? TOP_LIVE : TOP_TEMPERATURE;
  if (topShown_ != values && topShown_ != TOP_TEMPERATURE) {   // (the big row where the graph in live is wanted: a screen about to be replaced)
    showTop(values);
  }
}

// ------------------------------------------------------------
// Rolling digits

// The number of the extraction in the volume field, with the progress of a roll (the tag on the screen is kept)
void ScreenController::drawVolumeValue(int16_t value, uint8_t progress) {
  const VolumeContent content = volumeContent(value);
  if (utilityLayout()) {
    if (stepsTag(content.tag)) {   // (they do not roll)
      drawSteps((uint8_t)content.number, stepCount_, content.tag, false);
    } else {
      drawUtilityWater(content.number, content.tag, false, progress);
    }
    return;
  }
  drawVolume(content.number, shown_ == PARAMETER_VOLUME && !timeIsMain(shown_) ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL, content.tag, false, progress);
}

void ScreenController::drawDurationValue(int16_t value, uint8_t progress) {
  if (utilityLayout()) {
    drawUtilityTime(value, progress);
    return;
  }
  drawDuration(value, durationSize(shown_), durationTagShown_, false, progress);
}

// "Time": the volume stays in large digits as with the other profiles; the duration takes them only while it is being set.
bool ScreenController::timeIsMain(ActiveParameter active) const {
  return active == PARAMETER_VOLUME && settingsMode_ && draft_->timed();
}

TextSize ScreenController::durationSize(ActiveParameter active) const {
  return timeIsMain(active) && durationTagShown_ == PHASE_TAG_NONE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL;
}

// Draws the next frame of each roll in progress, when it is due, and the end of a roll (the new number as it is).
void ScreenController::stepRolls(uint32_t now) {
  uint8_t progress;
  if (volumeRoll_.frame(now, ROLL_VOLUME_MS, progress)) {
    drawVolumeValue(volumeShown_, progress);
  }
  if (durationRoll_.frame(now, ROLL_DURATION_MS, progress)) {
    drawDurationValue(durationShown_, progress);
  }
}

// ------------------------------------------------------------
// Change of parameter: the rows fade out, then in

// What a row shows when the parameter 'active' is selected: the one place that says it, for render() and for the fades. The parameter
// itself while it is being set (large digits, with its tag), else the values of the machine.
ScreenController::RowLook ScreenController::lookOf(Row row, ActiveParameter active) const {
  RowLook look;
  if (row == ROW_WORD) {
    look.kind = LOOK_WORD;
    look.tag = wordNow();
  } else if (row == ROW_TEMPERATURE && steamScreen()) {
    // The steaming mode: large digits, the setpoint being set or the measured temperature (or ERR)
    look.size = TEXT_SIZE_LARGE;
    look.kind = steamSetpointShown_ ? LOOK_STEAM_SETPOINT : (temperatureError_ ? LOOK_ERROR : LOOK_VALUE);
    look.value = temperatureShown_;
  } else if (row == ROW_TEMPERATURE) {
    const Top top = topWanted(active);
    if (temperatureError_ && active != PARAMETER_TEMPERATURE && top != TOP_NOTHING) {
      look.kind = LOOK_ERROR;
    } else if (isGraph(top) || top == TOP_NOTHING) {
      look.kind = LOOK_GRAPH;
    } else {
      look.size = active == PARAMETER_TEMPERATURE ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL;
      look.value = temperatureShown_;
    }
  } else if (utilityLayout()) {   // two rows of large digits; the tag of either belongs to the first one
    const VolumeContent content = volumeContent(volumeShown_);
    look.size = TEXT_SIZE_LARGE;
    look.tag = row == ROW_VOLUME ? content.tag : PHASE_TAG_NONE;
    look.value = row == ROW_VOLUME ? content.number : durationShown_;
  } else if (row == ROW_VOLUME) {
    if (active == PARAMETER_PREINFUSION) {
      look.kind = LOOK_PREINFUSION; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_PREINFUSION; look.value = settings().usedPreinfusion();
    } else if (active == PARAMETER_WARM) {
      look.kind = LOOK_WARM; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_WARM; look.value = settings().warm;
    } else if (active == PARAMETER_FLOW_LIMIT) {
      look.kind = LOOK_FLOW_LIMIT; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_LIMIT; look.value = settings().usedFlowLimit();
    } else if (active == PARAMETER_PRESSURE) {
      look.kind = LOOK_PRESSURE; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_LIMIT; look.value = settings().usedPressure();
    } else if (active == PARAMETER_CALIBRATION) {
      look.kind = LOOK_CALIBRATION; look.size = TEXT_SIZE_LARGE; look.tag = PHASE_TAG_CALIBRATION; look.value = draft_->calibrationValue();
    } else {
      const VolumeContent content = volumeContent(volumeShown_);
      look.size = active == PARAMETER_VOLUME && !timeIsMain(active) ? TEXT_SIZE_LARGE : TEXT_SIZE_SMALL; look.tag = content.tag; look.value = content.number;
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
    return;   // drawn and erased by showTop(), in one go
  }
  if (row == ROW_WORD) {
    setTextBrightness(brightness);
    drawWord(brightness > 0 ? (ScaleWord)look.tag : WORD_NONE);   // (dark: its place is free from now on)
    setTextBrightness(255);
    return;
  }

  if (erase) {
    forgetField(row);   // the whole row is drawn: the pixels on the screen are at another brightness
  } else {
    repaintField(row);
  }
  setTextBrightness(brightness);
  drawContent(row, look, true);
  setTextBrightness(255);
  if (row == ROW_TEMPERATURE && steamScreen()) {
    drawHeaterIndicator(heaterShown_, true);   // the zone of the temperature reaches the edge of the dot
  }
}

// The number of a row, its unit and its tag (redrawTag false: the tag on the screen is kept, only the number changed)
void ScreenController::drawContent(Row row, const RowLook &look, bool redrawTag) {
  if (row == ROW_TEMPERATURE && steamScreen()) {
    drawSteamTemperature(look.value, look.kind == LOOK_ERROR);
  } else if (look.kind == LOOK_ERROR) {
    drawTemperatureError();
  } else if (row == ROW_TEMPERATURE) {
    drawTemperature(look.value, (TextSize)look.size);
  } else if (look.kind == LOOK_FLOW_LIMIT) {
    drawFlowLimit((uint16_t)look.value, redrawTag);
  } else if (look.kind == LOOK_PRESSURE) {
    drawPressureLimit((uint16_t)look.value, redrawTag);
  } else if (look.kind == LOOK_PREINFUSION) {
    drawPreinfusionSetting((uint16_t)look.value, redrawTag);   // "Off", "Auto" or the volume
  } else if (utilityLayout() && row == ROW_DURATION) {
    drawUtilityTime((uint16_t)look.value);
  } else if (utilityLayout() && stepsTag(look.tag)) {
    drawSteps((uint8_t)look.value, stepCount_, (PhaseTag)look.tag, redrawTag);
  } else if (utilityLayout()) {
    drawUtilityWater((uint16_t)look.value, (PhaseTag)look.tag, redrawTag);
  } else if (row == ROW_VOLUME) {
    drawVolume((uint16_t)(int32_t)look.value, (TextSize)look.size, (PhaseTag)look.tag, redrawTag);   // (a weight can be negative)
  } else {
    drawDuration((uint16_t)look.value, (TextSize)look.size, (PhaseTag)look.tag, redrawTag);
  }
}

ScreenController::Row ScreenController::rowOf(ActiveParameter parameter) const {
  if (timeIsMain(parameter)) {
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

uint16_t ScreenController::dirtyOf(Row row) const {
  return row == ROW_WORD ? DIRTY_WORD : row == ROW_TEMPERATURE ? DIRTY_TEMPERATURE : (row == ROW_VOLUME ? DIRTY_VOLUME : DIRTY_DURATION);
}

bool ScreenController::canAnimate() const {
  return !steamScreen() && canDraw() && FADE_OUT_MS + FADE_IN_MS > 0;
}

bool ScreenController::fadeRow(Row row, const RowLook &before, bool numberToo) {
  if (row == ROW_TEMPERATURE && live_) {
    return false;   // the temperature over the graph in live does not fade: it is drawn at once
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
  startFade(row, before);
  return true;
}

void ScreenController::startFade(Row row, const RowLook &before) {
  fade_[row] = Fade();
  fade_[row].active = true;
  fade_[row].from = before;
  fade_[row].to = lookOf(row, shown_);
}

// The dirty flags of the rows that are in a fade
uint16_t ScreenController::fadingRows() const {
  uint16_t flags = DIRTY_NONE;
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      flags |= row == ROW_WORD ? DIRTY_WORD : (row == ROW_TEMPERATURE) ? DIRTY_TEMPERATURE : (row == ROW_VOLUME ? (DIRTY_VOLUME | DIRTY_VOLUME_NUMBER)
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
  if (page() == PAGE_STANDBY) {
    return false;   // nothing is drawn over the picture: what changed meanwhile (a roll asked for) comes with the screen, at the wake-up
  }
  if (profile_.fading() || (profileScreen_ && profile_.moving())) {
    return true;   // the name of the profile screen is awaited or fades in, its number rolls
  }
  if (canDraw() && ring_.fading()) {
    return true;
  }
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      return true;
    }
  }
  const Top top = topWanted(shown_);
  if (canDraw() && holdsGraph(top) && graph_.pending()) {
    return true;   // the graph of the result is about to be drawn, in one long go: not in a pass that writes too (nor a part of the live one)
  }
  return volumeRoll_.busy() || durationRoll_.busy();
}

// A row whose look is about to be replaced at once: its fade, if it is in one, stops where it is. Finished as by finishFades(), its large
// digits would jump to full brightness until the new look is drawn.
void ScreenController::dropFade(Row row) {
  if (fade_[row].active) {
    fade_[row] = Fade();
    forgetField(row);   // drawn whole, over an erased zone: its pixels are dimmed
    dirty_ |= dirtyOf(row);
  }
}

// The rows in a fade show what they show now (the final look), as it is
void ScreenController::finishFades() {
  for (uint8_t row = 0; row < ROW_COUNT; row++) {
    if (fade_[row].active) {
      fade_[row].active = false;
      const RowLook look = lookOf((Row)row, shown_);
      makeRoomFor((Row)row, look);
      drawLook((Row)row, look, 255);
      if (row == ROW_VOLUME) {   // the number is drawn: a roll asked for during the fade has nothing left to show
        volumeRoll_ = DigitRoll();
      } else if (row == ROW_DURATION) {
        durationRoll_ = DigitRoll();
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
      fade.start = fade.inOnly ? now - FADE_OUT_MS : now;
      fade.nextFrame = fade.inOnly ? now : now + FADE_FRAME_MS;
      if (!fade.inOnly) {
        continue;
      }
    }
    const uint32_t elapsed = now - fade.start;
    if (fade.to.kind == LOOK_GRAPH && elapsed >= FADE_OUT_MS) {
      // The row has gone: the graph does not fade in, the next updateTop() draws it. The row is marked all the same: it is what comes
      // if the graph is no longer to be shown (a probe fault during the fade)
      fade.active = false;
      forgetField(row);
      dirty_ |= DIRTY_TEMPERATURE;
      continue;
    }
    if (elapsed >= FADE_OUT_MS + FADE_IN_MS) {
      fade.active = false;
      // The row as it is, whole, at full brightness. Drawn over the last frame, without erasing, when it is the look of that frame (an erase
      // followed by the drawing would blink at the very end of the fade); erased first when something changed meanwhile.
      if (row == ROW_WORD) {
        // (drawWord() erases what is to be)
      } else if (lookOf((Row)row, shown_) == fade.to) {
        repaintField(row);
      } else {
        forgetField(row);
      }
      dirty_ |= dirtyOf((Row)row);
      drawn = true;   // (by render(), in this pass)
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
      level = fadeInLevel(elapsed - FADE_OUT_MS, FADE_IN_MS, FADE_IN_START_LEVEL);
    }
    // The look that comes in shows the number as it is now (the countdown of a phase goes on while its tag fades in, to the tenth: a new
    // number in every frame). Its frame is drawn over the last one all the same: drawNumber() erases what a shorter or a longer number leaves.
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
    // The first frame of a phase is drawn whole, erased first ("Off" and "Auto" too: they are no numbers): in the first one of the fade the screen may not show the old look yet (a value
    // that was set just before is still waiting to be drawn), and the first of the fade in replaces the (dark) old look by a new one. The next
    // frames of a phase are drawn over the last one.
    const bool newPhase = (dimming != fade.dimming) || !fade.drawn || (numberChanged && fade.to.kind == LOOK_PREINFUSION);
    fade.drawn = true;
    fade.dimming = dimming;
    fade.level = level;
    const RowLook &look = dimming ? fade.from : fade.to;
    makeRoomFor((Row)row, look);
    drawLook((Row)row, look, level, newPhase);
    drawn = true;
  }
  return drawn;
}

// ------------------------------------------------------------
// The settings mode as a whole (navigation or edit): "Time" shows its duration large in it (see timeIsMain()).
void ScreenController::setSettingsMode(bool on) {
  if (on == settingsMode_) {
    return;
  }
  const RowLook volumeBefore = lookOf(ROW_VOLUME, shown_);
  const RowLook durationBefore = lookOf(ROW_DURATION, shown_);
  settingsMode_ = on;
  if (!on) {
    ring_.leaveSettings();
  }
  // "Time": the digits of the two rows change size with the mode (see timeIsMain())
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
