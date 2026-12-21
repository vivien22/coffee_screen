// CoffeeMachine.cpp: the main update() pass and the handlers of the user actions (encoder, buttons, steam switch).

#include "CoffeeMachine.h"
#include "../Config.h"
#include "../Debug.h"
#include "../volume/LossCalibration.h"
#include "JournalLines.h"
#include "../settings/BootLog.h"
#include "../platform/ConsoleOut.h"
#include "../platform/Platform.h"
#include <math.h>

// screen_ is set up by begin(): its members are not given a value by the constructor
// cppcheck-suppress uninitMemberVar
CoffeeMachine::CoffeeMachine() :
  temperature_(PIN_MAX31865_CS),
  heater_(PIN_HEATER_RELAY),
  extraction_(PIN_PUMP_RELAY, PIN_VALVE_RELAY, flow_, cup_)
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

  settings_ = store_.load();

  panel_.begin(settings_);   // the welcome picture is shown from here, for WELCOME_MS

  // The sensors start while the picture is shown (the probe waits 100 ms): the screen stays dark for less time
  // afterwards. The encoder does not: a push during the picture must not start anything.
  temperature_.begin();
  flow_.begin();
  pressure_.begin();   // its timer interrupt reads the transducer from here
  pressure_.setZeroRatio(store_.loadPressureZero());   // taken by "c zero" (else the nominal 0.5 V)

  heater_.setSetpoint(settings_.temperature + settings_.tempOffset);
  applyCupSettings();
  learning_.begin((uint8_t)settings_.profile);   // the stop delays, barloss and first drop learned

  if (temperature_.isValid()) {
    screen_.showLiveTemperature(millis(), temperature_.celsius() - settings_.tempOffset);
  } else {
    screen_.showTemperatureError();
  }

  screen_.finishWelcome();   // the rest of the time of the picture, then the icons are drawn in the dark
  input_.begin();   // a button held or a switch closed at power-up does nothing
  modes_.noteActivity(millis());
  screen_.update(millis());

  // Everything is drawn (icons, mode letter, the three values): only now does the backlight come on
  screen_.show();
}

// One pass of the main loop, called as often as possible (no delay anywhere). A row of steps, in this order:
//   console, inputs (1), pressure and control (2), dimmer, storage, probe and boiler (3), snapshot, screen (4).
// On the ESP32 each step will become the body of a task (logs/architecture_plan.md); the mechanisms of the R4 (oddPass_, TaskScope,
// PerfScope, platformTrace, the journal sent in pieces) stay until then.
void CoffeeMachine::update() {
  PerfScope pass(PERF_LOOP);   // the time of this pass, console included, until the end of update()
  const uint32_t passStart = micros();

  // The two longest tasks of a pass never share one: the journal goes on (a search of a curve in the data flash, ~29 ms) in the even
  // passes, the screen draws (up to ~26 ms) in the odd ones, while a journal is being sent (else it draws in every pass). A pass lasts
  // well under 1 ms otherwise: either waits that much at most. Both together could have made a pass of ~55 ms, longer than the period
  // of the pump regulation (50 ms).
  oddPass_ = !oddPass_;

  // ----- Console -----
  updateConsole();

  // ----- 1. User actions -----
  const uint32_t now = updateInputs();

  // ----- 2. Pressure, then the extraction and the cooldown (not in the steaming mode: no extraction, no volume is read) -----
  updateControl(now);

  // ----- The pump dimmer -----
  const bool pumpPass = updateDimmer(now, pass);
  commands_.answerRequests(now);   // the commands p, e, h and d of the serial console
  modes_.checkSteamTimeout(now);   // the steaming mode forgotten: back to the brewing, through the cooldown

  // ----- Storage -----
  platformTrace(TRACE_FLASH);
  {
    TaskScope task(TASK_FLASH);
    // the settings, the journal, the learned values and the curves that wait for a quiet moment (settings/StorageScheduler.h)
    // Not in the very pass where the water after the stop is final either: its volume is shown in section 4 (ScreenFeed), and a block
    // written now (~50 ms, the line of the journal is ready) would come before it is drawn. The next pass may write.
    const bool justSettled = snapshot_.settlePending && !extraction_.settlePending();   // (snapshot_: still the one of the last pass)
    // Nor in the pass where a mode has changed (steaming, cooldown, standby): the screen follows in section 4 only, its fade is not in
    // animating() yet
    const bool modeChanged = modes_.steaming() != snapshot_.steaming || modes_.cooldown() != snapshot_.cooldown ||
                             modes_.standby() != snapshot_.standby;
    storage_.run(now, flashQuiet() && !screen_.animating() && !justSettled && !modeChanged);
  }

  // ----- 3. Temperature, standby and heater -----
  updateBoiler(now);

  // What the machine is now, for what shows it (MachineSnapshot.h): the control and the boiler are done for this pass
  takeSnapshot(now);

  // ----- 4. What the screen shows: fed by the snapshot alone (coffee/ScreenFeed.h), then drawn -----
  updateScreen(now);

  perfEndTasks(pumpPass);
  if (pumpPass && (uint32_t)(micros() - passStart) > slowPassUs_) {
    slowPassUs_ = (uint32_t)(micros() - passStart);   // the longest of this extraction: the journal keeps it (captureJournal())
  }
}

