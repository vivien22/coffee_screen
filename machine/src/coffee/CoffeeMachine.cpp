// CoffeeMachine.cpp: the main update() pass and the handlers of the user actions (encoder, buttons, steam switch).

#include "CoffeeMachine.h"
#include "../Config.h"
#include "../Debug.h"
#include "LossCalibration.h"
#include "../settings/RemoteSettings.h"
#include "../settings/BootLog.h"
#include "../platform/ConsoleOut.h"
#include "../platform/Platform.h"
#include <math.h>
#include <string.h>

// screen_ is set up by begin(): its members are not given a value by the constructor
// cppcheck-suppress uninitMemberVar
CoffeeMachine::CoffeeMachine() :
  encoder_(PIN_ENCODER_GA, PIN_ENCODER_GB, LONG_PUSH_MS, 0),   // 0: no double push to wait for, a short push is reported at once
  temperature_(PIN_MAX31865_CS),
  heater_(PIN_HEATER_RELAY),
  extraction_(PIN_PUMP_RELAY, PIN_VALVE_RELAY, flow_),
  wasExtracting_(false)
{
}

// Start order matters: the outputs (heater, pump, valve) are switched off first, then the saved settings are loaded
// and every module is started with them.
void CoffeeMachine::begin() {
  console_.begin();

  // Outputs first: heater, pump and valve off.
  heater_.begin();
  extraction_.begin();
  dimmer_.begin();   // the level 0 is sent on the first passes (the SSR is already off)

  bootLogRecord(platformResetCause(), platformTraceRead());   // why the board restarted (command p): kept in RAM, written later
  platformTraceCommand(TRACE_COMMAND_NONE);
  platformTrace(TRACE_OTHER);

  const Settings settings = store_.load();

  screen_.begin(settings);   // the welcome picture is shown from here, for WELCOME_MS

  // The sensors start while the picture is shown (the probe waits 100 ms): the screen stays dark for less time
  // afterwards. The encoder does not: a push during the picture must not start anything.
  temperature_.begin();
  flow_.begin();
  pressure_.begin();   // its timer interrupt reads the transducer from here
  pressure_.setZeroRatio(store_.loadPressureZero());   // taken by "c zero" (else the nominal 0.5 V)

  heater_.setSetpoint(settings.temperature + settings.tempOffset);
  extraction_.setLossMl(settings.loss);
  extraction_.setStopDelaySeconds(store_.loadProfileStopDelay((uint8_t)settings.profile));
  extractionProfile_ = (uint8_t)settings.profile;
  barLoss_ = store_.loadBarLoss(extractionProfile_);
  extraction_.setBarLossMl(barLoss_);
  loadFirstDrop();
  extraction_.setScaleStopDelaySeconds(store_.loadScaleStopDelay());
  extraction_.setFlowLearningGain(settings.flowStopGain / 10.0f);
  extraction_.setScaleLearningGain(settings.scaleStopGain / 10.0f);

  if (temperature_.isValid()) {
    screen_.showLiveTemperature(millis(), temperature_.celsius() - screen_.settings().tempOffset);
  } else {
    screen_.showTemperatureError();
  }

  screen_.finishWelcome();   // the rest of the time of the picture, then the icons are drawn in the dark
  encoder_.begin();
  selectButton_.begin();
  startButton_.begin();   // a button that is held at power-up does nothing
  steamSwitch_.begin();   // a switch that is closed at power-up does nothing
  lastActivityAt_ = millis();
  screen_.update(millis());

  // Everything is drawn (icons, mode letter, the three values): only now does the backlight come on
  screen_.show();
}

// One pass of the main loop, called as often as possible (no delay anywhere). Order of the work:
//   1. encoder: the user actions (they may start an extraction)
//   2. extraction: phases, volume, safeties
//   3. temperature and heater (heater off during standby)
//   4. what the screen shows, then the drawing of what changed
void CoffeeMachine::update() {
  PerfScope pass(PERF_LOOP);   // the time of this pass, console included, until the end of update()
  const uint32_t passStart = micros();

  // The two longest tasks of a pass never share one: the journal goes on (a search of a curve in the data flash, ~29 ms) in the even
  // passes, the screen draws (up to ~26 ms) in the odd ones, while a journal is being sent (else it draws in every pass). A pass lasts
  // well under 1 ms otherwise: either waits that much at most. Both together could have made a pass of ~55 ms, longer than the period
  // of the pump regulation (50 ms).
  oddPass_ = !oddPass_;

  platformTrace(TRACE_CONSOLE);
  {
    TaskScope task(TASK_CONSOLE);
    console_.update(journal_.journal(), flashQuiet(), !oddPass_);   // answers a command of the serial line (reads only)
    if (const char *line = console_.takeSettingsLine()) {
      consoleStart(flashQuiet());
      handleSettingsLine(line);
    }
    if (const char *line = console_.takeCalibrationLine()) {
      consoleStart(flashQuiet());
      handleCalibrationLine(line, millis());
    }
    float grams;
    if (console_.takeWeight(grams)) {
      extraction_.scaleSample(grams, millis());   // a weight of the Bluetooth scale, sent by the phone app (coffee/Scale.h)
    }
    if (console_.takeBattery(scaleBattery_)) {
      scaleBatteryKnown_ = true;
      scaleBatteryShown_ = true;   // the scale has just connected: see showExtraction()
      scaleBatteryUntil_ = millis() + SCALE_BATTERY_SHOW_MS;
    }
  }

  // ----- 1. User actions -----
  // The encoder is polled on every pass: its debounce / click state machine needs it.
  // Done before reading the clock: an action may start an extraction, whose start time
  // must not be later than "now".
  platformTrace(TRACE_INPUTS);
  {
    TaskScope task(TASK_INPUTS);
    pollEncoder();
    showHoldArc(millis());
    pollSelectButton();
    pollStartButton();
    pollSteamSwitch();
  }

  uint32_t now = millis();
  if (tareStartPending_) {
    {
      TaskScope task(TASK_INPUTS);   // the extraction that waited for the tare starts here
      updateTareStart(now);
    }
    // The extraction that starts here took its own times from millis() (and may have written the settings: a block of the data flash
    // takes about 50 ms). Read the clock again: a "now" older than the start of the phase would make every elapsed time of this pass
    // wrap around to about 49 days (no-flow safety: "no water", the timed phases ended at once).
    now = millis();
  }

  if (settingsMode_ && (uint32_t)(now - lastActivityAt_) >= SETTINGS_MODE_TIMEOUT_MS) {
    leaveSettingsMode();
  }

  // ----- 2. Pressure, then the extraction (not in the steaming mode: no extraction, no volume is read) -----
  {
    TaskScope task(TASK_PRESSURE);
    pressure_.update();   // the windows of 20 ms read since the last pass, filtered
    checkPressure(now);
    if (console_.pressureAsked()) {
      consoleStart(flashQuiet());
      char line[200];
      pressure_.takeStatus(line, sizeof(line));   // the command b of the serial console
      consolePrintln((const char *)line);
    }
  }

  platformTrace(TRACE_EXTRACTION);
  {
    TaskScope task(TASK_EXTRACTION);
    extraction_.setPressure(pressure_.bar(), pressure_.rate(), pressure_.valid());   // the regulation of the pump and the pressure targets
    if (!steaming_) {
      updateExtraction(now);
      updateCooldown(now);
    }
    updateCalibration(now);
  }
  platformTrace(TRACE_DIMMER);
  // A pass counts in the loop time with the pump on (command p) when the pump ran from its start to its end: not the pass that starts
  // it (the settings are written before the pump starts, ~50 ms: the regulation has not begun) nor the one that stops it
  const bool pumpOn = extraction_.pumpLevel() > 0;
  const bool pumpPass = pumpOn && pumpWasOn_;   // the task times of this pass count with the pump on by the same rule (perfEndTasks())
  if (pumpPass) {
    pass.also(PERF_LOOP_PUMP);
  }
  pumpWasOn_ = pumpOn;
  {
    TaskScope task(TASK_DIMMER);
    dimmer_.setLevel(extraction_.pumpLevel());   // the extraction switches the SSR, the dimmer gets the level (drivers/PumpDimmer.h)
    dimmer_.update(now);
  }
  if (dimmer_.silent() && extraction_.pumpLevel() > 0) {
    stopCooldown();
    stopCalibration("the pump dimmer does not answer");
    extraction_.pumpFault();   // the dimmer hung: the pump stops, the extraction ends in error (END_DIMMER)
  }
  if (console_.perfAsked()) {
    consoleStart(flashQuiet());
    char probe[160];
    temperature_.takeDiagnosis(probe, sizeof(probe));   // after the line of the performance trace: the probe, then the restarts
    consolePrintln((const char *)probe);
    for (uint8_t i = 0; temperature_.outOfRangeLine(i, probe, sizeof(probe)); i++) {
      consolePrintln((const char *)probe);
    }
    bootLogPrint();
  }
  if (console_.encoderAsked()) {
    consoleStart(flashQuiet());
    char line[100];
    CJMCU111::takeStatusLine(line, sizeof(line));   // the command e of the serial console: the counters start again
    consolePrintln((const char *)line);
  }
  if (console_.heatAsked()) {
    consoleStart(flashQuiet());
    const int boiler = screen_.settings().boiler ? 1 : 0;
    char line[32];
    if (temperature_.isValid()) {
      snprintf(line, sizeof(line), "HEAT %d %d", (int)(temperature_.celsius() - screen_.settings().tempOffset + 0.5f), boiler);
    } else {
      snprintf(line, sizeof(line), "HEAT - %d", boiler);
    }
    consolePrintln((const char *)line);
  }
  if (console_.dimmerAsked()) {
    consoleStart(flashQuiet());
    char line[240];
    dimmer_.takeStatus(now, line, sizeof(line));   // the command d of the serial console
    consolePrintln((const char *)line);
  }
  const uint32_t steamTimeout = (uint32_t)screen_.settings().steamTimeoutMinutes * 60000UL;
  if (steaming_ && steamTimeout > 0 && (uint32_t)(now - lastActivityAt_) >= steamTimeout) {
    leaveSteaming();   // forgotten: back to the brewing, through the cooldown as when the switch is opened
  }
  platformTrace(TRACE_FLASH);
  {
    TaskScope task(TASK_FLASH);
    writeFlash(now);   // the settings, the journal, the stop delay and the curves that wait for a quiet moment
  }

  // ----- 3. Temperature, standby and heater -----
  platformTrace(TRACE_PROBE);
  {
    TaskScope task(TASK_PROBE);
    temperature_.update(now);
  }

  {
  TaskScope heaterTask(TASK_HEATER);
  const uint32_t standbyAfter = (uint32_t)screen_.settings().standbyMinutes * 60000UL;
  // An extraction counts as activity (the user actions are counted where they are polled).
  if (extraction_.isActive()) {
    lastActivityAt_ = now;
    wakeUp();
  } else if (!standby_ && standbyAfter > 0 && (uint32_t)(now - lastActivityAt_) >= standbyAfter) {
    standby_ = true;
    standbySince_ = now;
    screen_.enterStandby();   // the welcome picture replaces the screen
  } else if (standby_ && screen_.settings().screenOffMinutes > 0 &&
             (uint32_t)(now - standbySince_) >= (uint32_t)screen_.settings().screenOffMinutes * 60000UL) {
    screen_.standbyScreenOff();
  }

  // No heat in standby, when the boiler was switched off from the phone or the page, and during the cooldown (it takes heat away: nothing
  // must give some back, not even in its last step). The model of the boiler goes on meanwhile: it is given the water of the cooldown.
  const bool heating = !standby_ && screen_.settings().boiler && !cooldown_.active();
  const float inflow = cooldown_.active() && cooldown_.valveOpen() ? extraction_.netFlowMlPerSec() : extraction_.inflowMlPerSec();
  platformTrace(TRACE_HEATER);
  heater_.update(now, temperature_.isValid(), heating, temperature_.celsius(), inflow, extraction_.waterEnding(), cooldown_.active());

  }   // (the heater: TASK_HEATER)

  // ----- 4. What the screen shows -----
  platformTrace(TRACE_SCREEN);
  {
  TaskScope showTask(TASK_SHOW);
  if (!steaming_) {
    showExtraction(now);
  }
  enterSteamingWhenFree(now);   // here: what ended in this pass has been shown and journalled

  if (temperature_.isValid()) {
    screen_.showLiveTemperature(now, temperature_.celsius() - screen_.settings().tempOffset);
  } else {
    screen_.showTemperatureError();   // the heater is off (see HeaterController)
  }
  screen_.showHeaterState(heater_.isOn());
  screen_.setSettingsMode(settingsMode_);
  screen_.setSettingsBlink(settingsMode_ && settingsEditing_);   // the row being set blinks in the settings mode (edit), not in the navigation
  // The pressure: the compact top of the screen while something runs, under STEAM in the steaming mode
  screen_.showPressure(now, pressure_.present(), extraction_.isActive(), pressure_.bar(), pressure_.valid());
  }   // (what the screen shows: TASK_SHOW)
  if (oddPass_ || !console_.sendingJournal()) {   // (the journal goes on in the other passes: see above)
    PerfScope drawing(PERF_SCREEN);
    TaskScope task(TASK_SCREEN);
    screen_.update(now);
  }
  perfEndTasks(pumpPass);
  if (pumpPass && (uint32_t)(micros() - passStart) > slowPassUs_) {
    slowPassUs_ = (uint32_t)(micros() - passStart);   // the longest of this extraction: the journal keeps it (captureJournal())
  }
}


