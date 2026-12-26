// ScreenFeed.cpp: see ScreenFeed.h. Section 4 of CoffeeMachine::update(), fed by the snapshot of the pass.

#include "ScreenFeed.h"
#include "../../common/config/Config.h"
#include "../../common/model/ShotProfile.h"   // the name of the profile of a past coffee

void ScreenFeed::scaleBatteryArrived(uint32_t now) {
  scaleBatteryShown_ = true;   // the scale has just connected: see showExtraction()
  scaleBatteryUntil_ = now + SCALE_BATTERY_SHOW_MS;
}

void ScreenFeed::targetTurned(uint32_t now) {
  targetShownUntil_ = now + WEIGHT_TARGET_SHOW_MS;   // the target is seen, then the weight of the scale comes back
}

// The weight in the cup against the target; without a recent weight the arc stays
void ScreenFeed::showWeightArc(const MachineSnapshot &s) {
  const uint16_t target = editor_.settings().volume;
  if (target > 0 && s.cupWeighed) {
    screen_.showArcProgress(s.cupGrams / target);
  }
}

// The arc of an extraction weighed by the scale (asked by the user 2026-12-05): the pre-infusion (in ml) and the wait each have their
// own circle, an "Auto" pre-infusion has none, and the extraction goes round with the weight the scale gives, the full circle at the
// target. (The pump stops a little before the target: the drops complete the circle, see showExtraction().)
void ScreenFeed::showWeighedArc(const MachineSnapshot &s) {
  if (s.state != lastState_) {
    screen_.clearArc();   // another phase: from the start again
  }

  if (s.state == EXTRACTION_RUNNING) {
    showWeightArc(s);
  } else {
    const float done = s.phaseProgress;   // the pre-infusion or its wait: their own progress (MachineSnapshot.h)
    if (done >= 0.0f) {
      screen_.showArcProgress(done);
    }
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
// did (a flush that became a warm up; a flush stopped and an extraction started within one pass).
void ScreenFeed::showStart(const MachineSnapshot &s) {
  const Run before = wasExtracting_ ? runOf(lastState_) : RUN_NONE;
  const Run run = runOf(s.state);
  if (!s.active || run == before) {
    return;
  }

  if (run == RUN_FLUSH) {
    resultBeforeFlush_ = shown_ == SHOWN_RESULT;   // the result on the screen comes back at the end of the flush
    screen_.startFlushArc();             // the arc follows the time of the flush
  } else {
    // The values start again at 0. A warm up that goes on from a flush keeps its arc
    screen_.showExtractionStarted(before == RUN_FLUSH && run == RUN_WARM);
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
    const char *name = profile.slot == past.profile ? profile.shortName : nullptr;
    screen_.showPastCoffee(past.volumeTenths, past.durationSeconds, past.grams, past.number, name);
  }
}

void ScreenFeed::endResult(const MachineSnapshot &s) {
  if (shown_ == SHOWN_RESULT) {
    arcOnDrops_ = false;   // (the drops may still be counted: the machine goes on, the screen no longer shows them)
    enter(SHOWN_TARGET, s);
  }
}

// The unit of the volume: "g" while the volume shown is a weight. An extraction (and its result, also during the flush after it):
// weighed by the scale to its end or not. At rest: the scale is there, so the target is a weight. The warm up counts the water (ml).
void ScreenFeed::showUnit(const MachineSnapshot &s) {
  const bool flush = s.state == EXTRACTION_FLUSHING;
  const bool ofExtraction = s.active ? !flush || resultBeforeFlush_ : shown_ == SHOWN_RESULT;

  if (ofExtraction) {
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
    screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);
  }
  wasSettling_ = s.settlePending;

  screen_.showWaterLevel(s.waterPercent);
  screen_.showNoWater(s.noWaterError || s.tankEmpty);   // the drop blinks until the error is cleared, and while the tank is empty

  // An extraction that ended: its values stay EXTRACTION_RESULT_DISPLAY_MS, those of before a flush too. The water of a warm up is not a
  // result to keep on the screen.
  const bool resultStarts = justStopped && !warmJustEnded && (!flushJustEnded || resultBeforeFlush_);
  if (resultStarts) {
    enter(SHOWN_RESULT, s);
  }

  // Then the target volume and 0 s come back: at the end of the time of the result, when the past coffee is closed, after a warm up and
  // after a flush without a result before it.
  const bool resultOver = shown_ == SHOWN_RESULT && (int32_t)(s.at - resultShownUntil_) >= 0;
  const bool pastOver = shown_ == SHOWN_PAST_COFFEE && !past.open;
  const bool targetComesBack = resultOver || pastOver || (justStopped && !resultStarts);

  // (the number of a warm up fades out with its own unit: the one of the rest comes with the target)
  if (!warmJustEnded) {
    showUnit(s);
  }
  followScaleBattery(s);
  if (!pastOver) {   // (the number of a past coffee fades out as it is: what the scale says comes with the target, in enter())
    screen_.showScaleBattery(batteryToShow(s));
    screen_.showWeight(weightToShow(s));
  }

  if (flushJustEnded && resultBeforeFlush_) {
    screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);   // what was on the screen comes back
  } else if (extracting || resultStarts) {
    const ExtractionState state = s.state;
    const bool shotPhase = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING;
    if (shotPhase && s.weighed) {
      showWeighedArc(s);
    } else if (shotPhase) {
      screen_.showWaterSent(s.netVolumeMl, s.waitElapsedSeconds, s.waitTotalSeconds, s.lossMl);   // the arc around the screen
    } else if (state == EXTRACTION_FLUSHING || state == EXTRACTION_WARMING) {
      screen_.showArcProgress(s.phaseProgress);   // their own progress: the time of the flush, the water of the warm up
    } else if (s.phaseProgress >= 0.0f) {
      screen_.showArcProgress(s.phaseProgress);   // "Time": the arc follows its duration
    }
    switch (state) {
      case EXTRACTION_FLUSHING:
        // The seconds left, the tag FLUSH blinking; the volume field keeps what it showed
        screen_.showFlush(resultBeforeFlush_ ? s.volumeTenths : editor_.settings().volume, s.phaseSecondsLeft, true, resultBeforeFlush_);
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
      default:
        // Main extraction (AUTO or MANUAL), or final values of an extraction that just stopped
        // (the volume is counted again every VOLUME_PERIOD_MS: its tenths need no other limit to be drawn)
        screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);
        break;
    }
  }
  // The end, reached or interrupted (extraction, flush, warm up): no arc left on the screen, even while the result stays. Except a
  // weighed extraction stopped in its main phase: its arc goes on filling with the drops, as long as they are measured
  // (asked by the user 2026-12-05). And not even then when the result has its graph: the arc goes first, the graph of a result never
  // shares the screen with it (asked by the user 2026-12-23; the one in live does, while the extraction runs). A probe fault shows "ERR" and no graph: the arc stays.
  if (justStopped) {
    arcOnDrops_ = s.weighed && s.settlePending && !s.resultHasGraph;
    if (!arcOnDrops_) {
      screen_.clearArc();
    }
  }
  if (extracting) {
    arcOnDrops_ = false;   // the ring belongs to what has just started
  } else if (arcOnDrops_) {
    if (s.settlePending && !s.resultHasGraph) {   // (the probe may answer again meanwhile)
      showWeightArc(s);
    } else {
      arcOnDrops_ = false;
      screen_.clearArc();
    }
  }
  wasExtracting_ = extracting;
  if (extracting) {
    lastState_ = s.state;
  }

  if (targetComesBack) {
    enter(SHOWN_TARGET, s);
  }

  showPressureGraph(s);
}

