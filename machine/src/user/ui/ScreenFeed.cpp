// ScreenFeed.cpp: see ScreenFeed.h. Section 4 of CoffeeMachine::update(), fed by the snapshot of the pass.

#include "ScreenFeed.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"   // the name of the profile of a past coffee

// What the programme of a utility waits for, said in place of its name
static ScreenController::UtilityAlert alertOfPause(PauseReason reason) {
  switch (reason) {
    case PAUSE_WAND_CLOSED: return ScreenController::UTILITY_OPEN_WAND;
    case PAUSE_LOW_FLOW:    return ScreenController::UTILITY_LOW_FLOW;
    case PAUSE_FILL_TANK:   return ScreenController::UTILITY_FILL_TANK;
    case PAUSE_CLOSE_WAND:  return ScreenController::UTILITY_CLOSE_WAND;
    default:                return reason >= PAUSE_NO_SENSOR ? ScreenController::UTILITY_ERROR : ScreenController::UTILITY_READY;
  }
}

void ScreenFeed::scaleBatteryArrived(uint32_t now) {
  scaleBatteryShown_ = true;   // the scale has just connected: see showExtraction()
  scaleBatteryUntil_ = now + SCALE_BATTERY_SHOW_MS;
}

void ScreenFeed::targetTurned(uint32_t now) {
  targetShownUntil_ = now + WEIGHT_TARGET_SHOW_MS;   // the target is seen, then the weight of the scale comes back
}

// The arc of a coffee: ONE circle, with or without the scale (decided by the user 2026-12-27), there and empty from the start (2026-12-30).
// It follows the water until the first drops of the main phase are in the cup, then the weight fills what is left of it, full at the
// target. During the wait of the pre-infusion no water comes: the arc stands still. The weight is the volume of the extraction, not what the scale says: a cup touched or lifted does not
// move it. A scale that is lost gives the arc back to the water.
void ScreenFeed::showShotArc(const MachineSnapshot &s) {
  dropsWeighed_ = s.weighed && (dropsWeighed_ || (s.state == EXTRACTION_RUNNING && s.volumeTenths >= ARC_FIRST_DROPS_TENTHS));

  if (dropsWeighed_) {
    screen_.showCupWeight(s.volumeTenths);
  } else {
    screen_.showWaterSent(s.netVolumeMl, s.lossMl);
  }
}

// The arc after the stop of a coffee, while the last drops are counted (decided by the user 2026-12-27). Stopped on its target, it closes with
// the time of that measure, not with the weight, which may end at 39.3 for 40: its dot is at the top when the curve of the pressure ends, and the
// full circle stays ARC_CLOSED_MS. Stopped otherwise, it stays where it is until the end of the curve. It goes at once when the
// measure is cut short (the cup taken off the scale) or when the result leaves the screen.
void ScreenFeed::followArcEnd(const MachineSnapshot &s) {
  const uint32_t since = s.at - stoppedAt_;
  const bool closed = s.endedOnTarget && since >= s.settleMs && since < s.settleMs + ARC_CLOSED_MS;

  if (shown_ != SHOWN_RESULT || !(s.settlePending || closed)) {
    arcEnds_ = false;
    screen_.clearArc();
  } else if (s.endedOnTarget) {
    screen_.closeArc(since, s.settleMs);
  }
}

// What runs, seen by the user: the phases of one extraction are the same thing, a flush, a warm up and MANUAL are others
ScreenFeed::Run ScreenFeed::runOf(ExtractionState state) {
  switch (state) {
    case EXTRACTION_PREINFUSION:
    case EXTRACTION_PREINFUSION_WAIT:
    case EXTRACTION_RUNNING:
      return RUN_SHOT;
    case EXTRACTION_FLUSHING:
      return RUN_FLUSH;
    case EXTRACTION_WARMING:
      return RUN_WARM;
    case EXTRACTION_MANUAL:
      return RUN_MANUAL;
    default:
      return RUN_NONE;
  }
}