// Section 2 of update(): the extraction (phases, volume, safeties) and what follows from it.
void CoffeeMachine::updateExtraction(uint32_t now) {
  extraction_.update(now, screen_.settings().volume);
  float cupGrams = 0.0f;
  const bool haveWeight = extraction_.scaleCupGrams(now, cupGrams);
  // does nothing unless an AUTO extraction is being recorded
  const float bar = pressure_.bar();   // 0 while it cannot be trusted
  if (!extraction_.paused()) {   // no water: the curve does not record the pause
    const float setpointBar = extraction_.pressureSetpoint(now);   // 0 outside a phase that regulates the pressure
    const float celsius = temperature_.celsius() - screen_.settings().tempOffset;
    journal_.record(now, extraction_.liveInMl(), extraction_.liveOutMl(), haveWeight ? &cupGrams : nullptr,
                    pressure_.present() ? &bar : nullptr, extraction_.pumpLevel(), setpointBar > 0.0f ? &setpointBar : nullptr,
                    temperature_.isValid() ? &celsius : nullptr, heater_.dutyPercent());
  }

  // The delay of the stop before the target was learned: kept for the next extractions (written by writeFlash())
  if (extraction_.stopDelayLearned()) {
    stopDelayPending_ = true;
  }
  if (extraction_.scaleStopDelayLearned()) {
    scaleStopDelayPending_ = true;   // the same, learned on the weight of the scale
  }
  // The water that came after the stop is counted: the final volume of an extraction without flush is shown again (with a
  // flush the screen already follows it)
  if (extraction_.takeSettled() && extraction_.state() == EXTRACTION_FINISHED && resultShown_) {
    screen_.showExtractionProgress(extraction_.volumeMl(), extraction_.durationSeconds());
  }

  // The journal: the extraction is over (how it ended is known) and its volumes are final
  if (journal_.waiting() && extraction_.endReason() != END_NONE && !extraction_.settlePending()) {
    captureJournal();
  }

  // An extraction that ended normally can be used to calibrate the loss: once. Weighed by the scale, the loss is corrected at once
  // with the weight (after the line of the journal is made: the weight goes into it); otherwise the CAL parameter is offered.
  if (extraction_.calibratable() && !extraction_.settlePending() && !calibrationOffered_) {
    calibrationOffered_ = true;
    if (extraction_.weighed()) {
      calibrateByWeight();
    } else {
      screen_.offerCalibration(extraction_.volumeMl());
    }
  }

  // The drop icon blinks until the no-water error is cleared
  screen_.showNoWater(extraction_.hasNoWaterError());
}

// The overpressure safety (PRESSURE_MAX_BAR, asked by the user 2026-12-06): checked on every pass, in every mode (also the steaming
// mode and the cooldown). The pump stops at once and for good (only a reboot clears it), the drop blinks as for the no-water error.
// It goes to the journal: an AUTO extraction through its own line (its end reason), anything else (MANUAL, flush, warm up, cooldown,
// nothing running) through a line made here, with the phase it stopped.
// A reading over the top of the range while the pump runs counts too (asked by the user 2026-12-11): a pressure that jumped over
// what the transducer reads within PRESSURE_MAX_WINDOWS windows would otherwise be only a "fault" and the pump would go on.
void CoffeeMachine::checkPressure(uint32_t now) {
  const bool over = pressure_.overLimit() || (pressure_.saturated() && extraction_.pumpLevel() > 0);
  if (!over || extraction_.pressureLocked()) {
    return;
  }
  const ExtractionState stopped = extraction_.isActive() ? extraction_.state() : EXTRACTION_IDLE;
  const bool autoExtraction = journal_.waiting();   // an AUTO extraction is being recorded: its line comes the usual way

  stopCooldown();
  stopCalibration("overpressure (safety: reboot the machine)");
  extraction_.pressureFault();

  if (!autoExtraction) {
    const uint8_t temperature = (uint8_t)(int)(temperature_.celsius() - screen_.settings().tempOffset);
    journal_.prepare();   // a line or a curve of the last extraction still waiting: written first (the pump is already off)
    journal_.start(now, temperature);
    JournalEntry entry;
    entry.reason = END_OVERPRESSURE;
    entry.weighed = 0;
    entry.phase = stopped;
    entry.target = screen_.settings().volume;
    entry.preinfusion = screen_.settings().usedPreinfusion();
    entry.wait = screen_.settings().usedWait();
    entry.profile = 0;
    entry.pressure = 0;   // no curve worth keeping: the line says what stopped
    entry.duration = (uint8_t)extraction_.durationSeconds();
    entry.inTenths = 0;
    entry.outTenths = 0;
    entry.loss = (uint8_t)constrain(extraction_.loss() + 0.5f, 0.0f, 255.0f);
    entry.cup = 0;
    entry.delay100 = 0;
    entry.tempEnd = temperature;
    entry.slowPass = 0;
    journal_.capture(entry);
  }
}