// Console step of update(): answers the commands, takes the lines and the weight the phone sent (reads millis() itself).
void CoffeeMachine::updateConsole() {
  platformTrace(TRACE_CONSOLE);
  {
    TaskScope task(TASK_CONSOLE);
    console_.update(journal_.journal(), flashQuiet(), !oddPass_);   // answers a command of the serial line (reads only)
    if (const char *line = console_.takeSettingsLine()) {
      consoleStart(flashQuiet());
      commands_.handleSettingsLine(line);
    }
    if (const char *line = console_.takeCalibrationLine()) {
      consoleStart(flashQuiet());
      commands_.handleCalibrationLine(line, millis());
    }
    if (const char *line = console_.takeValveLine()) {
      consoleStart(flashQuiet());
      handleValveLine(line);
    }
    float grams;
    if (console_.takeWeight(grams)) {
      cup_.sample(grams, millis());   // a weight of the Bluetooth scale, sent by the phone app (volume/Scale.h)
    }
    if (console_.takeBattery(scaleBattery_)) {
      scaleBatteryKnown_ = true;
      feed_.scaleBatteryArrived(millis());   // the scale has just connected: its battery is shown a moment
    }
  }
}

// Dimmer step of update(): the level of the extraction to the dimmer, its fault. Returns pumpPass (the pass counts with the pump on).
bool CoffeeMachine::updateDimmer(uint32_t now, PerfScope &pass) {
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
    modes_.stopCooldown();
    stopCalibration("the pump dimmer does not answer");
    extraction_.pumpFault();   // the dimmer hung: the pump stops, the extraction ends in error (END_DIMMER)
  }
  return pumpPass;
}