// The graph of the pressure in live during an extraction (drawsLive()), then the one of the result. That one goes with the result: the same 30 s, back after a flush, gone with whatever ends it. The snapshot has the
// curve of the stop, with the room of its tail, then each new sample while the last drops are counted: the graph grows by it.
void ScreenFeed::showPressureGraph(const MachineSnapshot &s) {
  if (shown_ == SHOWN_PAST_COFFEE) {   // (while another one is read, the graph on the screen stays)
    screen_.showPressureGraph(s.pastCoffee.curve, !s.pastCoffee.ready);
    return;
  }

  // the one of what runs, or of the result on the screen; otherwise none
  const bool shown = drawsLive(s) || shown_ == SHOWN_RESULT;
  screen_.showPressureGraph(shown ? s.pressureCurve : PressureCurve());
}

// What runs is an extraction, whose pressure is drawn in live, whatever its profile ("Manual" and "Time" too, asked by the user 2026-12-26). Not a
// flush nor a warm up: their pressure is not recorded, and the curve of the snapshot is still the one of the last extraction.
bool ScreenFeed::drawsLive(const MachineSnapshot &s) {
  const Run run = runOf(s.state);
  return s.active && s.pressurePresent && (run == RUN_SHOT || run == RUN_MANUAL);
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
    if (input_.editing()) {
      screen_.showSettingsGauge(editor_.gaugePart());
    } else {
      screen_.showSettingsParts(editor_.cycleCount(), editor_.cyclePlace());
    }
  }
  // The pressure: over its graph during an extraction, the compact top of the screen during a flush or a warm up, under the temperature in the steaming mode
  if (showsSetpoint(s)) {
    screen_.showPressure(s.at, s.pressurePresent, s.active, s.pressureTargetBar, true, drawsLive(s), true);
  } else {
    screen_.showPressure(s.at, s.pressurePresent, s.active, s.bar, s.pressureValid, drawsLive(s));
  }
}