// The line for the journal of the last extractions (EEPROM, see Journal.h) is made when its values are final, and written by
// writeFlash() when the extraction (its flush) is over: the data flash is never written while the pump may have to stop.
void CoffeeMachine::captureJournal() {
  const Settings &settings = screen_.settings();
  JournalEntry entry;   // the sequence, the temperature at the start and the weight are set by the journal
  entry.reason = extraction_.endReason();
  entry.weighed = extraction_.startedWeighed();
  entry.phase = extraction_.endPhase();
  entry.target = settings.volume;
  entry.preinfusion = settings.usedPreinfusion();
  entry.wait = settings.usedWait();
  entry.profile = profileAt(extractionProfile_).slot;
  entry.pressure = pressure_.present();
  entry.duration = (uint8_t)extraction_.durationSeconds();   // 120 s at most (DURATION_MAX)
  entry.inTenths = (uint16_t)(extraction_.volumeInMl() * 10.0f + 0.5f);
  entry.outTenths = (uint16_t)(extraction_.volumeOutMl() * 10.0f + 0.5f);
  entry.loss = (uint8_t)constrain(extraction_.loss() + 0.5f, 0.0f, 255.0f);
  entry.cup = (uint8_t)extraction_.volumeMl();
  entry.delay100 = (uint8_t)(extraction_.stopDelaySeconds() * 100.0f + 0.5f);
  entry.tempEnd = (uint8_t)(int)(temperature_.celsius() - screen_.settings().tempOffset);
  const uint32_t slowSteps = slowPassUs_ / (SLOW_PASS_STEP_MS * 1000UL);
  entry.slowPass = (uint8_t)(slowSteps < SLOW_PASS_MAX_STEPS ? slowSteps : SLOW_PASS_MAX_STEPS);   // (6 bits)
  journal_.capture(entry);
}

// Nothing that a block operation of the data flash (an erase and a program of 1 KB, some milliseconds) could delay: no extraction,
// flush, warm up or cooldown. The stop of the pump must never wait.
bool CoffeeMachine::flashQuiet() const {
  return !extraction_.isActive() && !cooldown_.active() && !calibration_.active();
}

// The writes to the data flash that are due: ONE block operation at most per pass (the loop never waits for two), and none while the
// extraction is going on or the screen is animating. By priority: the entry of the journal, the learned stop delay, the settings
// (SETTINGS_SAVE_DELAY_MS after the last change, so that a series of changes is written once), the pieces of the curve, then (no
// write) the line "NEWSHOT" for the bridge, which reads the journal again, then the
// cause of this start (BOOT_LOG_WRITE_DELAY_MS after it).
void CoffeeMachine::writeFlash(uint32_t now) {
  if (!flashQuiet() || screen_.animating()) {
    return;
  }

  if (journal_.writePending()) {
    journal_.write();
  } else if (stopDelayPending_) {
    stopDelayPending_ = false;
    store_.saveProfileStopDelay(extractionProfile_, extraction_.flowStopDelaySeconds());   // each profile has its own
  } else if (barLossPending_) {
    barLossPending_ = false;
    store_.saveBarLoss(extractionProfile_, barLoss_);
  } else if (firstDropPending_) {
    saveFirstDrop();
  } else if (scaleStopDelayPending_) {
    scaleStopDelayPending_ = false;
    store_.saveScaleStopDelay(extraction_.scaleStopDelaySeconds());
  } else if (settingsPending_ && (uint32_t)(now - settingsChangedAt_) >= SETTINGS_SAVE_DELAY_MS) {
    settingsPending_ = false;
    store_.save(pendingSettings_);
  } else if (journal_.curvePending()) {
    journal_.stepCurve();
  } else if (journal_.takeChanged()) {   // the line and its curve are in the flash: whoever keeps a copy reads them now
    consoleStart(true);
    consolePrintln("NEWSHOT");
  } else if (bootLogPending() && now >= BOOT_LOG_WRITE_DELAY_MS) {
    bootLogWrite();   // the cause of this start, once the board has run a while (settings/BootLog.h)
  }
}

// The weight entered in CAL is validated: written in the journal (last entry = the extraction CAL was offered for) only if it was
// changed, then the loss is corrected (coffee/LossCalibration). In the settings mode: push of the select button, start button,
// leaving the mode. A weight left as the estimate corrects nothing.
void CoffeeMachine::validateCalibration() {
  if (journal_.writePending()) {
    journal_.write();   // the entry has to be in the journal to receive the weight (no extraction is going on here)
  }
  const bool weightEntered = screen_.calibrationChanged();
  const float cupG = screen_.calibrationWeight();
  if (weightEntered) {
    journal_.setLastCal(screen_.calibrationWeight());
  }

  // Counted from 1 bar: the weight corrects the loss of that count, and the loss since the start stays as it is
  if (extraction_.countedFromPressure()) {
    const float before = barLoss_;
    if (weightEntered) {
      barLoss_ = LossCalibration::byCup(barLoss_, extraction_.netVolumeMl() - extraction_.pressureOffsetMl(), cupG);
    }
    screen_.closeCalibration(weightEntered);
    keepBarLoss(before);
    if (weightEntered) {
      learnFirstDrop(false);
    }
    return;
  }

  if (weightEntered) {
    screen_.setLoss(LossCalibration::byCup(screen_.settings().loss, extraction_.netVolumeMl(), cupG));
  }
  screen_.closeCalibration(weightEntered);
  extraction_.setLossMl(screen_.settings().loss);
}

void CoffeeMachine::keepBarLoss(float before) {
  barLoss_ = (int)(constrain(barLoss_, 0.0f, BAR_LOSS_MAX_ML) * 10.0f + 0.5f) / 10.0f;   // tenths, as it is kept
  if (barLoss_ != before) {
    extraction_.setBarLossMl(barLoss_);
    barLossPending_ = true;
  }
}

// The scale weighed the cup (the volume of the extraction is its weight): the weight goes into the line of the journal (the CAL
// field, as a weighing entered by hand), and the loss of the flow sensors is corrected with it, gently (SCALE_CALIBRATION_GAIN), and
// saved when it changed. Nothing to enter, nothing to validate.
void CoffeeMachine::calibrateByWeight() {
  const uint16_t weight = extraction_.volumeMl();
  journal_.setPendingCal((uint8_t)min(weight, (uint16_t)255));
  if (extraction_.countedFromPressure()) {
    const float before = barLoss_;
    LossCalibration::byWeight(barLoss_, extraction_.netVolumeMl() - extraction_.pressureOffsetMl(), (float)weight);
    keepBarLoss(before);
    learnFirstDrop(true);
    return;
  }

  float loss = screen_.settings().loss;
  if (LossCalibration::byWeight(loss, extraction_.netVolumeMl(), (float)weight)) {
    screen_.setLoss(loss);
    extraction_.setLossMl(loss);
    saveSettings();   // the loss (written by writeFlash() a moment later)
  }
}

// Section 4 of update(): the state of the extraction on the screen; the final values of an extraction are shown once it stopped.
// The weight in the cup against the target; without a recent weight the arc stays
void CoffeeMachine::showWeightArc(uint32_t now) {
  float grams;
  const uint16_t target = screen_.settings().volume;
  if (target > 0 && extraction_.scaleCupGrams(now, grams)) {
    screen_.showArcProgress(grams / target);
  }
}

// The arc of an extraction weighed by the scale (asked by the user 2026-12-05): the pre-infusion (in ml) and the wait each have their
// own circle, an "Auto" pre-infusion has none, and the extraction goes round with the weight the scale gives, the full circle at the
// target. (The pump stops a little before the target: the drops complete the circle, see showExtraction().)
void CoffeeMachine::showWeighedArc(uint32_t now) {
  const ExtractionState state = extraction_.state();
  if (state != lastState_) {
    screen_.clearArc();   // another phase: from the start again
  }

  if (state == EXTRACTION_RUNNING) {
    showWeightArc(now);
  } else {
    const float done = extraction_.preinfusionProgress(now);
    if (done >= 0.0f) {
      screen_.showArcProgress(done);
    }
  }
}

