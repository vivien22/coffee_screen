// CoffeeMachine.cpp: the main update() pass, and what the user (MachineRequests) and the console (ConsoleHost) ask of the control.

#include "CoffeeMachine.h"
#include "../config/Config.h"
#include "../config/Debug.h"
#include "../volume/LossCalibration.h"
#include "../control/JournalLines.h"
#include "../storage/BootLog.h"
#include "../platform/ConsoleOut.h"
#include "../platform/Platform.h"
#include <math.h>

// The screen (in ui_) is set up by begin(): its members are not given a value by the constructor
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

  ui_.begin(settings_);   // the welcome picture is shown from here, for WELCOME_MS

  // The sensors start while the picture is shown (the probe waits 100 ms): the screen stays dark for less time
  // afterwards. The encoder does not: a push during the picture must not start anything.
  temperature_.begin();
  flow_.begin();
  pressure_.begin();   // its timer interrupt reads the transducer from here
  pressure_.setZeroRatio(store_.loadPressureZero());   // taken by "c zero" (else the nominal 0.5 V)

  heater_.setSetpoint(settings_.temperature + settings_.tempOffset);
  applyCupSettings();
  learning_.begin((uint8_t)settings_.profile);   // the stop delays, barloss and first drop learned

  takeSnapshot(millis());   // what the first screen shows, and what the gestures of the first pass are judged on
  ui_.showFirstScreen();
  modes_.noteActivity(millis());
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
    // the settings, the journal, the learned values and the curves that wait for a quiet moment (storage/StorageScheduler.h)
    // Not in the very pass where the water after the stop is final either: its volume is shown in section 4 (ScreenFeed), and a block
    // written now (~50 ms, the line of the journal is ready) would come before it is drawn. The next pass may write.
    const bool justSettled = snapshot_.settlePending && !extraction_.settlePending();   // (snapshot_: still the one of the last pass)
    // Nor in the pass where a mode has changed (steaming, cooldown, standby): the screen follows in section 4 only, its fade is not in
    // animating() yet
    const bool modeChanged = modes_.steaming() != snapshot_.steaming || modes_.cooldown() != snapshot_.cooldown ||
                             modes_.standby() != snapshot_.standby;
    storage_.run(now, flashQuiet() && !ui_.animating() && !justSettled && !modeChanged);
  }

  // ----- 3. Temperature, standby and heater -----
  updateBoiler(now);

  // What the machine is now, for what shows it (MachineSnapshot.h): the control and the boiler are done for this pass
  takeSnapshot(now);

  // ----- 4. What the screen shows: fed by the snapshot alone (ui/UserInterface.h), then drawn -----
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
      commands_.handleValveLine(line);
    }
    float grams;
    if (console_.takeWeight(grams)) {
      cup_.sample(grams, millis());   // a weight of the Bluetooth scale, sent by the phone app (volume/Scale.h)
    }
    if (console_.takeBattery(scaleBattery_)) {
      scaleBatteryKnown_ = true;
      scaleBatteryLines_++;           // the scale has just connected: the interface sees the count change in the snapshot of this
      scaleBatteryAt_ = millis();     // pass, and shows the battery a moment from that time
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

// Section 1 of update(). The gestures (ui/UserInterface.h), judged on the snapshot of the last pass; what they ask of the control is
// done at once (the requests, below): encoder, its hold, select button, start button, steam switch. Done before reading the clock: an
// action may start an extraction, whose start time must not be later than "now".
uint32_t CoffeeMachine::updateInputs() {
  platformTrace(TRACE_INPUTS);
  {
    TaskScope task(TASK_INPUTS);
    ui_.pollInputs();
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

  ui_.checkSettingsTimeout(now);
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
    ui_.showMachine();
    if (modes_.enterSteamingWhenFree(now)) {   // here: what ended in this pass has been shown and journalled
      takeSnapshot(now);   // the steaming mode starts: the settings mode is left, and the status shows it in this very pass
      ui_.followMachine();
    }
    ui_.showStatus();   // the temperature, the heater, the settings mode, the pressure
  }
  if (oddPass_ || !console_.sendingJournal()) {   // (the journal goes on in the other passes: see update())
    PerfScope drawing(PERF_SCREEN);
    TaskScope task(TASK_SCREEN);
    ui_.draw(now);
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
      calOffered_ = true;   // (the interface sees it in the snapshot)
      calEstimateMl_ = extraction_.volumeMl();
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

// CAL is over (validated in the settings mode, by the start button or when the mode is left). A weight that was entered is written in the
// journal (last entry = the extraction CAL was offered for), then the loss is corrected with it (volume/LossCalibration). A weight left
// as the estimate corrects nothing. The settings are not saved here: the interface validates them right after (settingsValidated()).
// Decided on the REAL state, whatever the interface believed: a weight is taken only while CAL is offered and no water runs. Otherwise
// the extraction it was entered for is no longer the last one (another started, another profile, settings replaced), and its weight would
// correct the loss against the net volume of another extraction, go into another line of the journal, and teach barloss a wrong value.
// (Before a start the interface sends the weight first, while the offer still stands: MachineRequests.h.)
void CoffeeMachine::cupWeightEntered(uint8_t grams, bool changed) {
  if (!calOffered_ || extraction_.isActive()) {
    return;   // the offer stays as it is: a flush that runs leaves it for after
  }
  calOffered_ = false;
  if (journal_.writePending()) {
    journal_.write();   // the entry has to be in the journal to receive the weight (no extraction is going on here)
  }
  const float cupG = grams;
  if (changed) {
    journal_.setLastCal(grams);
  }

  // Counted from 1 bar: the weight corrects the loss of that count (barloss, learning_), and the loss since the start stays as it is
  if (cup_.countedFromPressure()) {
    learning_.learnFromCal(changed, cupG);
    return;
  }

  if (changed) {
    settings_.loss = LossCalibration::byCup(settings_.loss, extraction_.netVolumeMl(), cupG);   // (the draft follows: UserInterface::followMachine())
  }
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
    settings_.loss = loss;   // (the draft follows: UserInterface::followMachine(); a value being edited is not validated by it)
    cup_.setLossMl(loss);
    storage_.saveSettings();   // written a moment later
  }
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
  s.scaleBatteryLines = scaleBatteryLines_;
  s.scaleBatteryAt = scaleBatteryAt_;

  s.steaming = modes_.steaming();
  s.cooldown = modes_.cooldown();
  s.standby = modes_.standby();
  s.screenOff = modes_.screenOff();
  s.lastActivityAt = modes_.lastActivityAt();

  s.calibrating = calibration_.active();
  s.tarePending = tareStartPending_;
  s.calOffered = calOffered_;
  s.calEstimateMl = calEstimateMl_;
  s.settingsLossMl = settings_.loss;
}

// ------------------------------------------------------------
// What the user asks (MachineRequests), sent by the interface (ui/UserInterface.h) and decided here with the real state

void CoffeeMachine::activity(uint32_t at) {
  modes_.noteActivity(at);
}

void CoffeeMachine::wake() {
  modes_.wakeUp();
}

void CoffeeMachine::steamSwitched(bool closed) {
  modes_.steamSwitched(closed);
}

// The draft becomes the settings in force, here only. The losses stay those of the control, which corrects them with the weighings: the
// draft gets them with the next snapshot, so it may still hold the old ones (the settings that follow a weight of CAL, always).
void CoffeeMachine::settingsValidated(const Settings &settings) {
  const bool otherProfile = settings.profile != settings_.profile;
  if (otherProfile) {
    settings_.switchProfile(settings.profile);   // the loss of the profile left goes to its place
  }
  const float loss = settings_.loss;
  float losses[PROFILE_SLOTS];
  for (uint8_t i = 0; i < PROFILE_SLOTS; i++) {
    losses[i] = settings_.stored[i].loss;
  }
  settings_ = settings;
  settings_.loss = loss;
  for (uint8_t i = 0; i < PROFILE_SLOTS; i++) {
    settings_.stored[i].loss = losses[i];
  }

  saveSettings();
  if (otherProfile) {
    cup_.setLossMl(settings_.loss);
    calOffered_ = false;   // the weight of that cup must not correct the loss of another profile
  }
}

// A push of the select button outside the settings mode (a double or a long one: warm). Short = flush (or stops the flush / warm up), warm =
// warm up of the cup. Nothing in the steaming mode and its cooldown.
void CoffeeMachine::selectPushed(bool warm) {
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  if (modes_.steaming() || modes_.cooldown()) {
    return;
  }
  if (warm) {
    startWarm();
  } else if (extraction_.isFlush() || extraction_.isWarming()) {
    extraction_.stop(EXTRACTION_FINISHED);
  } else {
    startFlush();
  }
}

// A flush or a warm up can start (what was being set was validated by the interface, before the push)
bool CoffeeMachine::readyForWater() {
  if (extraction_.isActive() || extraction_.hasNoWaterError()) {
    return false;
  }
  saveSettingsNow();   // before the pump starts: it will not be written while it runs
  return true;
}

void CoffeeMachine::startFlush() {
  if (!readyForWater()) {
    return;
  }
  extraction_.startFlush(millis(), settings_.flush);   // (the screen sees it in the snapshot: ScreenFeed::showStart())
}

// The warm up replaces a flush that is running (the pump keeps running), or starts when nothing runs. It restarts the counters of the
// water: not while the water of the last stop is still being counted (2 s).
void CoffeeMachine::startWarm() {
  if (extraction_.settlePending() || !(extraction_.isFlush() || readyForWater())) {
    return;
  }
  calOffered_ = false;
  extraction_.startWarm(millis(), settings_.warm);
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

// Starts the AUTO extraction with the settings in force, after writing them (only if they changed): what was just set was validated by
// the interface before the push. Used by the start / stop button.
void CoffeeMachine::startExtraction(uint32_t pressTime) {
  saveSettingsNow();   // before the pump starts: it will not be written during the extraction
  const Settings &settings = settings_;
  slowPassUs_ = 0;     // the longest pass with the pump of this extraction (journal)
  startSettings_ = StartSettings(settings);   // for its line of the journal, made after the stop
  journal_.prepare();  // the same for the line and the curve of the previous extraction, if they still wait
  calOffered_ = false;   // the previous extraction can no longer be used to calibrate (learning_.prepare() below too)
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
//   nothing is running: an extraction starts (what was being set was validated by the interface, before the push).
void CoffeeMachine::startPushed() {
  if (modes_.steaming()) {
    return;   // the steaming mode has no extraction
  }
  if (tareStartPending_) {
    tareStartPending_ = false;   // a second push while the start waits for the tare: nothing starts
    return;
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

// Short push of the encoder outside the settings mode and the profile screen: a tare, only at rest (the weight of a running extraction, or of
// its drops after the stop, must not jump) and with the scale there.
void CoffeeMachine::tareAsked() {
  const uint32_t now = millis();
  const bool idle = !extraction_.isActive() && !extraction_.hasNoWaterError() && !extraction_.settlePending() &&
                    !modes_.steaming() && !modes_.cooldown() && !tareStartPending_;
  if (idle && cup_.scaleReady(now)) {
    askTare();
  }
}

// The extraction asked by the start button starts on the first weight near 0, or after TARE_WAIT_MAX_MS whatever it reads (a tare
// that never came: the weight at the start is the zero, as without a tare), or at once if the scale went away. Something else that
// started meanwhile (a flush, the steaming mode) cancels it. So does a calibration of the pressure, which owns the pump: it is refused
// while the start waits, this only keeps the rule "never both" whatever the order of the requests.
void CoffeeMachine::updateTareStart(uint32_t now) {
  if (!tareStartPending_) {
    return;
  }
  if (extraction_.isActive() || calibration_.active() || modes_.steaming() || modes_.standby() || modes_.cooldown()) {
    tareStartPending_ = false;
    return;
  }
  const bool tared = cup_.scaleReady(now) && fabsf(cup_.scaleGrams()) < TARE_ZERO_G;
  if (tared || !cup_.scaleReady(now) || (uint32_t)(now - tareAskedAt_) >= TARE_WAIT_MAX_MS) {
    tareStartPending_ = false;
    startExtraction(now);
  }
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
  writeJournalEntry();   // the entry first: it was made with the old values
  calOffered_ = false;   // its estimate was made with the old values
  settings_ = settings;
  ui_.settingsReplaced(settings);   // the draft too: what was being set on the machine is kept (it is in settings), the volume is selected
  applyCupSettings();
  saveSettingsNow();           // applies the setpoint (and its offset) too
  store_.saveRemote(settings_);
  if (boilerSwitched && settings_.boiler) {
    modes_.noteActivity(millis());   // the boiler switched on again is an action: it wakes the machine, else nothing would heat
    modes_.wakeUp();
  }
}

// The settings in force are to be written to the EEPROM once the user has stopped changing things for SETTINGS_SAVE_DELAY_MS (storage_: a
// block of the data flash is erased and programmed for each write, and the loop waits for it). The temperature (of the mode) is applied
// to the heater at once.
void CoffeeMachine::saveSettings() {
  storage_.saveSettings();
  applySetpoint();
}

// The same, written at once: the extraction that starts must not be delayed by a write, and does not allow one.
void CoffeeMachine::saveSettingsNow() {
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
  const bool wasCalibrating = calibrating_;
  if (calibration_.active()) {
    extraction_.setCalibrationPump(calibration_.valveOpen(), calibration_.pumpLevel());
    calibrating_ = true;
  } else if (calibrating_) {
    extraction_.setCalibrationPump(false, 0);   // the step is over: pump stopped, valve closed (at rest)
    calibrating_ = false;
  }
  if (const char *line = calibration_.takeLine()) {
    // How long the console may wait for a reader that stalls (ConsoleOut.h) is the state of the pump when its line is printed, not
    // when the command c was read (nothing ran then). The pump of the step has just been switched on or off in this pass: a new
    // answer. The first line of a step comes in the very pass that switched the pump on, so it gets the short wait of a running pump,
    // never the long one of an idle machine (the overpressure is not checked while the loop waits). The lines of the result (the pump
    // off) are one idle answer, printed over the next passes.
    if (calibrating_ != wasCalibrating) {
      consoleStart(flashQuiet());
    }
    consolePrintln(line);
  }
}

// Console line o (the text is ConsoleCommands'): the valve by hand. Refused when anything runs (the pump or the valve belong to it), checked
// on the real state: another command of this pass may have started a calibration. A start that waits for the tare counts as running (its
// extraction will set the valve).
bool CoffeeMachine::openValve(bool open) {
  if (!open) {
    if (manualValve_) {
      manualValve_ = false;
      extraction_.setValveByHand(false);
    }
    return true;
  }
  if (busy() || tareStartPending_ || calibration_.active() || modes_.cooldown() || extraction_.pressureLocked()) {
    return false;
  }
  manualValve_ = true;
  extraction_.setValveByHand(true);
  return true;
}

// Console line c (opv, filter): checked again here with the real state, the snapshot of the console may be older than a command of this pass.
// A start that waits for the tare counts as running: its extraction starts by itself on the tared weight, and the extraction and the
// calibration must never own the pump together.
bool CoffeeMachine::startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t level) {
  if (calibration_.active() || busy() || tareStartPending_ || extraction_.state() == EXTRACTION_ERROR_NO_WATER || modes_.standby()) {
    return false;
  }
  modes_.noteActivity(now);   // no standby in the middle of it
  calibration_.start(step, now, flow_.getVolumeIn(), level);
  return true;
}

// Console line c zero: the transducer reads 0 bar now, the zero is kept in the EEPROM
void CoffeeMachine::setPressureZero(float ratio) {
  pressure_.setZeroRatio(ratio);
  store_.savePressureZero(ratio);
}

// The entry of the journal that waits is written before a value it was made with is changed by the console
void CoffeeMachine::writeJournalEntry() {
  if (journal_.writePending()) {
    journal_.write();
  }
}

void CoffeeMachine::setLearnedValue(const char *name, uint8_t profile, float seconds) {
  writeJournalEntry();   // the entry first: it was made with the old delay
  learning_.setLearnedValue(name, profile, seconds);
}

const Settings &CoffeeMachine::settingsForChange() {
  ui_.validateDraft();   // before the value is built from the settings in force: what was being set is kept in them
  return settings_;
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