// Something has started since the last pass shown: the machine does not say it, the snapshot does. Nothing ran before, or something else
// did (a flush that became a warm up; a flush stopped and an extraction started within one pass; "Manual" started in place of a paused "Clean").
void ScreenFeed::showStart(const MachineSnapshot &s) {
  const Run before = wasExtracting_ ? runOf(lastState_) : RUN_NONE;
  const Run run = runOf(s.state);
  if (!s.active || (run == before && s.utility == lastUtility_)) {
    return;
  }

  dropsWeighed_ = false;
  if (run == RUN_FLUSH) {
    resultBeforeFlush_ = shown_ == SHOWN_RESULT;   // the result on the screen comes back at the end of the flush
    screen_.showFlushStarted(resultBeforeFlush_);  // the arc follows its time; without a result, the volume its water
  } else {
    // The values start again at 0. A warm up that goes on from a flush keeps its arc
    screen_.showExtractionStarted(before == RUN_FLUSH && run == RUN_WARM);
    if (run == RUN_SHOT) {
      screen_.showEmptyArc();
    }
  }
}

// The one way into each of the three states of the rest screen, with what the screen is told then. The values of a result are on the
// screen already, from the pass of its end. The target comes with the unit of the rest and what the scale says: what it replaces has faded
// out as it was.
void ScreenFeed::enter(Shown next, const MachineSnapshot &s) {
  shown_ = next;

  if (next == SHOWN_TARGET) {
    screen_.showReady(s.scaleReady, weightToShow(s), batteryToShow(s));

  } else if (next == SHOWN_RESULT) {
    resultShownUntil_ = s.at + EXTRACTION_RESULT_DISPLAY_MS;

  } else {
    const PastCoffee &past = s.pastCoffee;
    pastSeen_ = past.changes;
    pastGrams_ = past.grams;

    // (a slot nobody has gives the AUTO profile: that name would be wrong)
    const ShotProfile &profile = profileOfSlot(past.profile);
    const char *name = past.name != nullptr ? past.name : profile.slot == past.profile ? profile.shortName : nullptr;
    screen_.showPastCoffee(past.volumeTenths, past.durationSeconds, past.grams, past.number, name, verdictToShow(s),
                           endedOnTime(s));
  }
}

void ScreenFeed::endResult(const MachineSnapshot &s) {
  if (shown_ == SHOWN_RESULT) {
    enter(SHOWN_TARGET, s);
  }
}

// The unit of the volume: "g" while the volume shown is a weight. An extraction (and its result, also during the flush after it):
// weighed by the scale to its end or not. At rest: the scale is there, so the target is a weight. The warm up and the flush count the water (ml).
void ScreenFeed::showUnit(const MachineSnapshot &s) {
  if (s.state == EXTRACTION_FLUSHING && !resultBeforeFlush_) {
    screen_.showVolumeInGrams(false);
  } else if (s.active || shown_ == SHOWN_RESULT) {
    screen_.showVolumeInGrams(s.weighed);
  } else if (shown_ == SHOWN_PAST_COFFEE) {
    screen_.showVolumeInGrams(pastGrams_);
  } else {
    screen_.showVolumeInGrams(s.scaleReady);
  }
}

// While weights arrive the screen is the display of the scale: its weight, to the tenth, as it is (tare it to read the coffee
// alone), in place of the volume. Except while the target is being set: in the settings mode, and a moment after a turn; and except over
// a past coffee, which keeps its own weight until it is closed.
bool ScreenFeed::volumeTaken(const MachineSnapshot &s) const {
  const bool targetSet = (input_.settingsMode() && editor_.active() == PARAMETER_VOLUME) || (int32_t)(targetShownUntil_ - s.at) > 0;
  return targetSet || (shown_ == SHOWN_PAST_COFFEE && s.pastCoffee.open);
}

int16_t ScreenFeed::weightToShow(const MachineSnapshot &s) const {
  if (!s.scaleShown || volumeTaken(s)) {
    return ScreenController::NO_WEIGHT;
  }
  const float weight = constrain(s.scaleGrams, -3000.0f, 3000.0f);
  return (int16_t)(weight * 10.0f + (weight < 0 ? -0.5f : 0.5f));
}

int8_t ScreenFeed::batteryToShow(const MachineSnapshot &s) const {
  const bool battery = scaleBatteryShown_ && !s.active && !input_.settingsMode() && !volumeTaken(s);
  return battery ? (int8_t)s.scaleBattery : ScreenController::NO_BATTERY;
}