void CoffeeMachine::showExtraction(uint32_t now) {
  // Show the state of the machine; the final values of an extraction are shown once it stopped.
  const bool extracting = extraction_.isActive();
  const bool justStopped = wasExtracting_ && !extracting;
  const bool flushJustEnded = justStopped && lastState_ == EXTRACTION_FLUSHING;
  const bool warmJustEnded = justStopped && lastState_ == EXTRACTION_WARMING;

  // The unit of the volume: "g" while the volume shown is a weight. An extraction (and its result, also during the flush after it):
  // weighed by the scale to its end or not. At rest: the scale is there, so the target is a weight. The warm up counts the water (ml).
  bool grams;
  if (extracting && !extraction_.isFlush()) {
    grams = extraction_.weighed();
  } else if (resultShown_ || (extraction_.isFlush() && resultBeforeFlush_)) {
    grams = extraction_.weighed();
  } else {
    grams = extraction_.scaleReady(now);
  }
  screen_.showVolumeInGrams(grams);
  // While weights arrive the screen is the display of the scale: its weight, to the tenth, as it is (tare it to read the coffee
  // alone), in place of the volume. Except while the target is being set: in the settings mode, and a moment after a turn.
  const bool targetSet = (settingsMode_ && screen_.activeParameter() == PARAMETER_VOLUME) || (int32_t)(targetShownUntil_ - now) > 0;
  // When the scale connects, its battery first, for SCALE_BATTERY_SHOW_MS; and again when it disconnects (no weight any more), the
  // last one received. Not over an extraction nor the settings.
  const bool scaleThere = extraction_.scaleShown(now);
  if (scaleWasThere_ && !scaleThere && scaleBatteryKnown_) {
    scaleBatteryShown_ = true;
    scaleBatteryUntil_ = now + SCALE_BATTERY_SHOW_MS;
  }
  scaleWasThere_ = scaleThere;
  if (scaleBatteryShown_ && (int32_t)(scaleBatteryUntil_ - now) <= 0) {
    scaleBatteryShown_ = false;
  }
  const bool battery = scaleBatteryShown_ && !extracting && !settingsMode_ && !targetSet;
  screen_.showScaleBattery(battery ? (int8_t)scaleBattery_ : ScreenController::NO_BATTERY);
  if (extraction_.scaleShown(now) && !targetSet) {
    const float weight = constrain(extraction_.scaleGrams(), -3000.0f, 3000.0f);
    screen_.showWeight((int16_t)(weight * 10.0f + (weight < 0 ? -0.5f : 0.5f)));
  } else {
    screen_.showWeight(ScreenController::NO_WEIGHT);
  }

  if (flushJustEnded) {
    // End of the flush: what was on the screen comes back (the values of the last extraction for EXTRACTION_RESULT_DISPLAY_MS)
    if (resultBeforeFlush_) {
      screen_.showExtractionProgress(extraction_.volumeMl(), extraction_.durationSeconds());
    } else {
      screen_.showReady();
    }
  } else if (warmJustEnded) {
    screen_.showReady();   // the water of a warm up is not a result to keep on the screen
  } else if (extracting || wasExtracting_) {
    const ExtractionState state = extraction_.state();
    const bool shotPhase = state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT || state == EXTRACTION_RUNNING;
    if (shotPhase && extraction_.weighed()) {
      showWeighedArc(now);
    } else if (shotPhase) {
      screen_.showWaterSent(extraction_.netVolumeMl(), extraction_.waitElapsedSeconds(now), extraction_.waitTotalSeconds(), extraction_.loss());   // the arc around the screen
    } else if (state == EXTRACTION_FLUSHING || state == EXTRACTION_WARMING) {
      screen_.showArcProgress(extraction_.onDemandProgress(now));
    } else if (extraction_.timedProgress(now) >= 0.0f) {
      screen_.showArcProgress(extraction_.timedProgress(now));   // "Time": the arc follows its duration
    }
    switch (extraction_.state()) {
      case EXTRACTION_FLUSHING:
        // The seconds left, the tag FLUSH blinking; the volume field keeps what it showed
        screen_.showFlush(resultBeforeFlush_ ? extraction_.volumeMl() : screen_.settings().volume, extraction_.phaseSecondsLeft(), true);
        break;
      case EXTRACTION_WARMING:
        // The water and the time as in AUTO, the tag WARM blinking
        screen_.showWarm(extraction_.volumeMl(), extraction_.durationSeconds());
        break;
      case EXTRACTION_PREINFUSION:
        // Millilitres left to send, with the "PRE" tag; the duration runs as usual
        screen_.showPreinfusion(extraction_.preinfusionMlLeft(), extraction_.durationSeconds());
        break;
      case EXTRACTION_PREINFUSION_WAIT:
        // Seconds left of the wait, with the "WAIT" tag
        screen_.showPreinfusionWait(extraction_.volumeMl(), extraction_.phaseSecondsLeft());
        break;
      default:
        // Main extraction (AUTO or MANUAL), or final values of an extraction that just stopped
        screen_.showExtractionProgress(extraction_.volumeMl(), extraction_.durationSeconds());
        break;
    }
  }
  // The end, reached or interrupted (extraction, flush, warm up): no arc left on the screen, even while the result stays. Except a
  // weighed extraction stopped in its main phase: its arc goes on filling with the drops, as long as they are measured
  // (asked by the user 2026-12-05).
  if (justStopped) {
    arcOnDrops_ = extraction_.weighed() && extraction_.settlePending();
    if (!arcOnDrops_) {
      screen_.clearArc();
    }
  }
  if (extracting) {
    arcOnDrops_ = false;   // the ring belongs to what has just started
  } else if (arcOnDrops_) {
    if (extraction_.settlePending()) {
      showWeightArc(now);
    } else {
      arcOnDrops_ = false;
      screen_.clearArc();
    }
  }
  wasExtracting_ = extracting;
  if (extracting) {
    lastState_ = extraction_.state();
  }

  // An extraction that ended: its values stay EXTRACTION_RESULT_DISPLAY_MS, then the target volume and 0 s
  // are shown. A new extraction cancels it.
  if (justStopped && !warmJustEnded && (!flushJustEnded || resultBeforeFlush_)) {
    resultShownUntil_ = now + EXTRACTION_RESULT_DISPLAY_MS;
    resultShown_ = true;
  }
  if (resultShown_) {
    if (extracting) {
      resultShown_ = false;
    } else if ((int32_t)(now - resultShownUntil_) >= 0) {
      resultShown_ = false;
      screen_.showReady();
    }
  }
}

// ------------------------------------------------------------
// User actions

// The progress arc while the encoder is held (asked by the user 2026-12-08): from ENCODER_HOLD_ARC_AFTER_MS of hold it fills from 0 to full
// over LONG_PUSH_MS, to enter or to leave the settings mode; it goes at the release or when the long push fires (the driver gives 0
// then). Only when nothing runs: the ring is the one of the extraction, flush and warm up (and of the drops measured after the stop).
// A hold is an action: the settings mode does not time out under it.
void CoffeeMachine::showHoldArc(uint32_t now) {
  const unsigned long held = encoder_.holdProgressMs();
  const bool idle = !extraction_.isActive() && !extraction_.hasNoWaterError() && !extraction_.settlePending() && !arcOnDrops_ &&
                    !steaming_ && !cooldown_.active() && !standby_;
  if (!idle) {
    screen_.dropHoldArc();   // an extraction has taken the ring (or starts with it empty): leave it alone
    return;
  }
  if (held >= ENCODER_HOLD_ARC_AFTER_MS && !screen_.profileScreen()) {   // no long push there (pollEncoder)
    lastActivityAt_ = now;
    screen_.showHoldArc((float)held / (float)LONG_PUSH_MS);
  } else {
    screen_.clearHoldArc();
  }
}

// Reads the turns of the encoder and its pushes: the long one enters and leaves the settings mode, a short one only leaves it, or
// leaves the profile screen with the profile shown (it does nothing elsewhere; the long one does nothing on the profile screen). While the machine is in standby, the first action only wakes it up: it is not handled.
void CoffeeMachine::pollEncoder() {
  byte leftSteps = 0;
  byte rightSteps = 0;
  PushEvent pushEvent = PUSH_NONE;

  if (!encoder_.update(leftSteps, rightSteps, pushEvent)) {
    return;
  }
  const bool push = pushEvent == PUSH_LONG || (pushEvent != PUSH_NONE && (settingsMode_ || screen_.profileScreen()));
  const bool tarePush = pushEvent == PUSH_SHORT && !push;   // elsewhere a short push tares the scale (asked by the user 2026-12-08)
  if (leftSteps == 0 && rightSteps == 0 && !push && !tarePush) {
    return;
  }

  lastActivityAt_ = millis();   // any action wakes the machine up...
  if (standby_) {
    wakeUp();
    return;                     // ...and is not handled
  }

  if (push) {
    if (screen_.profileScreen()) {
      // A short push validates the choice. The long one does nothing there (2026-12-08): a turn stopped half way through a detent
      // looks exactly like a held button (Ga low, Gb high), and it opened the settings mode while a profile was being chosen.
      if (pushEvent != PUSH_LONG) {
        screen_.leaveProfileScreen();
      }
      return;
    }
    toggleSettingsMode();
    return;
  }
  if (tarePush) {
    tareAtRest();
  }

  const int16_t delta = ((int16_t)rightSteps - (int16_t)leftSteps) * ENCODER_STEP;
  if (delta != 0) {
    if (settingsMode_ && !settingsEditing_) {
      navigateSettings(delta);   // settings mode, navigation: the turn moves to another parameter
    } else {
      adjustActiveParameter(delta);
    }
  }
}

