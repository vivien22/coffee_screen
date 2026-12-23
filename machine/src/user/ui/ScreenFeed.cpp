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
    resultBeforeFlush_ = resultShown_;   // the result on the screen comes back at the end of the flush
    screen_.startFlushArc();             // the arc follows the time of the flush
  } else {
    // The values start again at 0. A warm up that goes on from a flush keeps its arc
    screen_.showExtractionStarted(before == RUN_FLUSH && run == RUN_WARM);
  }
}

// A past coffee once it is read, as its result looked. It takes the place of the result it was asked over: that one does not come back.
// Until it is read, what is on the screen stays.
bool ScreenFeed::showPastCoffee(const MachineSnapshot &s) {
  const PastCoffee &past = s.pastCoffee;
  if (past.open && past.ready && (!pastShown_ || past.changes != pastSeen_)) {
    pastShown_ = true;
    pastSeen_ = past.changes;
    pastGrams_ = past.grams;
    resultShown_ = false;

    // (a slot nobody has gives the AUTO profile: that name would be wrong)
    const ShotProfile &profile = profileOfSlot(past.profile);
    const char *name = profile.slot == past.profile ? profile.shortName : nullptr;
    screen_.showPastCoffee(past.volumeTenths, past.durationSeconds, past.grams, past.number, name);
  }

  const bool over = pastShown_ && !past.open;
  if (over) {
    pastShown_ = false;
  }
  return over;
}