// When the scale connects, its battery first, for SCALE_BATTERY_SHOW_MS; and again when it disconnects (no weight any more), the
// last one received. Not over an extraction nor the settings (batteryToShow()).
void ScreenFeed::followScaleBattery(const MachineSnapshot &s) {
  if (scaleWasThere_ && !s.scaleShown && s.scaleBatteryKnown) {
    scaleBatteryShown_ = true;
    scaleBatteryUntil_ = s.at + SCALE_BATTERY_SHOW_MS;
  }
  scaleWasThere_ = s.scaleShown;
  if (scaleBatteryShown_ && (int32_t)(scaleBatteryUntil_ - s.at) <= 0) {
    scaleBatteryShown_ = false;
  }
}

// The state of the extraction on the screen; the final values of an extraction are shown once it stopped.
void ScreenFeed::showExtraction(const MachineSnapshot &s) {
  const bool extracting = s.active;
  const bool flush = s.state == EXTRACTION_FLUSHING;
  const bool justStopped = wasExtracting_ && !extracting;
  const bool flushJustEnded = justStopped && lastState_ == EXTRACTION_FLUSHING;
  const bool warmJustEnded = justStopped && lastState_ == EXTRACTION_WARMING;
  const bool utilityJustEnded = justStopped && lastState_ == EXTRACTION_MANUAL && s.utility;

  // A past coffee once it is read (until then, what is on the screen stays). It takes the place of the result it was asked over: that one
  // does not come back.
  const PastCoffee &past = s.pastCoffee;
  if (past.open && past.ready && (shown_ != SHOWN_PAST_COFFEE || past.changes != pastSeen_)) {
    enter(SHOWN_PAST_COFFEE, s);
  }

  showStart(s);   // first: what follows (the unit, the values, the arc) reads what it sets
  if (extracting) {
    shown_ = SHOWN_TARGET;   // what runs has the screen, and nothing of before comes back after it but the result of before a flush
  }

  // The water that came after the stop is counted: the final volume of an extraction without flush is shown again (a flush ends that
  // measure, in another state). First, with shown_ as the last pass left it: the result that starts, below, wins.
  const bool justSettled = wasSettling_ && !s.settlePending;
  if (justSettled && s.state == EXTRACTION_FINISHED && shown_ == SHOWN_RESULT) {
    screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds, endedOnTime(s));
  }
  wasSettling_ = s.settlePending;

  screen_.showWaterLevel(s.waterPercent);
  // the drop blinks until the error is cleared, while the tank is empty, and while a programme waits for it to be filled
  screen_.showNoWater(s.noWaterError || s.tankEmpty || s.pauseReason == PAUSE_FILL_TANK);

  // (the fault that pauses "Descale" is "Error", whichever it is: the console says it)
  screen_.showUtilityAlert(s.pauseReason >= PAUSE_NO_SENSOR ? alertOfPause(s.pauseReason) :
                           s.contactsLost ? ScreenController::ANY_BUTTONS_LOST :
                           s.pressureLost && editor_.settings().needsPressure() ? ScreenController::ANY_PRESSURE_LOST :
                           !s.pressureValid ? ScreenController::UTILITY_NO_SENSOR :
                           s.basketMissing ? ScreenController::UTILITY_NO_BASKET : alertOfPause(s.pauseReason));

  // An extraction that ended: its values stay EXTRACTION_RESULT_DISPLAY_MS, those of before a flush too. The water of a warm up is not a
  // result to keep on the screen, nor is that of a utility.
  const bool resultStarts = justStopped && !warmJustEnded && !utilityJustEnded && (!flushJustEnded || resultBeforeFlush_);
  if (resultStarts) {
    enter(SHOWN_RESULT, s);
  }

  // Then the target volume and 0 s come back: at the end of the time of the result, when the past coffee is closed, after a warm up and
  // after a flush without a result before it.
  const bool resultOver = shown_ == SHOWN_RESULT && (int32_t)(s.at - resultShownUntil_) >= 0;
  const bool pastOver = shown_ == SHOWN_PAST_COFFEE && !past.open;
  const bool waterOver = justStopped && !resultStarts;
  const bool targetComesBack = resultOver || pastOver || waterOver;

  // (the water of a warm up, of a flush or of a utility fades out with its own unit: the one of the rest comes with the target)
  if (!waterOver) {
    showUnit(s);
  }
  followScaleBattery(s);
  if (!pastOver) {   // (the number of a past coffee fades out as it is: what the scale says comes with the target, in enter())
    screen_.showScaleBattery(batteryToShow(s));
    screen_.showWeight(weightToShow(s));
  }

  if (flushJustEnded && resultBeforeFlush_) {
    screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds, endedOnTime(s));   // what was on the screen comes back
  } else if (extracting || resultStarts) {
    const ExtractionState state = s.state;
    const bool shotPhase = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING;
    if (shotPhase) {
      showShotArc(s);
    } else if (s.phaseProgress >= 0.0f && s.stepCount > 0) {
      screen_.showStepProgress(s.phaseProgress);   // the phase of a utility
    } else if (s.phaseProgress >= 0.0f) {
      screen_.showArcProgress(s.phaseProgress);   // the time of the flush, the water of the warm up, the duration of "Time"
    }
    switch (state) {
      case EXTRACTION_FLUSHING:
        // The seconds left, the tag FLUSH blinking; the volume of the coffee whose result was there, else the water of the flush
        screen_.showFlush(resultBeforeFlush_ ? s.volumeTenths : s.flushTenths, s.phaseSecondsLeft, true, true);
        break;
      case EXTRACTION_WARMING:
        // The water and the time as in AUTO, the tag WARM blinking
        screen_.showWarm(s.volumeTenths, s.durationSeconds);
        break;
      case EXTRACTION_PREINFUSION:
        // Water left to send, with the "PRE" tag; the duration runs as usual
        screen_.showPreinfusion(s.preinfusionTenths, s.durationSeconds);
        break;
      case EXTRACTION_PREINFUSION_WAIT:
        // Seconds left of the wait, with the "WAIT" tag
        screen_.showPreinfusionWait(s.volumeTenths, s.phaseSecondsLeft);
        break;
      case EXTRACTION_MANUAL:
        // A utility: the water left of a phase that ends on it, else its steps and the time left. "Manual" and "Time": the volume and the time that has passed
        if (s.utility && s.preinfusionTenths > 0) {
          screen_.showStepWater(s.preinfusionTenths, s.programmePaused, s.phaseSecondsLeft);
        } else if (s.utility) {
          screen_.showSteps(s.step, s.stepCount, s.stepPumps, s.programmePaused, s.phaseSecondsLeft);
        } else {
          screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);
        }
        break;
      default:
        // Main extraction (AUTO or MANUAL), or final values of an extraction that just stopped
        // (the volume is counted again every VOLUME_PERIOD_MS: its tenths need no other limit to be drawn)
        screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds, endedOnTime(s));
        break;
    }
  }

  // The end, reached or interrupted. A coffee whose last drops are counted keeps its arc for that time (followArcEnd()); a flush, a warm up,
  // "Time" and an error have no such measure: their arc goes at once, even while a result stays
  if (justStopped) {
    arcEnds_ = s.settlePending;
    stoppedAt_ = s.at;
    screen_.dropEmptyArc();   // stopped before any water: the empty circle does not wait for the last drops
    if (!arcEnds_) {
      screen_.clearArc();
    }
  }
  if (extracting) {
    arcEnds_ = false;   // the ring belongs to what has just started
  } else if (arcEnds_) {
    followArcEnd(s);
  }

  wasExtracting_ = extracting;
  if (extracting) {
    lastState_ = s.state;
    lastUtility_ = s.utility;
  }

  if (targetComesBack) {
    enter(SHOWN_TARGET, s);
  }

  showPressureGraph(s);
  if (shown_ != SHOWN_PAST_COFFEE || pastSeen_ == past.changes || !s.temperatureValid) {   // (another one was read, it is not on the screen yet: enter() brings it)
    if (!s.active) {   // (a flush has the place, the tag comes back with the result: above)
      screen_.showEndedOnTime(endedOnTime(s));
    }
    screen_.showVerdict(verdictToShow(s), !s.active);
  }
}