// The select button, read on every pass. What a push does depends on the mode:
//   normal: the flush starts at the push itself (no wait for the release). Held LONG_PUSH_MS, or pushed a second time within
//           DOUBLE_PUSH_MS of the release, the flush turns into a warm up (the pump keeps running). A push during a flush or a warm
//           up stops it, and does nothing else.
//   settings mode (long push of the encoder): a push starts the edit of the parameter shown, or validates it, at its release. A
//           second push within DOUBLE_PUSH_MS of that release leaves the mode, like a push of the encoder.
void CoffeeMachine::pollSelectButton() {
  const uint32_t now = millis();
  const ButtonEvent event = selectButton_.update(now);
  if (event == BUTTON_NONE) {
    return;
  }

  if (event == BUTTON_PUSH) {
    const bool second = selectClicked_ && (uint32_t)(now - selectReleasedAt_) < DOUBLE_PUSH_MS;
    selectClicked_ = false;
    selectHold_ = SELECT_NOTHING;
    lastActivityAt_ = now;
    screen_.leaveProfileScreen();   // any action but a turn at rest brings the usual screen back
    if (standby_) {
      wakeUp();   // the first action only wakes the machine
    } else if (settingsMode_) {
      if (second) {
        leaveSettingsMode();   // double push: out of the mode at once, nothing else (no flush)
      } else {
        selectHold_ = SELECT_SETTINGS;
      }
    } else if (second && extraction_.isFlush()) {
      handlePush(PUSH_DOUBLE);
    } else {
      const bool wasActive = extraction_.isActive();
      handlePush(PUSH_SHORT);
      if (!wasActive && extraction_.isFlush()) {
        selectHold_ = SELECT_FLUSH;
      }
    }
  } else if (event == BUTTON_LONG) {
    if (selectHold_ == SELECT_FLUSH && extraction_.isFlush()) {   // (not if the start button stopped it meanwhile)
      selectHold_ = SELECT_NOTHING;
      lastActivityAt_ = now;
      handlePush(PUSH_LONG);
    }
  } else if (selectHold_ == SELECT_SETTINGS) {   // the release of a short push in the settings mode
    selectHold_ = SELECT_NOTHING;
    lastActivityAt_ = now;
    if (settingsMode_) {
      handlePush(PUSH_SHORT);
      selectClicked_ = true;   // a second push may follow
      selectReleasedAt_ = now;
    }
  } else if (selectHold_ == SELECT_FLUSH) {      // the release of the push that started a flush: a second push may follow
    selectHold_ = SELECT_NOTHING;
    selectClicked_ = true;
    selectReleasedAt_ = now;
  }
}

// What each push of the select button does (nothing in the steaming mode and its cooldown).
// CAL set directly over a result: the push validates it first (like any other action), then does what it does (a flush, below).
// Normal mode: short = flush (or stops the flush / warm up), double or long = warm up of the cup.
// Settings mode: short = start the edit of the parameter shown / validate it (toggleEdit()), nothing else (the double push that
// leaves the mode is handled by pollSelectButton()).
void CoffeeMachine::handlePush(PushEvent pushEvent) {
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  if (steaming_ || cooldown_.active()) {
    return;
  }
  if (settingsMode_) {
    if (pushEvent == PUSH_SHORT) {
      toggleEdit();
    }
    return;
  }
  switch (pushEvent) {
    case PUSH_SHORT:
      if (extraction_.isFlush() || extraction_.isWarming()) {
        extraction_.stop(EXTRACTION_FINISHED);
      } else {
        startFlush();
      }
      break;
    case PUSH_DOUBLE:
    case PUSH_LONG:
      startWarm();
      break;
    default:
      break;
  }
}

// Long push of the encoder: into the settings mode, in NAVIGATION on the volume (asked by the user 2026-12-08; it REPLACES the entry that
// blinked the row and the select button as next parameter), and out of it. (Only when nothing runs: not during an extraction, a flush or a warm up) and out of
// it. The volume stays selected at the entry: the row being set blinks in the mode (ScreenController::setSettingsBlink, asked by the
// user 2026-12-06; until then the parameter after the volume was selected to show the mode).
void CoffeeMachine::toggleSettingsMode() {
  if (steaming_ || cooldown_.active()) {
    return;
  }
  if (settingsMode_) {
    leaveSettingsMode();
  } else if (!extraction_.isActive() && !extraction_.hasNoWaterError()) {
    settingsMode_ = true;
    settingsEditing_ = false;   // the navigation: the volume is shown, not blinking
    screen_.selectVolume();
    if (!screen_.volumeAvailable()) {
      screen_.selectNextParameter();   // "Manual" has no volume to set: the first parameter it has
    }
  }
}

void CoffeeMachine::endSettingsMode() {
  settingsMode_ = false;
  settingsEditing_ = false;
  screen_.setSettingsMode(false);   // (the blinking stops with it)
}