// Section 1 of update(). The gestures (coffee/UserInput.h), each handled at once by userEvent(): encoder, its hold, select button, start
// button, steam switch. Done before reading the clock: an action may start an extraction, whose start time must not be later than "now".
uint32_t CoffeeMachine::updateInputs() {
  platformTrace(TRACE_INPUTS);
  {
    TaskScope task(TASK_INPUTS);
    input_.poll(*this);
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

  if (input_.settingsTimedOut(now, modes_.lastActivityAt())) {
    leaveSettingsMode();
  }
  return now;
}

// Section 2 of update(): the pressure and its safety, then the extraction and the cooldown of the boiler (not in the steaming mode), the
// calibration of the pressure.
void CoffeeMachine::updateControl(uint32_t now) {
  {
    TaskScope task(TASK_PRESSURE);
    pressure_.update();   // the windows of 20 ms read since the last pass, filtered
    checkPressure(now);
    commands_.answerPressure();   // the command b of the serial console
  }

  platformTrace(TRACE_EXTRACTION);
  {
    TaskScope task(TASK_EXTRACTION);
    extraction_.setPressure(pressure_.bar(), pressure_.rate(), pressure_.valid());   // the regulation of the pump and the pressure targets
    if (!modes_.steaming()) {
      updateExtraction(now);
      modes_.updateCooldown(now);
    }
    updateCalibration(now);
    updateManualValve();
  }
}

// Section 3 of update(): the probe, then the standby (an extraction wakes the machine), then the heater with what the modes allow.
void CoffeeMachine::updateBoiler(uint32_t now) {
  platformTrace(TRACE_PROBE);
  {
    TaskScope task(TASK_PROBE);
    temperature_.update(now);
  }

  TaskScope heaterTask(TASK_HEATER);
  modes_.updateStandby(now);
  platformTrace(TRACE_HEATER);
  heater_.update(now, temperature_.isValid(), modes_.heating(), temperature_.celsius(), modes_.inflowMlPerSec(), extraction_.waterEnding(),
                 modes_.cooldown());
}

// Section 4 of update(): what the screen shows, from the snapshot, then the drawing of what changed.
void CoffeeMachine::updateScreen(uint32_t now) {
  platformTrace(TRACE_SCREEN);
  {
    TaskScope showTask(TASK_SHOW);
    panel_.followModes(snapshot_);   // first: the screen of the mode, then what it shows
    if (!snapshot_.steaming) {
      feed_.showExtraction(snapshot_);
    }
    if (modes_.enterSteamingWhenFree(now)) {   // here: what ended in this pass has been shown and journalled
      takeSnapshot(now);   // the steaming mode starts: the settings mode was left, and the status shows it in this very pass
      panel_.followModes(snapshot_);
    }
    feed_.showStatus(snapshot_);   // the temperature, the heater, the settings mode, the pressure
  }
  if (oddPass_ || !console_.sendingJournal()) {   // (the journal goes on in the other passes: see update())
    PerfScope drawing(PERF_SCREEN);
    TaskScope task(TASK_SCREEN);
    screen_.update(now);
  }
}


// Section 2 of update(): the extraction (phases, volume, safeties) and what follows from it.
void CoffeeMachine::updateExtraction(uint32_t now) {
  extraction_.update(now, settings_.volume);
  float cupGrams = 0.0f;
  const bool haveWeight = cup_.scaleCupGrams(now, cupGrams);
  // does nothing unless an AUTO extraction is being recorded
  const float bar = pressure_.bar();   // 0 while it cannot be trusted
  if (!extraction_.paused()) {   // no water: the curve does not record the pause
    const float setpointBar = extraction_.pressureSetpoint(now);   // 0 outside a phase that regulates the pressure
    const float celsius = temperature_.celsius() - settings_.tempOffset;
    journal_.record(now, extraction_.liveInMl(), extraction_.liveOutMl(), haveWeight ? &cupGrams : nullptr,
                    pressure_.present() ? &bar : nullptr, extraction_.pumpLevel(), setpointBar > 0.0f ? &setpointBar : nullptr,
                    temperature_.isValid() ? &celsius : nullptr, heater_.dutyPercent());
  }

  // The delays of the stop before the target that were learned: kept for the next extractions (written by storage_)
  learning_.update();

  // The journal: the extraction is over (how it ended is known) and its volumes are final
  if (journal_.waiting() && extraction_.endReason() != END_NONE && !extraction_.settlePending()) {
    captureJournal();
  }

  // An extraction that ended normally can be used to calibrate the loss: once. Weighed by the scale, the loss is corrected at once
  // with the weight (after the line of the journal is made: the weight goes into it); otherwise the CAL parameter is offered.
  if (learning_.calibrationDue()) {
    if (extraction_.weighed()) {
      calibrateByWeight();
    } else {
      editor_.offerCalibration(extraction_.volumeMl());
    }
  }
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

  modes_.stopCooldown();
  stopCalibration("overpressure (safety: reboot the machine)");
  extraction_.pressureFault();

  if (!autoExtraction) {
    const uint8_t temperature = (uint8_t)(int)(temperature_.celsius() - settings_.tempOffset);
    journal_.prepare();   // a line or a curve of the last extraction still waiting: written first (the pump is already off)
    journal_.start(now, temperature);
    journal_.capture(overpressureLine(settings_, stopped, (uint8_t)extraction_.durationSeconds(), extraction_.loss(), temperature));
  }
}

// The line for the journal of the last extractions (EEPROM, see Journal.h) is made when its values are final, and written by
// storage_ when the extraction (its flush) is over: the data flash is never written while the pump may have to stop.
void CoffeeMachine::captureJournal() {
  ExtractionLineValues v;
  v.reason = extraction_.endReason();
  v.weighed = cup_.startedWeighed();
  v.phase = extraction_.endPhase();
  v.profileSlot = profileAt(learning_.profile()).slot;
  v.pressureRead = pressure_.present();
  v.durationSeconds = (uint8_t)extraction_.durationSeconds();
  v.inMl = extraction_.volumeInMl();
  v.outMl = extraction_.volumeOutMl();
  v.lossMl = extraction_.loss();
  v.cupMl = extraction_.volumeMl();
  v.stopDelaySeconds = cup_.stopDelaySeconds();
  v.tempEnd = (uint8_t)(int)(temperature_.celsius() - settings_.tempOffset);
  v.slowPassUs = slowPassUs_;
  journal_.capture(extractionLine(startSettings_, v));
}

// Nothing that a block operation of the data flash (an erase and a program of 1 KB, some milliseconds) could delay: no extraction,
// flush, warm up or cooldown. The stop of the pump must never wait.
bool CoffeeMachine::flashQuiet() const {
  return !extraction_.isActive() && !modes_.cooldown() && !calibration_.active();
}

// The weight entered in CAL is validated: written in the journal (last entry = the extraction CAL was offered for) only if it was
// changed, then the loss is corrected (volume/LossCalibration). In the settings mode: push of the select button, start button,
// leaving the mode. A weight left as the estimate corrects nothing.
void CoffeeMachine::validateCalibration() {
  if (journal_.writePending()) {
    journal_.write();   // the entry has to be in the journal to receive the weight (no extraction is going on here)
  }
  const bool weightEntered = editor_.calibrationChanged();
  const float cupG = (uint8_t)editor_.calibrationValue();
  if (weightEntered) {
    journal_.setLastCal((uint8_t)editor_.calibrationValue());
  }

  // Counted from 1 bar: the weight corrects the loss of that count (barloss, learning_), and the loss since the start stays as it is
  if (cup_.countedFromPressure()) {
    learning_.learnFromCal(weightEntered, cupG);
    panel_.closeCalibration(weightEntered);
    return;
  }

  if (weightEntered) {
    correctLoss(LossCalibration::byCup(settings_.loss, extraction_.netVolumeMl(), cupG));
  }
  panel_.closeCalibration(weightEntered);
  cup_.setLossMl(settings_.loss);
}

// The scale weighed the cup (the volume of the extraction is its weight): the weight goes into the line of the journal (the CAL
// field, as a weighing entered by hand), and the loss of the flow sensors is corrected with it, gently (SCALE_CALIBRATION_GAIN), and
// saved when it changed. Nothing to enter, nothing to validate.
void CoffeeMachine::calibrateByWeight() {
  const uint16_t weight = extraction_.volumeMl();
  journal_.setPendingCal((uint8_t)min(weight, (uint16_t)255));
  if (cup_.countedFromPressure()) {
    learning_.learnFromWeight((float)weight);   // barloss and the first drop
    return;
  }

  float loss = settings_.loss;
  if (LossCalibration::byWeight(loss, extraction_.netVolumeMl(), (float)weight)) {
    correctLoss(loss);
    cup_.setLossMl(loss);
    storage_.saveSettings();   // the loss alone (written a moment later): not saveSettings(), a value being edited is not validated by it
  }
}

// The loss corrected by a weighing (CAL or the scale): the one value that goes to the settings in force without going through the draft.
// The draft gets it too, or its next validation would bring the old loss back.
void CoffeeMachine::correctLoss(float loss) {
  settings_.loss = loss;
  editor_.setLoss(loss);
}

// End of section 3 of update(): what the machine is in this pass, read once from its modules (MachineSnapshot.h). It only reads:
// nothing of the machine changes here.
void CoffeeMachine::takeSnapshot(uint32_t now) {
  MachineSnapshot &s = snapshot_;
  s.at = now;

  s.temperatureValid = temperature_.isValid();
  s.celsius = temperature_.celsius() - settings_.tempOffset;
  s.heaterOn = heater_.isOn();

  s.pressurePresent = pressure_.present();
  s.pressureValid = pressure_.valid();
  s.bar = pressure_.bar();

  const ExtractionState state = extraction_.state();
  s.state = state;
  s.active = extraction_.isActive();
  s.weighed = extraction_.weighed();
  s.settlePending = extraction_.settlePending();
  s.noWaterError = extraction_.hasNoWaterError();
  s.volumeMl = extraction_.volumeMl();
  s.durationSeconds = extraction_.durationSeconds();
  s.phaseSecondsLeft = extraction_.phaseSecondsLeft();
  s.preinfusionMlLeft = extraction_.preinfusionMlLeft();
  s.netVolumeMl = extraction_.netVolumeMl();
  s.lossMl = extraction_.loss();
  s.waitElapsedSeconds = extraction_.waitElapsedSeconds(now);
  s.waitTotalSeconds = extraction_.waitTotalSeconds();
  // One arc per phase: each of these is -1 (or 0) outside its own phases, so only the one of the phase that runs is asked
  if (state == EXTRACTION_PREINFUSION || state == EXTRACTION_PREINFUSION_WAIT) {
    s.phaseProgress = extraction_.preinfusionProgress(now);
  } else if (state == EXTRACTION_FLUSHING || state == EXTRACTION_WARMING) {
    s.phaseProgress = extraction_.onDemandProgress(now);
  } else {
    s.phaseProgress = extraction_.timedProgress(now);   // -1 but in "Time"
  }

  s.scaleReady = cup_.scaleReady(now);
  s.scaleShown = cup_.scaleShown(now);
  s.scaleGrams = cup_.scaleGrams();
  s.cupWeighed = cup_.scaleCupGrams(now, s.cupGrams);
  if (!s.cupWeighed) {
    s.cupGrams = 0.0f;
  }
  s.scaleBattery = scaleBattery_;
  s.scaleBatteryKnown = scaleBatteryKnown_;

  s.steaming = modes_.steaming();
  s.cooldown = modes_.cooldown();
  s.standby = modes_.standby();
  s.screenOff = modes_.screenOff();
  s.settingsMode = input_.settingsMode();
  s.settingsEditing = input_.editing();
}

// ------------------------------------------------------------
// User actions

// What each gesture does (coffee/UserInput.h reads them, in the order of the pass). Every event but the hold of the encoder is an
// action: it counts as activity (the standby and the timeout of the settings mode start again), before it does its work.
void CoffeeMachine::userEvent(const UserEvent &event) {
  if (event.type == USER_ENCODER_HOLD) {
    showHoldArc(event.at, (unsigned long)event.value);
    return;
  }
  modes_.noteActivity(event.at);

  switch (event.type) {
    case USER_WAKE:
      modes_.wakeUp();   // the first action only wakes the machine
      break;
    case USER_BUTTON:
      screen_.leaveProfileScreen();   // any action but a turn at rest brings the usual screen back
      break;
    case USER_PROFILE_CHOSEN:
      screen_.leaveProfileScreen();   // the profile shown is the one chosen
      break;
    case USER_SETTINGS_TOGGLE:
      toggleSettingsMode();
      break;
    case USER_SETTINGS_LEAVE:
      leaveSettingsMode();
      break;
    case USER_TARE:
      tareAtRest();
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
    case USER_SELECT_WARM:
      handlePush(PUSH_LONG);   // (a double push does the same)
      break;
    case USER_START:
      if (!modes_.steaming()) {   // the steaming mode has no extraction
        handleStartButton();
      }
      break;
    case USER_STEAM_ON:
    case USER_STEAM_OFF:
      modes_.steamSwitched(event.type == USER_STEAM_ON);
      break;
    default:   // USER_ACTIVITY: nothing more
      break;
  }
}

// The progress arc while the encoder is held (asked by the user 2026-12-08): from ENCODER_HOLD_ARC_AFTER_MS of hold it fills from 0 to full
// over LONG_PUSH_MS, to enter or to leave the settings mode; it goes at the release or when the long push fires (the driver gives 0
// then). Only when nothing runs: the ring is the one of the extraction, flush and warm up (and of the drops measured after the stop:
// settlePending()).
// A hold is an action: the settings mode does not time out under it.
void CoffeeMachine::showHoldArc(uint32_t now, unsigned long held) {
  const bool idle = !extraction_.isActive() && !extraction_.hasNoWaterError() && !extraction_.settlePending() &&
                    !modes_.steaming() && !modes_.cooldown() && !modes_.standby();
  if (!idle) {
    screen_.dropHoldArc();   // an extraction has taken the ring (or starts with it empty): leave it alone
    return;
  }
  if (held >= ENCODER_HOLD_ARC_AFTER_MS && !screen_.profileScreen()) {   // no long push there (UserInput::pollEncoder)
    modes_.noteActivity(now);
    screen_.showHoldArc((float)held / (float)LONG_PUSH_MS);
  } else {
    screen_.clearHoldArc();
  }
}

// What each push of the select button does (nothing in the steaming mode and its cooldown).
// CAL set directly over a result: the push validates it first (like any other action), then does what it does (a flush, below).
// Normal mode: short = flush (or stops the flush / warm up), double or long = warm up of the cup.
// Settings mode: short = start the edit of the parameter shown / validate it (toggleEdit()), nothing else (the double push that
// leaves the mode is handled by UserInput::pollSelectButton()).
void CoffeeMachine::handlePush(PushEvent pushEvent) {
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  if (modes_.steaming() || modes_.cooldown()) {
    return;
  }
  if (input_.settingsMode()) {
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
  if (modes_.steaming() || modes_.cooldown()) {
    return;
  }
  if (input_.settingsMode()) {
    leaveSettingsMode();
  } else if (!extraction_.isActive() && !extraction_.hasNoWaterError()) {
    input_.enterSettingsMode();   // the navigation: the volume is shown, not blinking
    panel_.selectVolume();
    if (!editor_.volumeAvailable()) {
      panel_.selectNextParameter();   // "Manual" has no volume to set: the first parameter it has
    }
  }
}

void CoffeeMachine::endSettingsMode() {
  input_.endSettingsMode();
  screen_.setSettingsMode(false);   // (the blinking stops with it)
}

// Long push of the encoder or SETTINGS_MODE_TIMEOUT_MS without any action: what was being set is kept, the volume is selected again.
void CoffeeMachine::leaveSettingsMode() {
  endSettingsMode();
  if (editor_.active() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  panel_.selectVolume();
  saveSettings();
}

bool CoffeeMachine::readyForWater() {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
    return false;
  }
  if (editor_.active() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  panel_.selectVolume();
  saveSettingsNow();   // before the pump starts: it will not be written while it runs
  return true;
}

void CoffeeMachine::startFlush() {
  if (!readyForWater()) {
    return;
  }
  feed_.flushStarted();   // the result on the screen comes back at the end of the flush
  extraction_.startFlush(millis(), settings_.flush);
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
  editor_.withdrawCalibration();
  const bool fromFlush = extraction_.isFlush();
  extraction_.startWarm(millis(), settings_.warm);
  screen_.showExtractionStarted(fromFlush);
}

// A turn of the encoder changes the selected parameter. During an extraction only the temperature can be changed.
// At rest and over the result of an extraction (outside the settings mode, nothing running, no error) a turn chooses the profile
// (asked by the user 2026-12-06; over the result since 2026-12-08: it ends the display of the result, and CAL is set in the settings
// mode only). The target volume is set in the settings mode only.
void CoffeeMachine::adjustActiveParameter(int16_t delta) {
  if (!input_.settingsMode() && !extraction_.isActive() && !extraction_.hasNoWaterError() && !modes_.steaming() && !modes_.cooldown() &&
      editor_.active() == PARAMETER_VOLUME) {
    if (extraction_.settlePending()) {
      return;   // the water after the stop is still being counted, for this profile: its result stays
    }
    if (feed_.dropResult()) {
      screen_.showReady();   // what comes back after the profile screen
    }
    if (panel_.selectProfile(delta)) {
      editor_.withdrawCalibration();   // the weight of that cup must not correct the loss of another profile
      saveSettings();   // written a moment after the last turn; the setpoint of this profile is applied
      cup_.setLossMl(settings_.loss);   // after saveSettings(): the loss of this profile is in force from there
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
  if (editor_.active() != PARAMETER_TEMPERATURE && extraction_.isActive()) {
    return;
  }
  if (modes_.cooldown()) {
    return;   // the cooldown screen shows the temperature alone: nothing to set there
  }
  if (editor_.active() == PARAMETER_VOLUME && !extraction_.isActive()) {
    feed_.targetTurned(millis());   // the target is seen, then the weight of the scale comes back
  }
  if (panel_.adjustActiveParameter(delta) && modes_.steaming()) {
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

// Starts the AUTO extraction with the settings as they are, after saving them: what was just set is validated by
// the start (written only if it changed). Used by the start / stop button.
void CoffeeMachine::startExtraction(uint32_t pressTime) {
  saveSettingsNow();   // before the pump starts: it will not be written during the extraction
  const Settings &settings = settings_;
  slowPassUs_ = 0;     // the longest pass with the pump of this extraction (journal)
  startSettings_ = StartSettings(settings);   // for its line of the journal, made after the stop
  journal_.prepare();  // the same for the line and the curve of the previous extraction, if they still wait
  editor_.withdrawCalibration();   // the previous extraction can no longer be used to calibrate (learning_.prepare() below too)
  applyCupSettings();
  extraction_.setFlowLimit(settings.usedFlowLimit() / 10.0f);
  extraction_.setPreinfusionPump((uint8_t)settings.preinfusionPump);
  extraction_.setPreinfusionTimeout((uint16_t)settings.preinfusionTimeout);
  // The profile chosen at rest: the AUTO one (and "Constant Flow") with the pre-infusion, wait and flow limit of the menu, any other as its
  // JSON says (with the target volume of the menu). Each has its own learned stop delay, barloss and first drop: those of the last
  // extraction not written yet are written first (the pump does not run yet), then this profile's are given to the extraction.
  const uint8_t profile = (uint8_t)settings.profile;
  learning_.prepare(profile);
  const ProfileStyle style = profileStyle(profile);
  if (style == PROFILE_STYLE_MANUAL) {
    extraction_.startManual(pressTime, makeManualProfile());
  } else if (style == PROFILE_STYLE_TIME) {
    extraction_.startManual(pressTime, makeTimeProfile((uint16_t)settings.timeSeconds));
  } else if (profileAt(profile).menu) {
    // The AUTO profile and those marked "menu" ("Constant Flow", "Bloom"): the pre-infusion, wait and flow limit of the settings
    extraction_.start(pressTime, settings.usedPreinfusion(), settings.usedWait(), &profileAt(profile));
  } else {
    extraction_.startProfile(pressTime, profileAt(profile));
  }
  screen_.showExtractionStarted();
  // The journal gets this extraction when its values are final (not a manual one: "Manual" and "Time" profiles)
  if (extraction_.isActive() && !extraction_.isManual()) {
    journal_.start(pressTime, (uint8_t)(int)(temperature_.celsius() - settings_.tempOffset));
  } else {
    journal_.forget();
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
  // The start button leaves the settings mode, and what was being set is validated, whatever the push does next (a start refused below
  // too): the screen must not show a value that is not in force
  const bool wasSetting = input_.settingsMode();
  endSettingsMode();
  if (wasSetting) {
    saveSettings();
  }
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  // An AUTO / profile extraction that waits for water (the tank was empty): it goes on where it stopped
  if (extraction_.paused()) {
    journal_.skipCurve(extraction_.resume(millis()));
    return;
  }
  if (modes_.cooldown()) {   // the push stops the cooldown of the boiler, nothing else
    modes_.stopCooldown();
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
  // corrected). Every other value is validated by startExtraction().
  if (editor_.active() == PARAMETER_CALIBRATION) {
    validateCalibration();
  }
  panel_.selectVolume();

  // The scale is there and not at 0: it is tared first, and the extraction starts on the tared weight (updateTareStart). Its zero is the
  // weight at the start: a tare that came after it would look like the cup taken away.
  const uint32_t now = millis();
  if (cup_.scaleReady(now) && fabsf(cup_.scaleGrams()) >= TARE_ZERO_G) {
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
  const bool idle = !extraction_.isActive() && !extraction_.hasNoWaterError() && !extraction_.settlePending() &&
                    !modes_.steaming() && !modes_.cooldown() && !tareStartPending_;
  if (idle && cup_.scaleReady(now)) {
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
  if (extraction_.isActive() || modes_.steaming() || modes_.standby() || modes_.cooldown()) {
    tareStartPending_ = false;
    return;
  }
  const bool tared = cup_.scaleReady(now) && fabsf(cup_.scaleGrams()) < TARE_ZERO_G;
  if (tared || !cup_.scaleReady(now) || (uint32_t)(now - tareAskedAt_) >= TARE_WAIT_MAX_MS) {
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
  panel_.moveSelection(steps);
}

// Settings mode, push of the select button (at its release): in navigation it starts the edit of the parameter shown (its row blinks, a
// turn changes the value); in edit it validates it and goes back to the navigation on the same parameter. Ignored while something runs.
void CoffeeMachine::toggleEdit() {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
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

// The parameter being edited is validated: written (only if it changed) and applied; the weight entered in CAL corrects the loss, used by the
// next extractions. False when CAL went back to the volume (a weight was entered: CAL is done).
bool CoffeeMachine::validateParameter() {
  if (editor_.active() == PARAMETER_CALIBRATION) {
    validateCalibration();
    if (editor_.active() == PARAMETER_VOLUME) {
      saveSettings();
      return false;
    }
  }
  saveSettings();   // the parameter that was edited is validated (written only if it changed)
  return true;
}

// ------------------------------------------------------------
// What the serial console asks of the machine (console/ConsoleCommands.h, ConsoleHost).

// Something runs, or has just ended (it ran in the last snapshot: its end is not published yet, so not shown): nothing may be changed
// from the console.
bool CoffeeMachine::busy() const {
  return modes_.steaming() || modes_.cooldown() || extraction_.isActive() || snapshot_.active || extraction_.settlePending();
}

// What the cup counter takes from the settings: the loss and the gains of the learned stop delays (tenths in the settings). Given at the
// start of the machine, at the start of an extraction (a gain changed in the menu counts from the next start) and after a phone change.
// The other places that correct the loss (CAL, weight, menu) give the loss alone on purpose: the gains must not apply earlier.
void CoffeeMachine::applyCupSettings() {
  const Settings &settings = settings_;
  cup_.setLossMl(settings.loss);
  cup_.setFlowLearningGain(settings.flowStopGain / 10.0f);
  cup_.setScaleLearningGain(settings.scaleStopGain / 10.0f);
}

// Settings changed from the console: applied and WRITTEN at once. boilerSwitched: the change was the one of the boiler.
void CoffeeMachine::applyRemoteSettings(const Settings &settings, bool boilerSwitched) {
  endSettingsMode();       // what was being set on the machine is kept (it is in settings), the volume is selected
  editor_.withdrawCalibration();   // its estimate was made with the old values
  feed_.dropResult();
  settings_ = settings;
  panel_.applySettings(settings);   // (the draft too)
  applyCupSettings();
  saveSettingsNow();           // applies the setpoint (and its offset) too
  store_.saveRemote(settings_);
  if (boilerSwitched && settings_.boiler) {
    modes_.noteActivity(millis());   // the boiler switched on again is an action: it wakes the machine, else nothing would heat
    modes_.wakeUp();
  }
}

// The settings are validated: the draft (editor_) becomes the settings in force (settings_), here and in saveSettingsNow() only. The
// temperature is applied to the heater at once, and they are to be written to the EEPROM once the user has stopped changing things for
// SETTINGS_SAVE_DELAY_MS (storage_): a block of the data flash is erased and programmed for each write, and the loop waits for it.
// What is being edited afterwards is not saved with them: it is in the draft only.
void CoffeeMachine::saveSettings() {
  settings_ = editor_.settings();
  storage_.saveSettings();
  applySetpoint();
}

// The same, written at once: the extraction that starts must not be delayed by a write, and does not allow one.
void CoffeeMachine::saveSettingsNow() {
  settings_ = editor_.settings();
  storage_.saveSettingsNow();
  applySetpoint();
}

void CoffeeMachine::applySetpoint() {
  const Settings &settings = settings_;
  heater_.setSetpoint((modes_.steaming() ? settings.steamingTemperature : settings.temperature) + settings.tempOffset);
  heater_.setFullPowerBelow(modes_.steaming() ? STEAM_FULL_POWER_BELOW : 0.0);
}

void CoffeeMachine::updateCalibration(uint32_t now) {
  if (calibration_.active()) {
    calibration_.update(now, pressure_.bar(), pressure_.valid(), flow_.getVolumeIn(), pressure_.windowBar(), pressure_.windows(),
                        flow_.getVolumeOut());
    modes_.noteActivity(now);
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

// Console line o: "o 1" opens the valve, "o 0" closes it. Refused when anything runs (the pump or the valve belong to it).
void CoffeeMachine::handleValveLine(const char *line) {
  while (*line == ' ') {
    line++;
  }
  const bool open = (*line == '1' || *line == 'o' || *line == 'O');
  const bool close = (*line == '0' || *line == 'c' || *line == 'C');
  if (!open && !close) {
    consolePrintln("VALVE ? (o 1 opens, o 0 closes)");
    return;
  }
  if (close) {
    if (manualValve_) {
      manualValve_ = false;
      extraction_.setValveByHand(false);
    }
  } else if (!busy() && !calibration_.active() && !modes_.cooldown() && !extraction_.pressureLocked()) {
    manualValve_ = true;
    extraction_.setValveByHand(true);
  } else {
    consolePrintln("VALVE refused (busy)");
    return;
  }
  consolePrintln(manualValve_ ? "VALVE open" : "VALVE closed");
}

// The valve held open by hand is taken back when something starts (it sets the valve for itself) or after an overpressure. The steaming
// mode does not touch the valve: it is closed here, once (the extraction, the calibration and the cooldown own the valve and the pump).
void CoffeeMachine::updateManualValve() {
  if (manualValve_ && (busy() || calibration_.active() || modes_.cooldown() || extraction_.pressureLocked())) {
    manualValve_ = false;
    if (modes_.steaming() && !calibration_.active() && !modes_.cooldown() && !extraction_.pressureLocked()) {
      extraction_.setValveByHand(false);
    }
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