// The scale of the coffee on the screen (slow, normal, fast), with its result once the ring is free: the last drops are counted, the arc has closed.
// It goes with the result; also on a probe fault, as the graph does.
Verdict ScreenFeed::verdictToShow(const MachineSnapshot &s) const {
  if (!s.temperatureValid) {
    return Verdict();
  }
  if (shown_ == SHOWN_PAST_COFFEE) {
    return s.pastCoffee.verdict;
  }
  return shown_ == SHOWN_RESULT && !arcEnds_ ? s.verdict : Verdict();
}

// The tag TIME: a coffee that the duration of its last phase ended, from the stop of the pump to the end of its result, or recalled. It goes on a probe
// fault too, as the graph and the verdict do.
bool ScreenFeed::endedOnTime(const MachineSnapshot &s) const {
  if (s.active || !s.temperatureValid) {
    return false;
  }
  return shown_ == SHOWN_PAST_COFFEE ? s.pastCoffee.endedOnTime : shown_ == SHOWN_RESULT && s.endedOnTime;
}

// The graph of the pressure in live during an extraction (drawsLive()), then the one of the result. That one goes with the result:
// the same 30 s, back after a flush, gone with whatever ends it. The snapshot has the curve of the stop, with the room of its tail,
// then each new sample while the last drops are counted: the graph grows by it.
void ScreenFeed::showPressureGraph(const MachineSnapshot &s) {
  if (shown_ == SHOWN_PAST_COFFEE) {   // (while another one is read, the graph on the screen stays)
    screen_.showPressureGraph(s.pastCoffee.curve, !s.pastCoffee.ready);
    return;
  }

  // the one of what runs, or of the result on the screen; otherwise none
  const bool shown = drawsLive(s) || shown_ == SHOWN_RESULT;
  screen_.showPressureGraph(shown ? s.pressureCurve : PressureCurve());
}