// Long push of the encoder or SETTINGS_MODE_TIMEOUT_MS without any action: what was being set is kept, the volume is selected again.
void CoffeeMachine::leaveSettingsMode() {
  endSettingsMode();
  if (screen_.activeParameter() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  screen_.selectVolume();
  saveSettings();
}

bool CoffeeMachine::readyForWater() {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
    return false;
  }
  if (screen_.activeParameter() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  screen_.selectVolume();
  saveSettingsNow();   // before the pump starts: it will not be written while it runs
  return true;
}

void CoffeeMachine::startFlush() {
  if (!readyForWater()) {
    return;
  }
  resultBeforeFlush_ = resultShown_;
  extraction_.startFlush(millis(), screen_.settings().flush);
  if (extraction_.isFlush()) {
    screen_.startFlushArc();   // the arc follows the time of the flush
  }
}

// The warm up replaces a flush that is running (the pump keeps running), or starts when nothing runs. It restarts the counters of the
// water: not while the water of the last stop is still being counted (2 s).
void CoffeeMachine::startWarm() {
  if (extraction_.settlePending() || !(extraction_.isFlush() || readyForWater())) {
    return;
  }
  screen_.withdrawCalibration();
  const bool fromFlush = extraction_.isFlush();
  extraction_.startWarm(millis(), screen_.settings().warm);
  screen_.showExtractionStarted(fromFlush);
}

// A move of the steam switch. Like any action it counts as activity and wakes the machine up; unlike the first push of a
// button, closing it is handled at once (the position of the switch says what is wanted). Opening it leaves the steaming mode,
// and withdraws a request that was still waiting.
void CoffeeMachine::pollSteamSwitch() {
  const uint32_t now = millis();
  const SwitchEvent event = steamSwitch_.update(now);
  if (event == SWITCH_NONE) {
    return;
  }
  lastActivityAt_ = now;
  wakeUp();
  steamAsked_ = (event == SWITCH_CLOSED);
  if (!steamAsked_ && steaming_) {
    leaveSteaming();
  }
}

// The steaming mode starts only when nothing is going on: no extraction (its flush included), its end shown, and the water
// that comes after the stop counted (in the steaming mode the extraction is not updated any more).
void CoffeeMachine::enterSteamingWhenFree(uint32_t now) {
  if (!steamAsked_ || extraction_.isActive() || wasExtracting_ || extraction_.settlePending() || calibration_.active()) {
    return;   // a pressure calibration runs the pump, and the steaming mode no longer updates the flow it watches: it ends first
  }
  steamAsked_ = false;   // once: after the timeout, the switch has to be moved again
  lastActivityAt_ = now;
  enterSteaming();
}

// The steaming mode (the steam switch): the heater regulates the steaming temperature, there is no extraction (it is not
// updated: no volume is read, the start button does nothing), and the screen shows the temperature alone. What was being set
// is validated first (and the mode of the machine stays as it is).
void CoffeeMachine::enterSteaming() {
  endSettingsMode();
  stopCooldown();
  saveSettings();
  steaming_ = true;
  screen_.enterSteaming();
  saveSettings();   // the setpoint of the mode that starts
}

// Back to the brewing through the cooldown: the boiler is at the steaming temperature, far above the brewing one. Cold water goes through it
// and out of the grouphead in pulses until the probe is near the brewing setpoint (see BoilerCooldown.h); it also refills what the steam
// took. The steaming screen stays meanwhile, COOLDOWN in place of STEAM.
void CoffeeMachine::leaveSteaming() {
  saveSettings();
  steaming_ = false;
  resultShown_ = false;
  saveSettings();   // the brewing setpoint
  screen_.leaveSteaming(true);
  cooldown_.begin(millis(), flow_.getVolumeIn());
  updateCooldown(millis());   // already cool (a short steaming): over at once, the pump never starts
}

void CoffeeMachine::updateCooldown(uint32_t now) {
  if (!cooldown_.active()) {
    return;
  }
  lastActivityAt_ = now;
  const float setpoint = screen_.settings().temperature + screen_.settings().tempOffset;
  cooldown_.update(now, flow_.getVolumeIn(), temperature_.isValid(), temperature_.celsius(), setpoint);

  // The valve stays open for the whole cooldown but its last step (closed, the pump on), the pump follows the pulses; both off at the end
  extraction_.setCooldownPump(cooldown_.valveOpen(), cooldown_.pumpOn());

  // One line a second, to tune the COOLDOWN_* values on the machine
  if ((uint32_t)(now - cooldownTraceAt_) >= 1000UL) {
    cooldownTraceAt_ = now;
    DEBUG_PRINT(F("Cooldown probe ")); DEBUG_PRINT(temperature_.celsius()); DEBUG_PRINT(F(" anticipated ")); DEBUG_PRINT(cooldown_.anticipatedC());
    DEBUG_PRINT(F(" recent ml ")); DEBUG_PRINT(cooldown_.recentMl()); DEBUG_PRINT(F(" pump ")); DEBUG_PRINTLN(cooldown_.pumpOn());
  }

  if (!cooldown_.active()) {
    DEBUG_PRINT(F("Cooldown end ")); DEBUG_PRINT((int)cooldown_.end()); DEBUG_PRINT(F(" water ml ")); DEBUG_PRINTLN(cooldown_.waterMl());
    if (cooldown_.end() == COOLDOWN_NO_WATER) {
      extraction_.setNoWaterError();   // the drop blinks until the start button, as after an extraction
    }
    screen_.endCooldown();
  }
}

void CoffeeMachine::stopCooldown() {
  if (cooldown_.active()) {
    cooldown_.stop();
    extraction_.setCooldownPump(false, false);
    screen_.endCooldown();
  }
}

// The end of the standby: the heater works again and the real screen comes back (see ScreenController::leaveStandby()).
void CoffeeMachine::wakeUp() {
  if (standby_) {
    standby_ = false;
    screen_.leaveStandby();
  }
}

// A turn of the encoder changes the selected parameter. During an extraction only the temperature can be changed.
// At rest and over the result of an extraction (outside the settings mode, nothing running, no error) a turn chooses the profile
// (asked by the user 2026-12-06; over the result since 2026-12-08: it ends the display of the result, and CAL is set in the settings
// mode only). The target volume is set in the settings mode only.
void CoffeeMachine::adjustActiveParameter(int16_t delta) {
  if (!settingsMode_ && !extraction_.isActive() && !extraction_.hasNoWaterError() && !steaming_ && !cooldown_.active() &&
      screen_.activeParameter() == PARAMETER_VOLUME) {
    if (extraction_.settlePending()) {
      return;   // the water after the stop is still being counted, for this profile: its result stays
    }
    if (resultShown_) {
      resultShown_ = false;
      screen_.showReady();   // what comes back after the profile screen
    }
    if (screen_.selectProfile(delta)) {
      screen_.withdrawCalibration();   // the weight of that cup must not correct the loss of another profile
      extraction_.setLossMl(screen_.settings().loss);
      saveSettings();   // written a moment after the last turn; the setpoint of this profile is applied
    }
    return;
  }

  // The duration of "Time" is set in the settings mode only: not by a turn over the result (asked by the user 2026-12-07)
  if (!settingsMode_ && screen_.activeParameter() == PARAMETER_VOLUME &&
      profileStyle((uint8_t)screen_.settings().profile) == PROFILE_STYLE_TIME) {
    return;
  }

  // Only the temperature can be changed during an extraction (flush included): the volume and
  // the times are read when it starts
  if (screen_.activeParameter() != PARAMETER_TEMPERATURE && extraction_.isActive()) {
    return;
  }
  if (cooldown_.active()) {
    return;   // the cooldown screen shows the temperature alone: nothing to set there
  }
  if (screen_.activeParameter() == PARAMETER_VOLUME && !extraction_.isActive()) {
    targetShownUntil_ = millis() + WEIGHT_TARGET_SHOW_MS;   // the target is seen, then the weight of the scale comes back
  }
  if (screen_.adjustActiveParameter(delta) && steaming_) {
    saveSettings();   // SteamingTemp is applied to the heater at once and saved when the turning stops
  }
}

// What the start / stop button does while an extraction runs.
void CoffeeMachine::handleExtractionPush() {
  switch (extraction_.state()) {
    case EXTRACTION_ERROR_NO_WATER:
      // No extraction until the error is cleared by the start button
      break;

    case EXTRACTION_PREINFUSION:
    case EXTRACTION_PREINFUSION_WAIT:
    case EXTRACTION_RUNNING:
      // The user ends the extraction: next is the flush (if its time is not 0)
      extraction_.endedBy(END_USER);
      extraction_.finish(millis());
      break;

    case EXTRACTION_MANUAL:
      // MANUAL mode: the second push stops the pump (no flush)
      extraction_.endedBy(END_USER);
      extraction_.stop(EXTRACTION_FINISHED);
      break;

    case EXTRACTION_FLUSHING:
    case EXTRACTION_WARMING:
      // Stopped before its end
      extraction_.stop(EXTRACTION_FINISHED);
      break;

    default:   // IDLE, FINISHED, ERROR: nothing to do here, the extraction is started (the start / stop button does)
      break;
  }
}

// The flow delay of the last extraction, if it was not written yet: before another one is read or written (nothing runs: the pump is off)
void CoffeeMachine::flushStopDelay() {
  if (stopDelayPending_) {
    stopDelayPending_ = false;
    store_.saveProfileStopDelay(extractionProfile_, extraction_.flowStopDelaySeconds());
  }
  if (barLossPending_) {
    barLossPending_ = false;
    store_.saveBarLoss(extractionProfile_, barLoss_);
  }
  if (firstDropPending_) {
    saveFirstDrop();
  }
}

// The first drop learned for the profile of the extraction (coffee/FirstDrop.h): given to the extraction, written once learned
void CoffeeMachine::loadFirstDrop() {
  float delaySeconds, typicalMl;
  store_.loadFirstDrop(extractionProfile_, delaySeconds, typicalMl);
  extraction_.firstDrop().setLearned(delaySeconds, typicalMl);
}

void CoffeeMachine::saveFirstDrop() {
  firstDropPending_ = false;
  const FirstDrop &drop = extraction_.firstDrop();
  store_.saveFirstDrop(extractionProfile_, drop.delaySeconds(), drop.typicalMl());
}

// The values of a profile as they are now: the last extraction's are read where they are (learned and maybe not written yet)
void CoffeeMachine::firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) {
  if (firstDropPending_ && profile == extractionProfile_) {
    delaySeconds = extraction_.firstDrop().delaySeconds();
    typicalMl = extraction_.firstDrop().typicalMl();
  } else {
    store_.loadFirstDrop(profile, delaySeconds, typicalMl);
  }
}

// Would an extraction of this profile, with the settings of `view`, use the first drop? (ShotProfile::countsFirstDrop())
bool CoffeeMachine::usesFirstDrop(const Settings &view, uint8_t profile) {
  if (profileStyle(profile) != PROFILE_STYLE_VOLUME) {
    return false;
  }
  const ShotProfile &source = profileAt(profile);
  return source.menu ? makeMenuProfile(source, view.preinfusion, view.preinfusionWait, 0.0f).countsFirstDrop()
                     : source.countsFirstDrop();
}

// The extraction counted from 1 bar has its weight (weighed: by the scale; else entered in CAL): what it teaches of the first drop,
// after barloss was corrected with the correction this extraction had
void CoffeeMachine::learnFirstDrop(bool weighed) {
  if (extraction_.firstDropUsed() && extraction_.firstDrop().learn(weighed)) {
    firstDropPending_ = true;
  }
}

// Starts the AUTO extraction with the settings as they are, after saving them: what was just set is validated by
// the start (written only if it changed). Used by the start / stop button.
void CoffeeMachine::startExtraction(uint32_t pressTime) {
  const Settings &settings = screen_.settings();
  saveSettingsNow();   // before the pump starts: it will not be written during the extraction
  slowPassUs_ = 0;     // the longest pass with the pump of this extraction (journal)
  journal_.prepare();  // the same for the line and the curve of the previous extraction, if they still wait
  calibrationOffered_ = false;   // the previous extraction can no longer be used to calibrate
  screen_.withdrawCalibration();
  extraction_.setLossMl(settings.loss);
  extraction_.setFlowLimit(settings.usedFlowLimit() / 10.0f);
  extraction_.setPreinfusionPump((uint8_t)settings.preinfusionPump);
  extraction_.setPreinfusionTimeout((uint16_t)settings.preinfusionTimeout);
  extraction_.setFlowLearningGain(settings.flowStopGain / 10.0f);
  extraction_.setScaleLearningGain(settings.scaleStopGain / 10.0f);
  // The profile chosen at rest: the AUTO one (and "Constant Flow") with the pre-infusion, wait and flow limit of the menu, any other as its
  // JSON says (with the target volume of the menu). Each has its own learned stop delay.
  // the delay (and the loss from 1 bar) of the last extraction, not written yet (the pump does not run yet): they would be lost with
  // those of another profile
  flushStopDelay();
  extractionProfile_ = (uint8_t)settings.profile;
  barLoss_ = store_.loadBarLoss(extractionProfile_);
  extraction_.setBarLossMl(barLoss_);
  loadFirstDrop();
  extraction_.setStopDelaySeconds(store_.loadProfileStopDelay(extractionProfile_));
  const ProfileStyle style = profileStyle(extractionProfile_);
  if (style == PROFILE_STYLE_MANUAL) {
    extraction_.startManual(pressTime, makeManualProfile());
  } else if (style == PROFILE_STYLE_TIME) {
    extraction_.startManual(pressTime, makeTimeProfile((uint16_t)settings.timeSeconds));
  } else if (profileAt(extractionProfile_).menu) {
    // The AUTO profile and those marked "menu" ("Constant Flow", "Bloom"): the pre-infusion, wait and flow limit of the settings
    extraction_.start(pressTime, settings.usedPreinfusion(), settings.usedWait(), &profileAt(extractionProfile_));
  } else {
    extraction_.startProfile(pressTime, profileAt(extractionProfile_));
  }
  screen_.showExtractionStarted();
  // The journal gets this extraction when its values are final (not a manual one: "Manual" and "Time" profiles)
  if (extraction_.isActive() && !extraction_.isManual()) {
    journal_.start(pressTime, (uint8_t)(int)(temperature_.celsius() - screen_.settings().tempOffset));
  } else {
    journal_.forget();
  }
}