// The state of the extraction on the screen; the final values of an extraction are shown once it stopped.
void ScreenFeed::showExtraction(const MachineSnapshot &s) {
  const uint32_t now = s.at;
  const bool extracting = s.active;
  const bool flush = s.state == EXTRACTION_FLUSHING;
  const bool justStopped = wasExtracting_ && !extracting;
  const bool flushJustEnded = justStopped && lastState_ == EXTRACTION_FLUSHING;
  const bool warmJustEnded = justStopped && lastState_ == EXTRACTION_WARMING;

  const bool pastOver = showPastCoffee(s);   // (before showStart(): a flush over it does not bring it back)
  showStart(s);   // first: what follows (the unit, the values, the arc) reads what it sets

  // The water that came after the stop is counted: the final volume of an extraction without flush is shown again (a flush ends that
  // measure, in another state). First, with resultShown_ as the last pass left it: the end of the result, below, wins.
  const bool justSettled = wasSettling_ && !s.settlePending;
  if (justSettled && s.state == EXTRACTION_FINISHED && resultShown_) {
    screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);
  }
  wasSettling_ = s.settlePending;

  screen_.showWaterLevel(s.waterPercent);
  screen_.showNoWater(s.noWaterError || s.waterPercent == 0);   // the drop blinks until the error is cleared, and while the tank is at 0 %

  // The unit of the volume: "g" while the volume shown is a weight. An extraction (and its result, also during the flush after it):
  // weighed by the scale to its end or not. At rest: the scale is there, so the target is a weight. The warm up counts the water (ml).
  const bool resultStarts = justStopped && !warmJustEnded && (!flushJustEnded || resultBeforeFlush_);
  const bool result = extracting ? flush && resultBeforeFlush_ : resultShown_ || resultStarts;
  bool grams;
  if (extracting && !flush) {
    grams = s.weighed;
  } else if (result) {
    grams = s.weighed;
  } else if (pastShown_) {
    grams = pastGrams_;
  } else {
    grams = s.scaleReady;
  }
  // Except in the pass where a past coffee or a warm up leaves the screen: its number fades out with its own unit, and showReady(), below,
  // brings the one of the rest with the target.
  const bool targetComesBack = !extracting && (pastOver || warmJustEnded);
  if (!targetComesBack) {
    screen_.showVolumeInGrams(grams);
  }
  // While weights arrive the screen is the display of the scale: its weight, to the tenth, as it is (tare it to read the coffee
  // alone), in place of the volume. Except while the target is being set: in the settings mode, and a moment after a turn.
  const bool targetSet = (input_.settingsMode() && editor_.active() == PARAMETER_VOLUME) || (int32_t)(targetShownUntil_ - now) > 0;
  // When the scale connects, its battery first, for SCALE_BATTERY_SHOW_MS; and again when it disconnects (no weight any more), the
  // last one received. Not over an extraction nor the settings.
  const bool scaleThere = s.scaleShown;
  if (scaleWasThere_ && !scaleThere && s.scaleBatteryKnown) {
    scaleBatteryShown_ = true;
    scaleBatteryUntil_ = now + SCALE_BATTERY_SHOW_MS;
  }
  scaleWasThere_ = scaleThere;
  if (scaleBatteryShown_ && (int32_t)(scaleBatteryUntil_ - now) <= 0) {
    scaleBatteryShown_ = false;
  }
  const bool battery = scaleBatteryShown_ && !extracting && !input_.settingsMode() && !targetSet && !pastShown_;
  screen_.showScaleBattery(battery ? (int8_t)s.scaleBattery : ScreenController::NO_BATTERY);
  if (s.scaleShown && !targetSet && !pastShown_) {   // (a past coffee keeps its own weight)
    const float weight = constrain(s.scaleGrams, -3000.0f, 3000.0f);
    screen_.showWeight((int16_t)(weight * 10.0f + (weight < 0 ? -0.5f : 0.5f)));
  } else {
    screen_.showWeight(ScreenController::NO_WEIGHT);
  }

  if (flushJustEnded) {
    // End of the flush: what was on the screen comes back (the values of the last extraction for EXTRACTION_RESULT_DISPLAY_MS)
    if (resultBeforeFlush_) {
      screen_.showExtractionProgress(s.volumeTenths, s.durationSeconds);
    } else {
      screen_.showReady();
    }
  } else if (warmJustEnded) {
    screen_.showReady(s.scaleReady);   // the water of a warm up is not a result to keep on the screen
  } else if (extracting || wasExtracting_) {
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
        // Millilitres left to send, with the "PRE" tag; the duration runs as usual
        screen_.showPreinfusion(s.preinfusionMlLeft, s.durationSeconds);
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
  // (asked by the user 2026-12-05). And not even then when the result has its graph: the arc goes first, the graph never shares the
  // screen with it (asked by the user 2026-12-23). A probe fault shows "ERR" and no graph: the arc stays.
  const bool graphComes = s.pressureCurve.makesLine() && s.temperatureValid;
  if (justStopped) {
    arcOnDrops_ = s.weighed && s.settlePending && !graphComes;
    if (!arcOnDrops_) {
      screen_.clearArc();
    }
  }
  if (extracting) {
    arcOnDrops_ = false;   // the ring belongs to what has just started
  } else if (arcOnDrops_) {
    if (s.settlePending && !graphComes) {   // (the probe may answer again meanwhile)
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

  // An extraction that ended: its values stay EXTRACTION_RESULT_DISPLAY_MS, then the target volume and 0 s
  // are shown. A new extraction cancels it.
  if (resultStarts) {
    resultShownUntil_ = now + EXTRACTION_RESULT_DISPLAY_MS;
    resultShown_ = true;
  }
  if (resultShown_) {
    if (extracting) {
      resultShown_ = false;
    } else if ((int32_t)(now - resultShownUntil_) >= 0) {
      resultShown_ = false;
      screen_.showReady(s.scaleReady);   // (the scale may have come or gone meanwhile: the result kept its own unit)
    }
  }

  if (pastOver && !extracting) {
    screen_.showReady(s.scaleReady);
  }

  showPressureGraph(s, justStopped || justSettled);
}

// The graph of the pressure goes with the result: the same 30 s, back after a flush, gone with whatever ends it. The curve still grows
// while the last drops are counted: the graph is drawn at the stop with the room of that tail, then once more when it is over
// (curveChanged: either has just happened), not at each sample.
void ScreenFeed::showPressureGraph(const MachineSnapshot &s, bool curveChanged) {
  if (curveChanged) {
    const uint32_t tailMs = !s.settlePending ? 0 : s.weighed ? SCALE_SETTLE_MS : STOP_SETTLE_MS;
    graphSamples_ = s.pressureCurve.count;
    graphTotal_ = min((uint16_t)(graphSamples_ + tailMs / CURVE_SAMPLE_MS), (uint16_t)CURVE_SAMPLES);
  }

  if (pastShown_) {   // (while another one is read, the graph on the screen stays)
    const PastCoffee &past = s.pastCoffee;
    screen_.showPressureGraph(past.curve, past.curve.count, !past.ready);
    return;
  }

  PressureCurve curve;   // none, unless the result is on the screen
  if (resultShown_) {
    curve = s.pressureCurve;
    curve.count = min(curve.count, graphSamples_);
  }
  screen_.showPressureGraph(curve, graphTotal_);
}

// The rest of section 4: the temperature, the heater dot, the settings mode and the pressure, in every mode.
void ScreenFeed::showStatus(const MachineSnapshot &s) {
  if (s.steaming) {
    dropResult();   // the steaming screen has replaced it: it does not come back afterwards
    pastShown_ = false;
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
  // The pressure: the compact top of the screen while something runs, under the temperature in the steaming mode
  screen_.showPressure(s.at, s.pressurePresent, s.active, s.bar, s.pressureValid);
}