// What runs is an extraction, whose pressure is drawn in live, whatever its profile ("Manual" and "Time" too, asked by the user
// 2026-12-26). Not a flush, a warm up nor a utility: their pressure is not recorded, and the curve of the snapshot is still the one of the
// last extraction.
bool ScreenFeed::drawsLive(const MachineSnapshot &s) {
  const Run run = runOf(s.state);
  return s.active && s.pressurePresent && (run == RUN_SHOT || (run == RUN_MANUAL && !s.utility));
}

// The encoder has changed the pressure of the extraction: its setpoint takes the place of the measure for SETPOINT_DISPLAY_MS, again from each
// turn, also from one at a limit. It ends with the phase, the extraction, or a pause.
bool ScreenFeed::showsSetpoint(const MachineSnapshot &s) {
  const bool turned = s.pressureTurns != 0 && s.pressureTurns != pressureTurnsSeen_;
  pressureTurnsSeen_ = s.pressureTurns;
  if (turned) {
    setpointShown_ = true;
    setpointUntil_ = s.at + SETPOINT_DISPLAY_MS;
  }
  if (!s.pressureAdjustable || s.pressureTurns == 0 || (int32_t)(s.at - setpointUntil_) >= 0) {
    setpointShown_ = false;
  }
  return setpointShown_;
}

// The rest of section 4: the temperature, the heater dot, the settings mode and the pressure, in every mode.
void ScreenFeed::showStatus(const MachineSnapshot &s) {
  if (s.steaming) {
    shown_ = SHOWN_TARGET;   // the steaming screen has replaced a result or a past coffee: it does not come back afterwards
  }
  if (s.temperatureValid) {
    screen_.showLiveTemperature(s.at, s.celsius);
  } else {
    screen_.showTemperatureError();   // the heater is off (see HeaterController)
  }
  screen_.showHeaterState(s.heaterOn);
  screen_.setSettingsMode(input_.settingsMode());
  if (input_.settingsMode()) {   // the ring: where the parameter is among those of the mode, or its value while it is set
    if (input_.resetPart() > 0 && !s.settlePending) {   // the hold that gives the defaults back (UserInterface::resetProfile())
      screen_.showSettingsGauge(input_.resetPart(), false);
    } else if (input_.editing()) {
      screen_.showSettingsGauge(editor_.gaugePart());
    } else {
      screen_.showSettingsParts(editor_.cycleCount(), editor_.cyclePlace());
    }
  }
  // The pressure: over its graph during an extraction, under the temperature in the steaming mode, nowhere during a flush or a warm up
  if (showsSetpoint(s)) {
    screen_.showPressure(s.at, s.pressurePresent, drawsLive(s), s.pressureTargetBar, true, true);
  } else {
    screen_.showPressure(s.at, s.pressurePresent, drawsLive(s), s.bar, s.pressureValid);
  }
}