// The start / stop button (see StartButton.h), read on every pass: the action is taken at the push (not at the release). Like any
// action it wakes the machine up, and that first action is not handled.
void CoffeeMachine::pollStartButton() {
  const uint32_t now = millis();
  if (startButton_.update(now) != BUTTON_PUSH) {
    return;   // a push held longer does nothing more
  }
  lastActivityAt_ = now;
  screen_.leaveProfileScreen();   // any action but a turn at rest brings the usual screen back
  if (standby_) {
    wakeUp();
  } else if (!steaming_) {   // the steaming mode has no extraction
    handleStartButton();
  }
}

// The push of the start / stop button:
//   an extraction waits for water (paused): it goes on;
//   something is running: it is ended (extraction, MANUAL, flush, warm up);
//   after a no-water error: the error is cleared, nothing is started;
//   nothing is running: whatever was being set is kept, the volume is selected again and an extraction starts.
void CoffeeMachine::handleStartButton() {
  if (tareStartPending_) {
    tareStartPending_ = false;   // a second push while the start waits for the tare: nothing starts
    return;
  }
  endSettingsMode();   // the start button leaves the settings mode (what was being set is kept below)
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  // An AUTO / profile extraction that waits for water (the tank was empty): it goes on where it stopped
  if (extraction_.paused()) {
    journal_.skipCurve(extraction_.resume(millis()));
    return;
  }
  if (cooldown_.active()) {   // the push stops the cooldown of the boiler, nothing else
    stopCooldown();
    return;
  }
  switch (extraction_.state()) {
    case EXTRACTION_ERROR_NO_WATER:
      extraction_.clearError();   // the only way to clear it; the next push starts an extraction
      return;

    case EXTRACTION_IDLE:
    case EXTRACTION_FINISHED:
    case EXTRACTION_ERROR:
      break;

    default:
      handleExtractionPush();
      return;
  }
  // The water after the stop of the last extraction is still counted (STOP_SETTLE_MS, SCALE_SETTLE_MS): nothing starts before its line
  // is made for the journal (with its curve, its CAL and its learned stop delay); the user pushes again a moment later.
  if (extraction_.settlePending()) {
    return;
  }

  // The weight that was being entered for CAL (in the settings mode) is validated (the loss is
  // corrected). Every other value is already in the settings, startExtraction() saves them.
  if (screen_.activeParameter() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  screen_.selectVolume();

  // The scale is there and not at 0: it is tared first, and the extraction starts on the tared weight (updateTareStart). Its zero is the
  // weight at the start: a tare that came after it would look like the cup taken away.
  const uint32_t now = millis();
  if (extraction_.scaleReady(now) && fabsf(extraction_.scaleGrams()) >= TARE_ZERO_G) {
    askTare();
    tareStartPending_ = true;
    tareAskedAt_ = now;
    return;
  }
  startExtraction(now);
}

// The bridge (or the phone app) reads the line and tares the scale; nothing comes back but the weights. Nobody reading: dropped.
void CoffeeMachine::askTare() {
  consoleStart(true);   // nothing runs: the pump is off
  consolePrintln("TARE");
}

// Short push of the encoder outside the settings mode and the profile screen: only at rest (the weight of a running extraction, or of
// its drops after the stop, must not jump) and with the scale there.
void CoffeeMachine::tareAtRest() {
  const uint32_t now = millis();
  const bool idle = !extraction_.isActive() && !extraction_.hasNoWaterError() && !extraction_.settlePending() && !arcOnDrops_ &&
                    !steaming_ && !cooldown_.active() && !tareStartPending_;
  if (idle && extraction_.scaleReady(now)) {
    askTare();
  }
}

// The extraction asked by the start button starts on the first weight near 0, or after TARE_WAIT_MAX_MS whatever it reads (a tare
// that never came: the weight at the start is the zero, as without a tare), or at once if the scale went away. Something else that
// started meanwhile (a flush, the steaming mode) cancels it.
void CoffeeMachine::updateTareStart(uint32_t now) {
  if (!tareStartPending_) {
    return;
  }
  if (extraction_.isActive() || steaming_ || standby_ || cooldown_.active()) {
    tareStartPending_ = false;
    return;
  }
  const bool tared = extraction_.scaleReady(now) && fabsf(extraction_.scaleGrams()) < TARE_ZERO_G;
  if (tared || !extraction_.scaleReady(now) || (uint32_t)(now - tareAskedAt_) >= TARE_WAIT_MAX_MS) {
    tareStartPending_ = false;
    startExtraction(now);
  }
}

// Settings mode, navigation (asked by the user 2026-12-08): a turn goes to the next / previous parameter of the cycle, wrapping around (the
// list and the availability are those of the old select button: ParameterEditor::moved()). The parameter is shown in large digits, not
// blinking. Ignored while something runs (extraction, flush, warm up) or after a no-water error.
void CoffeeMachine::navigateSettings(int16_t steps) {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
    return;
  }
  screen_.moveSelection(steps);
}

// Settings mode, push of the select button (at its release): in navigation it starts the edit of the parameter shown (its row blinks, a
// turn changes the value); in edit it validates it and goes back to the navigation on the same parameter. Ignored while something runs.
void CoffeeMachine::toggleEdit() {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
    return;   // the error: ignored until it is cleared by the start button
  }
  if (!settingsEditing_) {
    screen_.settleNavigation();   // the parameter the turns reached is the one on the screen
    settingsEditing_ = true;
    return;
  }
  settingsEditing_ = false;
  if (validateParameter() && screen_.activeParameter() == PARAMETER_CALIBRATION) {
    screen_.selectVolume();   // the weight was not changed: CAL has left the list, the volume is shown
  }
}

// The parameter being edited is validated: written (only if it changed) and applied; the weight entered in CAL corrects the loss, used by the
// next extractions. False when CAL went back to the volume (a weight was entered: CAL is done).
bool CoffeeMachine::validateParameter() {
  if (screen_.activeParameter() == PARAMETER_CALIBRATION) {
    validateCalibration();
    if (screen_.activeParameter() == PARAMETER_VOLUME) {
      saveSettings();
      return false;
    }
  }
  saveSettings();   // the parameter that was edited is validated (written only if it changed)
  return true;
}

// The command s of the serial console (settings/RemoteSettings.h). The list can always be read. A change is refused while
// something runs (extraction, flush, warm up, steaming, cooldown): it is applied and WRITTEN at once, so that "OK" means saved
// (the phone may be unplugged right after, and it is the only power of the board when the machine is off).
void CoffeeMachine::handleSettingsLine(const char *line) {
  char text[32];
  strncpy(text, line, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  const char *name = strtok(text, " ");

  // "@<slot>": the profile the line is about; without it, the one chosen on the machine
  const uint8_t chosen = (uint8_t)screen_.settings().profile;
  uint8_t profile = chosen;
  if (name && name[0] == '@') {
    profile = profileIndexOfSlot((uint8_t)atoi(name + 1));
    if (line[0] != ' ' || name[1] < '0' || name[1] > '7' || name[2] || profileAt(profile).slot != (uint8_t)(name[1] - '0')) {
      consolePrintln("ERR unknown profile");
      return;
    }
    name = strtok(0, " ");
  }
  Settings view = screen_.settings();   // the settings as seen with that profile chosen
  view.switchProfile(profile);

  if (!name) {
    // The stop delays the machine learned come with the list and can be changed: the flow meters (one per profile) and the scale.
    // Nothing is written here (the pump may run): a delay learned and not written yet is read where it waits.
    const bool delayWaits = stopDelayPending_ && profile == extractionProfile_;
    float dropDelay, dropVolume;
    firstDropValues(profile, dropDelay, dropVolume);
    const LearnedDelay delays[] = {
      {"flowstop", delayWaits ? extraction_.flowStopDelaySeconds() : store_.loadProfileStopDelay(profile)},
      {"scalestop", extraction_.scaleStopDelaySeconds()},
      {"barloss", profile == extractionProfile_ ? barLoss_ : store_.loadBarLoss(profile)},
      {"dropdelay", dropDelay < 0.0f ? 0.0f : dropDelay},   // the two of the first drop stay last: left out when not used
      {"dropvolume", dropVolume < 0.0f ? 0.0f : dropVolume},
    };
    const uint8_t count = sizeof(delays) / sizeof(delays[0]) - (usesFirstDrop(view, profile) ? 0 : 2);
    printRemoteSettings(view, delays, count, profileAt(chosen).slot);
    return;
  }
  const char *value = strtok(0, " ");
  if ((line[0] != ' ') || !value || strtok(0, " ")) {
    consolePrintln("ERR syntax: s <name> <value>");
    return;
  }
  if (steaming_ || cooldown_.active() || extraction_.isActive() || wasExtracting_ || extraction_.settlePending()) {
    consolePrintln("ERR busy");
    return;
  }

  if (isDelaySetting(name)) {
    // A stop delay is not in Settings: it is given to the extraction and written to its own place (one block operation)
    float seconds = 0.0f;
    switch (setDelaySetting(name, value, seconds)) {
      case REMOTE_BAD_VALUE:     consolePrintln("ERR bad value");     return;
      case REMOTE_OUT_OF_RANGE:  consolePrintln("ERR out of range");  return;
      default:                   break;
    }
    if (journal_.writePending()) {
      journal_.write();   // the entry first: it was made with the old delay
    }
    if (strcmp(name, "barloss") == 0) {
      // The loss counted from 1 bar of that profile (the one of the last extraction is not written over it)
      flushStopDelay();
      if (profile == extractionProfile_) {
        barLoss_ = seconds;
        extraction_.setBarLossMl(seconds);
      }
      store_.saveBarLoss(profile, seconds);
    } else if (strncmp(name, "drop", 4) == 0) {
      // One of the two values of the first drop of that profile; 0 forgets it
      flushStopDelay();
      float delaySeconds, typicalMl;
      store_.loadFirstDrop(profile, delaySeconds, typicalMl);
      (strcmp(name, "dropdelay") == 0 ? delaySeconds : typicalMl) = seconds > 0.0f ? seconds : -1.0f;
      store_.saveFirstDrop(profile, delaySeconds, typicalMl);
      if (profile == extractionProfile_) {
        extraction_.firstDrop().setLearned(delaySeconds, typicalMl);
      }
    } else if (strcmp(name, "flowstop") == 0) {
      // The delay of that profile; the last extraction's is not written over it
      flushStopDelay();
      if (profile == extractionProfile_) {
        extraction_.setStopDelaySeconds(seconds);
      }
      store_.saveProfileStopDelay(profile, seconds);
    } else {
      extraction_.setScaleStopDelaySeconds(seconds);
      store_.saveScaleStopDelay(seconds);
    }
    printRemoteDelay(name, seconds);
    return;
  }

  switch (setRemoteSetting(view, name, value)) {
    case REMOTE_UNKNOWN_NAME:  consolePrintln("ERR unknown name");  return;
    case REMOTE_BAD_VALUE:     consolePrintln("ERR bad value");     return;
    case REMOTE_OUT_OF_RANGE:  consolePrintln("ERR out of range");  return;
    default:                   break;
  }

  if (journal_.writePending()) {
    journal_.write();   // the entry first: it was made with the old values
  }
  endSettingsMode();       // what was being set on the machine is kept (it is in settings), the volume is selected
  screen_.withdrawCalibration();   // its estimate was made with the old values
  resultShown_ = false;
  const Settings edited = view;
  view.switchProfile(chosen);   // back to the profile of the machine, with the change kept under the one edited
  const Settings &settings = view;
  screen_.applySettings(settings);
  extraction_.setLossMl(settings.loss);
  extraction_.setFlowLearningGain(settings.flowStopGain / 10.0f);
  extraction_.setScaleLearningGain(settings.scaleStopGain / 10.0f);
  saveSettingsNow();           // applies the setpoint (and its offset) too
  store_.saveRemote(screen_.settings());
  if (strcmp(name, "boiler") == 0 && screen_.settings().boiler) {
    lastActivityAt_ = millis();   // the boiler switched on again is an action: it wakes the machine, else nothing would heat
    wakeUp();
  }
  printRemoteSetting(edited, name);
}

// The settings are validated: the temperature is applied to the heater at once, and they are to be written to the EEPROM once the
// user has stopped changing things for SETTINGS_SAVE_DELAY_MS (writeFlash()): a block of the data flash is erased and programmed for
// each write, and the loop waits for it. What is being edited afterwards is not saved with them: the values are copied here.
void CoffeeMachine::saveSettings() {
  pendingSettings_ = screen_.settings();
  settingsPending_ = true;
  settingsChangedAt_ = millis();
  applySetpoint();
}

// The same, written at once: the extraction that starts must not be delayed by a write, and does not allow one.
void CoffeeMachine::saveSettingsNow() {
  settingsPending_ = false;
  store_.save(screen_.settings());   // nothing is written if nothing changed
  applySetpoint();
}

void CoffeeMachine::applySetpoint() {
  const Settings &settings = screen_.settings();
  heater_.setSetpoint((steaming_ ? settings.steamingTemperature : settings.temperature) + settings.tempOffset);
  heater_.setFullPowerBelow(steaming_ ? STEAM_FULL_POWER_BELOW : 0.0);
}

// ------------------------------------------------------------
// The calibration of the pressure (console line "c <step>", pump/PressureCalibration.h, asked by the user 2026-12-06). Only at rest:
// nothing running, no steaming, no error, the transducer read and trusted. The answers are lines "CAL ..." (or "ERR ...").

void CoffeeMachine::handleCalibrationLine(const char *line, uint32_t now) {
  char text[24];
  strncpy(text, line, sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  const char *name = strtok(text, " ");
  const char *value = name ? strtok(0, " ") : 0;
  if (!name) {
    consolePrintln("CAL steps: c zero | c opv | c filter [level] | c stop");
    return;
  }
  if (strcmp(name, "stop") == 0) {
    if (!stopCalibration("asked")) {
      consolePrintln("CAL nothing to stop");
    }
    return;
  }
  if (!pressure_.present()) {
    consolePrintln("ERR no pressure transducer (PRESSURE_SENSOR is off)");
    return;
  }
  if (!pressure_.valid()) {
    consolePrintln("ERR the pressure cannot be trusted (transducer fault)");
    return;
  }
  if (calibration_.active() || steaming_ || cooldown_.active() || extraction_.isActive() || wasExtracting_ ||
      extraction_.settlePending() || extraction_.state() == EXTRACTION_ERROR_NO_WATER || standby_) {
    consolePrintln("ERR busy");
    return;
  }

  if (strcmp(name, "zero") == 0) {
    calibratePressureZero();
    return;
  }
  PressureCalibrationStep step = PRESSURE_CAL_NONE;
  if (strcmp(name, "opv") == 0) step = PRESSURE_CAL_OPV;
  else if (strcmp(name, "filter") == 0) step = PRESSURE_CAL_FILTER;
  if (step == PRESSURE_CAL_NONE) {
    consolePrintln("ERR unknown step");
    return;
  }
  const int level = value ? atoi(value) : 0;
  if (value && (level < PUMP_START_LEVEL || level > PUMP_LEVEL_FULL)) {
    consolePrintln("ERR bad level");
    return;
  }
  lastActivityAt_ = now;   // no standby in the middle of it
  calibration_.start(step, now, flow_.getVolumeIn(), (uint8_t)level);
}

// The transducer reads 0 bar now (the user knows it: the machine at rest, the pressure let out by a flush): the ratio of its filtered
// pressure becomes the zero, kept in the EEPROM. Refused out of 0.4..0.6 V (a pressure left in the circuit, or another transducer).
void CoffeeMachine::calibratePressureZero() {
  const float before = pressure_.zeroRatio();
  const float ratio = before + pressure_.bar() * (PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR);
  char line[96], was[12], now[12], bar[12];
  formatFixed(bar, sizeof(bar), pressure_.bar(), 2);
  if (!(ratio >= PRESSURE_ZERO_MIN_RATIO && ratio <= PRESSURE_ZERO_MAX_RATIO)) {
    snprintf(line, sizeof(line), "ERR zero refused: it reads %s bar, out of 0.4..0.6 V (pressure left in the circuit?)", bar);
    consolePrintln((const char *)line);
    return;
  }
  pressure_.setZeroRatio(ratio);
  store_.savePressureZero(ratio);
  formatFixed(was, sizeof(was), before * 100.0f, 2);   // in % of the 5 V
  formatFixed(now, sizeof(now), ratio * 100.0f, 2);
  snprintf(line, sizeof(line), "CAL ZERO %s %% of 5 V (was %s %%, it read %s bar)", now, was, bar);
  consolePrintln((const char *)line);
}

void CoffeeMachine::updateCalibration(uint32_t now) {
  if (calibration_.active()) {
    calibration_.update(now, pressure_.bar(), pressure_.valid(), flow_.getVolumeIn(), pressure_.windowBar(), pressure_.windows(),
                        flow_.getVolumeOut());
    lastActivityAt_ = now;
  }
  if (calibration_.active()) {
    extraction_.setCalibrationPump(calibration_.valveOpen(), calibration_.pumpLevel());
    calibrating_ = true;
  } else if (calibrating_) {
    extraction_.setCalibrationPump(false, 0);   // the step is over: pump stopped, valve closed (at rest)
    calibrating_ = false;
  }
  if (const char *line = calibration_.takeLine()) {
    consolePrintln(line);
  }
}

bool CoffeeMachine::stopCalibration(const char *why) {
  if (!calibration_.active()) {
    return false;
  }
  calibration_.abort(why);
  extraction_.setCalibrationPump(false, 0);
  calibrating_ = false;
  if (const char *line = calibration_.takeLine()) {
    consolePrintln(line);
  }
  return true;
}
