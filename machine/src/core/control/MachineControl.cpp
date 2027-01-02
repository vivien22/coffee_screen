// MachineControl.cpp: the steps of a pass of the control, then what the user (MachineRequests) and the console (ConsoleRequests) ask
// of it.

#include "MachineControl.h"
#include <stdio.h>
#include <string.h>
#include "../../common/config/Config.h"
#include "../volume/LossCalibration.h"
#include "JournalLines.h"
#include "SafetyRules.h"
#include "../../hw/platform/Contacts.h"
#include "../../hw/platform/ConsoleOut.h"
#include "../../hw/platform/FormatFixed.h"
#include "../../hw/platform/Platform.h"
#include <math.h>

MachineControl::MachineControl(MachineEvents &events) :
  events_(events),
  temperature_(PIN_MAX31865_CS),
  heater_(PIN_HEATER_RELAY),
  extraction_(PIN_PUMP_RELAY, PIN_VALVE_RELAY, flow_, cup_)
{
}

// ------------------------------------------------------------
// The start. The order matters: the outputs (heater, pump, valve) are switched off first, then the saved settings are loaded and
// every module is started with them.

// Outputs first: heater, pump and valve off.
void MachineControl::beginOutputs() {
  heater_.begin();
  extraction_.begin();
  dimmer_.begin();   // the level 0 is sent on the first passes (the SSR is already off)
}

void MachineControl::loadSettings() {
  settings_ = store_.load();
}

bool MachineControl::beginSwitch() {
  platformContactBegin(PIN_START_BUTTON);   // (any of them: it waits for the first reading of the expander, 100 ms at most)
  switch_.begin(platformMachineOff());
  if (switch_.off()) {
    modes_.switchOff(millis());
  }
  return switch_.off();
}

// The sensors start while the welcome picture is shown (the probe waits 100 ms): the screen stays dark for less time afterwards.
void MachineControl::beginSensors() {
  temperature_.begin();
  flow_.begin();
  pressure_.begin();   // its timer interrupt reads the transducer from here
  pressure_.setZeroRatio(store_.loadPressureZero());   // taken by "c zero" (else the nominal 0.5 V)

  heater_.setSetpoint(settings_.temperature + settings_.tempOffset);
  applyCupSettings();
  learning_.begin((uint8_t)settings_.profile);   // the stop delays, barloss and first drop learned

  takeSnapshot(millis());   // what the first screen shows, and what the gestures of the first pass are judged on
}

// ------------------------------------------------------------
// The steps of a pass, in the order the application calls them (app/CoffeeMachine.cpp: update()).

// A battery line of the scale: it has just connected. The interface sees the count change in the snapshot of this pass, and shows the
// battery a moment from that time.
void MachineControl::scaleBatteryArrived(uint8_t percent, uint32_t at) {
  scaleBattery_ = percent;
  scaleBatteryKnown_ = true;
  scaleBatteryLines_++;
  scaleBatteryAt_ = at;
}

// The pressure and its safety, then the flow sensors: before the extraction, which regulates the pump with the first and counts the
// water of the second.
void MachineControl::updatePressure(uint32_t now) {
  pressure_.update();   // the windows of 20 ms read since the last pass, filtered
  flow_.setPressureBar(pressure_.bar());   // In reads less against the pressure (0 while it cannot be trusted: no correction for it)
  checkPressure(now);
  checkUtilityPressure();
  checkBlindStart();

  // The ONE place where the pulses become volumes, on every pass and in every mode (the steaming mode and the standby too). The sensor
  // corrects In with the time since its last update: a mode that skipped it would give the next one minutes of that correction at
  // once (water that never flowed, counted by the cooldown that follows the steaming mode).
  flow_.update();
}

// The extraction and the cooldown of the boiler (not in the steaming mode: no extraction), then the calibration of
// the pressure and the valve by hand.
void MachineControl::updateWater(uint32_t now, bool consoleFree) {
  extraction_.setPressure(pressure_.bar(), pressure_.rate(), pressure_.valid());   // the regulation of the pump and the pressure targets
  if (!modes_.steaming()) {
    updateExtraction(now, consoleFree);
    modes_.updateCooldown(now);
  }
  updateCalibration(now);
  updateManualValve();
}

void MachineControl::updateDimmer(uint32_t now) {
  dimmer_.setLevel(extraction_.pumpLevel());   // the extraction switches the SSR, the dimmer gets the level (drivers/PumpDimmer.h)
  const bool busUsed = dimmer_.update(now);

  // The sensor of the tank shares the bus: one transaction per pass, the dimmer first. Only at rest: whatever the sensor does to the
  // bus, no pump runs that the dimmer could lose.
  if (!busUsed && flashQuiet()) {
    waterLevel_.update(now);
  }
}

void MachineControl::checkDimmerFault() {
  if (SafetyRules::dimmerFault(dimmer_.silent(), extraction_.pumpLevel())) {
    modes_.stopCooldown();
    stopCalibration("the pump dimmer does not answer");
    extraction_.pumpFault();   // the dimmer hung: the pump stops, the extraction ends in error (END_DIMMER)
  }
}

void MachineControl::checkContactsFault() {
  if (SafetyRules::contactsFault(platformContactsLost(), extraction_.pumpLevel())) {
    modes_.stopCooldown();
    stopCalibration("the buttons do not answer");
    extraction_.pumpFault(END_BUTTONS);
  }
}

// The ON/OFF switch, on a board that stays powered with the machine off (decided by the owner 2026-12-28). On the Nano R4 it never moves.
//   OFF: what runs ends as if stopped by hand, the valve closes, no heat, the screen goes dark, no gesture does anything. The loop goes on: the last
//        drops are counted, the journal and the settings are written, the console answers.
//   ON:  the board restarts, so that a fault that lasts until a reboot (probe, overpressure, transducer) is cleared by the switch, as on the
//        Nano R4. The journal line of a coffee cut a moment ago first gets its last drops (a few seconds), then updateStorage() writes what waits, one
//        block per pass, and restarts the board. Off again before that: no restart, the writes go on as at rest.
// The buttons lost are not an OFF: the switch keeps its last position (platformMachineOff()).
void MachineControl::checkMachineSwitch(uint32_t now) {
  if (switch_.update(platformMachineOff(), now)) {
    if (!modes_.switchedOff()) {
      extraction_.releaseDescaling();   // the one way out of "Descale" before its end: what runs is really ended
      stopAsked();
      openValve(false);
      modes_.switchOff(now);
    }
    restartWaits_ = false;
    return;
  }
  if (modes_.switchedOff() && !extraction_.settlePending() && !restartWaits_) {
    restartWaits_ = true;
    restartAskedAt_ = now;
  }
}

// What only a restart (or somebody at the machine) clears, of the list of SafetyRules.h: the probe, without which nothing heats; the overpressure; the transducer
// lost; an extraction that ended in error (no water, dimmer, buttons), which the start button clears: the blinking drop must be seen.
// Not a transducer that never was good (neverGood()): a restart hides nothing of it, it is back 100 ms later, and the new firmware that is asked for may be
// the one that reads it.
bool MachineControl::faultLatched() const {
  return !temperature_.isValid() || extraction_.pressureLocked() || extraction_.hasNoWaterError() || pressure_.lost();
}

// A restart asked by the link (a new firmware, a network that is stuck): nothing runs, nor has just ended, no steam, and nobody has touched the machine for
// RESTART_IDLE_MS (a value being set is validated by then). Not while a fault that a restart would clear is there (faultLatched()): clearing it is
// for whoever stands by the machine, with its switch. Whatever starts meanwhile puts it off: this is asked again at every pass.
bool MachineControl::restartAtRest(uint32_t now) {
  if (!restartAsked_ || busy() || manualValve_ || !flashQuiet() || faultLatched() || !modes_.idleFor(now, RESTART_IDLE_MS)) {
    restartResting_ = false;
    return false;
  }
  if (!restartResting_) {
    restartResting_ = true;
    restartAskedAt_ = now;
  }
  return true;
}

// screenQuiet does not count before a restart: nothing runs, and the screen is about to start again.
void MachineControl::updateStorage(uint32_t now, bool screenQuiet) {
  if (!restartWaits_ && !restartAtRest(now)) {
    storage_.run(now, flashQuiet() && screenQuiet);
    return;
  }
  const bool left = storage_.drain(now);
  if (left && (uint32_t)(now - restartAskedAt_) >= MACHINE_RESTART_WAIT_MS) {
    saveSettingsNow();   // what fails may be the journal alone, which the settings wait behind: they are not stored in the same place
    platformRestart();
  } else if (!left) {
    platformRestart();
  }
}

// What the snapshot of the last pass says is no longer true, in a way that whoever shows the machine will draw in this very pass:
//   - the water after the stop has just become final: its volume is shown at the end of this pass, and the line of the journal is
//     ready, so a block written now (~50 ms) would come before the volume is drawn;
//   - what ran has just stopped and there is a curve of the pressure: the graph of the result is drawn in this pass, all of it. (If it
//     must wait, the screen says it itself from the next one on: animating().) Whatever the number of samples and the probe, which may leave
//     no graph: at worst a write waits one pass more;
//   - a new sample of the curve has come while the last drops are counted: the graph grows by it in this pass;
//   - a past coffee has just been read, or is no longer looked at: the rows and the graph change;
//   - a mode has changed (steaming, cooldown, standby): the screen follows at the end of this pass only.
// The application keeps the data flash for the next pass (updateStorage()).
bool MachineControl::snapshotStale() const {
  const bool justSettled = snapshot_.settlePending && !extraction_.settlePending();   // (snapshot_: still the one of the last pass)
  const bool stoppedWithCurve = snapshot_.active && !extraction_.isActive() && journal_.pressureCurve().tenths != nullptr;
  const bool tailGrew = extraction_.settlePending() && journal_.pressureCurve().version != snapshot_.pressureCurve.version;
  const bool modeChanged = modes_.steaming() != snapshot_.steaming || modes_.cooldown() != snapshot_.cooldown ||
                           modes_.standby() != snapshot_.standby;
  const PastCoffee &past = snapshot_.pastCoffee;
  const bool pastChanged = pastCoffees_.isOpen() != past.open || (pastCoffees_.ready() && !past.ready);
  return justSettled || stoppedWithCurve || tailGrew || pastChanged || modeChanged;
}

bool MachineControl::readPastCoffee(uint32_t now) {
  // (snapshot_: still the one of the last pass: something ran in it when this pass is the one of the stop)
  const bool atRest = !snapshot_.active && !extraction_.isActive() && !pumpOn();

  // The past coffees leave the place to anything that starts, whoever asked it. What the journal still has to write goes first: the last
  // extraction must be in it, and nothing may move while it is read.
  if (!flashQuiet() || extraction_.settlePending() || modes_.steaming() || modes_.standby()) {
    pastCoffees_.close();
  }
  const bool written = !journal_.writePending() && !journal_.curvePending();
  pastReadNow_ = atRest && written && pastCoffees_.step(now, journal_.lastSequence());
  return pastReadNow_;
}

// The heater, with what the modes allow: after the probe and the standby. Off while the buttons are lost (SafetyRules::contactsHeaterOff()), or while
// the probe is not read (SafetyRules::probeSilentHeaterOff()), or a programme without heat runs ("Descale").
void MachineControl::updateHeater(uint32_t now, bool consoleFree) {
  const bool silent = SafetyRules::probeSilentHeaterOff(temperature_.isValid(), temperature_.sinceReading(now));
  if (silent && !probeSilent_ && probeCuts_ < 0xFFFF) {
    probeCuts_++;
  }
  probeSilent_ = silent;

  heater_.update(now, temperature_.isValid(), modes_.heating() && !extraction_.descaling() && !SafetyRules::contactsHeaterOff(platformContactsLost()), temperature_.celsius(), modes_.inflowMlPerSec(), extraction_.waterEnding(),
                 modes_.cooldown(), probeSilent_);
  tellBoilerStep(consoleFree);
}

void MachineControl::traceBoiler(bool on) {
  boilerTraced_ = on;
  boilerRestartUntold_ = false;
}

// After the heater, whose pass is over: nothing of the regulation depends on it. Lost while the journal is sent (consoleFree false) or if nobody takes it.
void MachineControl::tellBoilerStep(bool consoleFree) {
  const BoilerStep *made = boilerTraced_ ? heater_.lastStep() : nullptr;
  if (made == nullptr) {
    return;
  }
  BoilerStep step = *made;
  step.restarted = step.restarted || boilerRestartUntold_;
  boilerRestartUntold_ = !(consoleFree && events_.boilerStep(step)) && step.restarted;
}

void MachineControl::probeDiagnosis(char *text, size_t size) {
  const unsigned long longestGap = temperature_.takeLongestGap();   // (before the diagnosis, which puts the next reading off)
  temperature_.takeDiagnosis(text, size);
  const size_t used = strlen(text);
  snprintf(text + used, size - used, " | config lost: %u | longest gap %lu ms | heater cuts since the start: %u",
           (unsigned)temperature_.configsLost(), longestGap, (unsigned)probeCuts_);
}

void MachineControl::notePumpPass(uint32_t startedAtUs) {
  if ((uint32_t)(micros() - startedAtUs) > slowPassUs_) {
    slowPassUs_ = (uint32_t)(micros() - startedAtUs);   // the longest of this extraction: the journal keeps it (captureJournal())
  }
}

// In updateWater(): the extraction (phases, volume, safeties) and what follows from it.
void MachineControl::updateExtraction(uint32_t now, bool consoleFree) {
  extraction_.update(now, settings_.volume);
  tellHeldFlow();
  float cupGrams = 0.0f;
  const bool haveWeight = cup_.scaleCupGrams(now, cupGrams);
  // does nothing unless an extraction is being recorded
  const float bar = pressure_.bar();   // 0 while it cannot be trusted

  // "Manual" and "Time" have no measure of the last drops, and no line that would end their curve: it ends with their state.
  // Before the sample of this pass: a flush may already run since the stop, and after the steaming mode every sample since the stop
  // would be due.
  if (extraction_.state() != EXTRACTION_MANUAL) {
    journal_.endUnkept();
  }

  // No water: the curve does not record the pause. Nor the pass where the extraction ends in it (nobody came back, or an overpressure): the
  // recorder would take at once every sample due since the pause began. Its line is made below in that same pass, which stops the recorder.
  const bool wasPaused = snapshot_.active && snapshot_.noWaterError;   // (snapshot_: still the one of the last pass)
  const bool endedInPause = wasPaused && !extraction_.isActive();
  if (!extraction_.paused() && !endedInPause) {
    const float setpointBar = extraction_.pressureSetpoint(now);   // 0 outside a phase that regulates the pressure
    const float celsius = shownCelsius();
    journal_.record(now, consoleFree, extraction_.liveInMl(), extraction_.liveOutMl(), haveWeight ? &cupGrams : nullptr,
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

// The overpressure safety (SafetyRules::overpressure()): checked on every pass, in every mode (also the steaming
// mode and the cooldown). The pump stops at once and for good (only a reboot clears it), the drop blinks as for the no-water error.
// It goes to the journal: an AUTO extraction through its own line (its end reason), anything else (MANUAL, flush, warm up, cooldown,
// the drops after a stop, nothing running) through a line made here, with the phase it stopped.
void MachineControl::checkPressure(uint32_t now) {
  if (!SafetyRules::overpressure(pressure_.overLimit(), pressure_.saturated(), extraction_.pumpLevel(), extraction_.pressureLocked())) {
    return;
  }
  const ExtractionState stopped = extraction_.isActive() ? extraction_.state() : EXTRACTION_IDLE;
  const bool dropsCounted = journal_.waiting() && extraction_.endReason() != END_NONE;   // an AUTO extraction has ended, its line is not made yet

  modes_.stopCooldown();
  stopCalibration("overpressure (safety: reboot the machine)");
  extraction_.pressureFault();

  if (dropsCounted) {
    captureJournal();   // it keeps its own reason, and the volume at the stop: the overpressure gets a line of its own
  }
  if (!journal_.waiting()) {   // (else an AUTO extraction was running: its line comes the usual way, with this reason)
    const uint8_t temperature = (uint8_t)(int)shownCelsius();
    journal_.prepare();   // a line or a curve of the last extraction still waiting: written first (the pump is already off)
    journal_.start(now, temperature);
    journal_.capture(overpressureLine(settings_, stopped, (uint8_t)min(extraction_.durationSeconds(), (uint16_t)255), extraction_.loss(), temperature));
  }
}

// What keeps "Descale" from going on, wherever it is, else PAUSE_NONE. It pauses the programme and refuses its resume (decided by the owner 2026-12-30: a
// fault must not send it back to its first phase).
PauseReason MachineControl::descaleFault() const {
  if (!extraction_.descaling()) {
    return PAUSE_NONE;
  }
  return platformContactsLost() ? PAUSE_NO_BUTTONS : !pressure_.valid() ? PAUSE_NO_SENSOR : dimmer_.silent() ? PAUSE_NO_DIMMER : PAUSE_NONE;
}

// "Descale" is paused by a fault. Another utility without a pressure to trust ends in error, a flush against the blind basket (none should run) just ends (SafetyRules::utilityFault())
void MachineControl::checkUtilityPressure() {
  const PauseReason descale = descaleFault();
  if (descale != PAUSE_NONE) {
    extraction_.pauseProgramme(millis(), descale);
    return;
  }
  const UtilityFault fault =
    SafetyRules::utilityFault(settings_.utility, extraction_.state(), pressure_.valid(), pressure_.bar(), pressure_.rate());
  if (fault != UTILITY_OK) {
    extraction_.stop(fault == UTILITY_BLIND ? EXTRACTION_ERROR : EXTRACTION_FINISHED);
  }
}

// An extraction that needs the pressure, asked before the transducer had its time (SafetyRules::blindStart()): it has run for 100 ms or so, nothing has
// reached the cup. It is not a coffee: no line in the journal. The screen says "No sensor", as for the starts of that profile that follow.
void MachineControl::checkBlindStart() {
  if (SafetyRules::blindStart(extraction_.profile().needsPressure(), pressure_.neverGood(), extraction_.state())) {
    extraction_.stop(EXTRACTION_ERROR);
    journal_.forget();
  }
}

// The line for the journal of the last extractions (EEPROM, see Journal.h) is made when its values are final, and written by
// storage_ when the extraction (its flush) is over: the data flash is never written while the pump may have to stop.
void MachineControl::captureJournal() {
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
  v.cupTenths = extraction_.volumeTenths();
  v.stopDelaySeconds = cup_.stopDelaySeconds();
  v.tempEnd = (uint8_t)(int)shownCelsius();
  v.slowPassUs = slowPassUs_;
  journal_.capture(extractionLine(startSettings_, v));
}

// Nothing that a block operation of the data flash (an erase and a program of 1 KB, some milliseconds) could delay: no extraction,
// flush, warm up or cooldown. The stop of the pump must never wait.
bool MachineControl::flashQuiet() const {
  return !extraction_.isActive() && !modes_.cooldown() && !calibration_.active();
}

// CAL is over (validated in the settings mode, by the start button or when the mode is left). A weight that was entered is written in the
// journal (last entry = the extraction CAL was offered for), then the loss is corrected with it (volume/LossCalibration). A weight left
// as the estimate corrects nothing. The settings are not saved here: the interface validates them right after (settingsValidated()).
// Decided on the REAL state, whatever the interface believed: a weight is taken only while CAL is offered and no pump runs. Otherwise
// the extraction it was entered for is no longer the last one (another started, another profile, settings replaced), and its weight would
// correct the loss against the net volume of another extraction, go into another line of the journal, and teach barloss a wrong value.
// (Before a start the interface sends the weight first, while the offer still stands: MachineRequests.h.)
void MachineControl::cupWeightEntered(uint8_t grams, bool changed) {
  if (!calOffered_ || !flashQuiet()) {   // (flashQuiet(): the weight is written here, and a pressure calibration runs the pump too)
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
void MachineControl::calibrateByWeight() {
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

// The curve of the extraction in progress or of the last one. Its places are taken again in every pass: the samples move when the journal
// takes them. After the stop the recorder goes on while the last drops are counted: the width of the graph is settled at the stop, with the
// room of the samples that this measure will bring, and does not change while they come, so that nothing already drawn moves. While the
// extraction runs its length is not known: the width goes by steps (LIVE_GRAPH_SECONDS), each one drawn before the curve is out of the last.
static uint16_t liveTotal(uint16_t count) {
  static const uint16_t SECONDS[] = LIVE_GRAPH_SECONDS;
  for (uint16_t seconds : SECONDS) {
    const uint16_t total = (uint16_t)(seconds * 1000UL / CURVE_SAMPLE_MS);
    if (count < total) {
      return total;
    }
  }
  return CURVE_SAMPLES;
}

void MachineControl::takePressureCurve(bool justStopped) {
  MachineSnapshot &s = snapshot_;
  PressureCurve curve = journal_.pressureCurve();

  if (s.active) {
    curve.total = liveTotal(curve.count);
  } else if (!s.settlePending) {
    curve.total = curve.count;   // whole, also when the measure ended before its time (the cup taken away)
  } else if (justStopped) {
    const uint16_t tail = (uint16_t)(extraction_.settleMs() / CURVE_SAMPLE_MS);
    curve.total = min((uint16_t)(curve.count + tail), (uint16_t)CURVE_SAMPLES);
  } else {
    curve.total = s.pressureCurve.total;
  }
  s.pressureCurve = curve;
}

// What the machine is in this pass, read once from its modules (MachineSnapshot.h), after the control and the boiler are done. It
// only reads: nothing of the machine changes here.
void MachineControl::takeSnapshot(uint32_t now) {
  MachineSnapshot &s = snapshot_;
  s.at = now;

  s.temperatureValid = temperature_.isValid();
  s.celsius = shownCelsius();
  s.heaterOn = heater_.isOn();
  s.probeSilent = probeSilent_;

  s.pressurePresent = pressure_.present();
  s.pressureValid = pressure_.valid();
  s.pressureLost = pressure_.gone();
  s.bar = pressure_.bar();
  s.pressureAdjustable = extraction_.pressureAdjustable();
  s.pressureTargetBar = s.pressureAdjustable ? extraction_.pressureTargetBar() : 0.0f;
  s.pressureTurns = extraction_.pressureTurns();

  const bool justStopped = s.active && !extraction_.isActive();   // (s: still the one of the last pass)
  const ExtractionState state = extraction_.state();
  s.state = state;
  s.active = extraction_.isActive();
  s.weighed = extraction_.weighed();
  s.settlePending = extraction_.settlePending();
  s.settleMs = (uint16_t)extraction_.settleMs();
  s.endedOnTarget = extraction_.endReason() == END_TARGET;
  s.endedOnTime = coffeeEndedOnTime(extraction_.endReason(), extraction_.endPhase());
  s.noWaterError = extraction_.hasNoWaterError();
  s.pressureLocked = extraction_.pressureLocked();
  s.volumeTenths = extraction_.volumeTenths();
  s.flushTenths = extraction_.flushTenths();
  s.durationSeconds = extraction_.durationSeconds();
  s.utility = extraction_.profile().utility != 0;
  const ShotProfile &profile = extraction_.profile();
  const uint8_t phase = extraction_.phaseIndex();
  const bool programme = s.utility && state == EXTRACTION_MANUAL;   // (not a flush over it)
  s.step = programme ? profile.pumpPhasesBefore((uint8_t)(phase + 1)) : 0;
  s.stepCount = programme ? profile.pumpPhasesBefore(profile.phaseCount) : 0;
  s.stepPumps = programme && profile.phases[phase].pumpRuns();
  s.descaling = extraction_.descaling();
  s.programmePaused = extraction_.programmePaused();
  const PauseReason fault = descaleFault();   // first, over what the programme waited for
  s.pauseReason = fault != PAUSE_NONE && s.programmePaused ? fault : extraction_.pauseReason();
  s.basketMissing = extraction_.endReason() == END_NO_BASKET;
  s.phaseSecondsLeft = extraction_.phaseSecondsLeft();
  s.preinfusionTenths = extraction_.preinfusionTenths();
  s.netVolumeMl = extraction_.netVolumeMl();
  s.lossMl = extraction_.loss();
  if (state == EXTRACTION_FLUSHING || state == EXTRACTION_WARMING) {
    s.phaseProgress = extraction_.onDemandProgress(now);
  } else {
    s.phaseProgress = extraction_.timedProgress(now);   // -1 but in "Time" and a utility
  }

  takePressureCurve(justStopped);
  s.verdict = journal_.verdict();
  pastCoffees_.show(s.pastCoffee);
  s.pastCoffee.ready = s.pastCoffee.ready && !pastReadNow_;   // drawn in the pass after its reading

  s.waterSensor = waterLevel_.present();
  s.waterPercent = waterLevel_.percent(settings_.tankFullMm, settings_.tankEmptyMm);
  s.tankEmpty = tankEmpty();
  s.contactsLost = platformContactsLost();

  s.scaleReady = cup_.scaleReady(now);
  s.scaleShown = cup_.scaleShown(now);
  s.scaleGrams = cup_.scaleGrams();
  s.scaleBattery = scaleBattery_;
  s.scaleBatteryKnown = scaleBatteryKnown_;
  s.scaleBatteryLines = scaleBatteryLines_;
  s.scaleBatteryAt = scaleBatteryAt_;
  s.taresAsked = taresAsked_;

  s.steaming = modes_.steaming();
  s.cooldown = modes_.cooldown();
  s.standby = modes_.standby();
  s.machineOff = modes_.switchedOff();
  s.screenOff = modes_.screenOff();
  s.lastActivityAt = modes_.lastActivityAt();

  s.calibrating = calibration_.active();
  s.calOffered = calOffered_;
  s.calEstimateMl = calEstimateMl_;
  s.settingsLossMl = settings_.loss;
  s.settingsReplacedCount = settingsReplaced_;
}

// ------------------------------------------------------------
// What the user asks (MachineRequests), sent by the interface (ui/UserInterface.h) and decided here with the real state

void MachineControl::activity(uint32_t at) {
  modes_.noteActivity(at);
}

void MachineControl::wake() {
  modes_.wakeUp();
}

void MachineControl::steamSwitched(bool closed) {
  modes_.steamSwitched(closed);
}

// The draft becomes the settings in force, here only. The losses stay those of the control, which corrects them with the weighings: the
// draft gets them with the next snapshot, so it may still hold the old ones (the settings that follow a weight of CAL, always).
void MachineControl::settingsValidated(const Settings &settings) {
  if (extraction_.descaling() && settings.chosenProfile() != settings_.chosenProfile()) {
    return;   // (the interface and the console let nothing choose it: a second guard)
  }
  if (extraction_.programmePaused() && settings.chosenProfile() != settings_.chosenProfile()) {
    handleExtractionPush();   // the paused programme of a utility is given up for another profile (asked by the user 2026-12-28): nothing could resume it
  }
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

void MachineControl::lossReset() {
  settings_.loss = profileDefaults(settings_.slot()).loss;
  cup_.setLossMl(settings_.loss);
}

// A push of the select button outside the settings mode (a double or a long one: warm). Short = flush (or stops the flush / warm up, or ends the programme of
// a utility that is paused: the start button would resume it), warm =
// warm up of the cup. Nothing in the steaming mode and its cooldown; with a utility chosen, nothing but the end of its paused programme.
void MachineControl::selectPushed(bool warm) {
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  if (modes_.steaming() || modes_.cooldown() || extraction_.descaling()) {
    return;
  }
  if (warm) {
    startWarm();
  } else if (extraction_.isFlush() || extraction_.isWarming() || extraction_.programmePaused()) {
    handleExtractionPush();
  } else {
    startFlush();
  }
}

// Nothing that needs water starts (SafetyRules::tankIsEmpty()). Asked where things start only: what already runs is never stopped by it.
bool MachineControl::tankEmpty() {
  return SafetyRules::tankIsEmpty(waterLevel_.percent(settings_.tankFullMm, settings_.tankEmptyMm));
}

bool MachineControl::waterRefused() {
  return tankEmpty() || platformContactsLost() || modes_.switchedOff();
}

// A flush or a warm up can start (what was being set was validated by the interface, before the push)
bool MachineControl::readyForWater() {
  if (extraction_.isActive() || extraction_.hasNoWaterError() || waterRefused()) {
    return false;
  }
  saveSettingsNow();   // before the pump starts: it will not be written while it runs
  return true;
}

// No flush with a utility (decided by the owner 2026-12-29), the blind basket may be in place. Refused here, the one way into it, so for the hand and
// for the console; the select button still ends a paused programme (selectPushed()).
void MachineControl::startFlush() {
  if (settings_.utility || !readyForWater()) {
    return;
  }
  extraction_.startFlush(millis(), settings_.flush);   // (the screen sees it in the snapshot: ScreenFeed::showStart())
}

// The warm up replaces a flush that is running (the pump keeps running), or starts when nothing runs. It restarts the counters of the
// water and clears the reason of the last end: not while the water of the last stop is still being counted (2 s), nor before the line of
// the last extraction is made for the journal (a dimmer fault stops it after its step of the pass: the line comes in the next one).
// No warm up with a utility (decided by the user 2026-12-27): there is no cup to warm, and the blind basket may be in place. Refused here, the one
// way into it, so for the hand and for the console.
void MachineControl::startWarm() {
  if (settings_.utility) {
    return;
  }
  if (extraction_.settlePending() || journal_.waiting() || !(extraction_.isFlush() || readyForWater())) {
    return;
  }
  calOffered_ = false;
  extraction_.startWarm(millis(), settings_.warm);
}

// What the start / stop button does while an extraction runs.
void MachineControl::handleExtractionPush() {
  switch (extraction_.state()) {
    case EXTRACTION_ERROR_NO_WATER:
      // No extraction until the error is cleared by the start button
      break;

    case EXTRACTION_PREINFUSION:
    case EXTRACTION_PREINFUSION_WAIT:
    case EXTRACTION_RUNNING:
      // The user ends the extraction (no flush follows by itself: it is asked by the select button)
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

// Starts the extraction of the profile in force with the settings in force, after writing them (only if they changed): what was just set was validated by
// the interface before the push. Used by the start / stop button.
void MachineControl::startExtraction(uint32_t pressTime) {
  if (SafetyRules::utilityRefused(settings_.utility, pressure_.valid())) {
    return;
  }
  saveSettingsNow();   // before the pump starts: it will not be written during the extraction
  const Settings &settings = settings_;
  slowPassUs_ = 0;     // the longest pass with the pump of this extraction (journal)
  startSettings_ = StartSettings(settings);   // for its line of the journal, made after the stop
  journal_.prepare();  // the same for the line and the curve of the previous extraction, if they still wait
  calOffered_ = false;   // the previous extraction can no longer be used to calibrate (learning_.prepare() below too)
  applyCupSettings();
  // The profile chosen at rest: the AUTO one (and "Constant Flow") with the pre-infusion, wait and flow limit of the menu, any other as its
  // JSON says (with the target volume of the menu). Each has its own learned stop delay, barloss and first drop: those of the last
  // extraction not written yet are written first (the pump does not run yet), then this profile's are given to the extraction.
  // A utility learns nothing: the values stay those of the coffee it was chosen over.
  const uint8_t profile = settings.chosenProfile();
  learning_.prepare((uint8_t)settings.profile);
  const ProfileStyle style = profileStyle(profile);
  if (style == PROFILE_STYLE_MANUAL || style == PROFILE_STYLE_UTILITY) {
    extraction_.startManual(pressTime, profileAt(profile));   // as its JSON says
  } else if (style == PROFILE_STYLE_TIME) {
    extraction_.startManual(pressTime, makeTimeProfile((uint16_t)settings.timeSeconds));
  } else if (profileAt(profile).menu) {
    // The AUTO profile and those marked "menu" ("Constant Flow", "Bloom"): with the settings of the menu
    extraction_.start(pressTime, settings.menuValues(), &profileAt(profile));
  } else {
    extraction_.startProfile(pressTime, profileAt(profile));
  }
  // The journal gets this extraction when its values are final. Not "Manual" nor "Time": their curve is only for the screen. Nothing at
  // all of a utility, not even a curve: no line, so no sample for the bridge either
  if (!extraction_.isActive() || settings.utility) {
    journal_.forget();
  } else if (extraction_.isManual()) {
    journal_.startUnkept(pressTime);
  } else {
    journal_.start(pressTime, (uint8_t)(int)shownCelsius());
  }
}

// The push of the start / stop button:
//   an extraction waits for water (paused): it goes on;
//   the programme of a utility: it is paused, the next push resumes it (asked by the user 2026-12-28); the select button ends it then, and so does
//   another profile (settingsValidated()), but for "Descale" (ExtractionController::descaling());
//   something else is running: it is ended (extraction, MANUAL, flush, warm up);
//   after a no-water error: the error is cleared, nothing is started;
//   nothing is running and the tank is empty, the buttons are lost or the machine is off: nothing (waterRefused());
//   nothing is running and the transducer gives nothing: nothing for a profile that needs the pressure (SafetyRules::pressureRefused());
//   nothing is running and the probe failed: nothing, but for a utility (SafetyRules::probeFaultRefused());
//   nothing is running: an extraction starts, in this very pass (what was being set was validated by the interface, before the push).
void MachineControl::startPushed() {
  if (modes_.steaming()) {
    return;   // the steaming mode has no extraction
  }
  if (stopCalibration("button")) {
    return;   // the push stops the calibration, nothing else
  }
  // An AUTO / profile extraction that waits for water (the tank was empty), or a programme paused below: it goes on where it stopped
  if (extraction_.paused()) {
    if (platformContactsLost() || descaleFault() != PAUSE_NONE) {
      return;   // it stays paused: nothing could stop the pump (checkContactsFault() would end it at once), or the fault of "Descale" is there
    }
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
      if (!extraction_.pauseProgramme(millis())) {
        handleExtractionPush();
      }
      return;
  }
  // The water after the stop of the last extraction is still counted (STOP_SETTLE_MS, SCALE_SETTLE_MS): nothing starts before its line
  // is made for the journal (with its curve, its CAL and its learned stop delay); the user pushes again a moment later.
  if (extraction_.settlePending()) {
    return;
  }
  if (waterRefused() || SafetyRules::pressureRefused(settings_.needsPressure(), pressure_.gone()) ||
      SafetyRules::probeFaultRefused(temperature_.isValid(), settings_.utility)) {
    return;   // before the tare: nothing is asked for a start that does not come
  }

  // The pump starts AT ONCE (asked by the user 2026-12-21: the push must be felt, like a haptic feedback), whatever the scale reads.
  // The scale that is there and not at 0 is asked to tare in parallel: nothing falls into the cup for a while, the tared weight has
  // the time to come. Until it does the zero of the cup is the weight at the start; the cup counter takes the zero again on the tared
  // weight (CupCounter::expectTare(), ScaleVolume.h), or keeps the first one if no tare comes. It is asked BEFORE the writes of
  // the start (a block of the data flash is ~50 ms each): the scale is being tared meanwhile. It is told as with the pump on, which
  // starts in this pass: a reader that stalls must not delay it more than any pass of an extraction may wait.
  const uint32_t now = millis();
  const bool tare = !settings_.utility && cup_.scaleReady(now) && fabsf(cup_.scaleGrams()) >= TARE_ZERO_G;
  if (tare) {
    askTare(false);
  }
  startExtraction(now);
  if (tare && extraction_.isActive()) {
    cup_.expectTare(now);
  }
}

// The stop asked from the console. The push of the button is a toggle: sent twice, or just after the end, it would start a coffee nobody
// stands by, and over a pause it resumes. This one is decided on the real state and has no way to start the pump: with nothing to end it
// does nothing. A paused extraction ends as one stopped by hand (its line of the journal, no CAL).
void MachineControl::stopAsked() {
  if (stopCalibration("asked")) {
    return;
  }
  modes_.stopCooldown();    // (nothing when none runs)
  if (extraction_.descaling()) {
    extraction_.pauseProgramme(millis());   // nothing ends it: a phase that runs is paused
    return;
  }
  handleExtractionPush();   // (the same: it only knows how to end)
}

// What the last phase of "Adaptive" holds, and why: the flow of the puck at the end of the phase before, or the default one when that phase
// did not hold its pressure. Only for whoever reads the console: no program waits for this line, and the journal does not keep it.
void MachineControl::tellHeldFlow() {
  if (extraction_.heldFlowCount() == heldFlowsTold_) {
    return;
  }
  heldFlowsTold_ = extraction_.heldFlowCount();

  const HoldMeasure &hold = extraction_.previousHold();
  char flow[8], measured[8], bar[8], needed[8];
  formatFixed(flow, sizeof(flow), extraction_.heldFlowMlPerS(), 2);
  formatFixed(measured, sizeof(measured), hold.flowMlPerS(), 2);
  formatFixed(bar, sizeof(bar), hold.bar(), 1);
  formatFixed(needed, sizeof(needed), hold.neededBar(), 1);

  char line[112];
  snprintf(line, sizeof(line), "HELD FLOW %s ml/s %s | measured %s ml/s at %s bar, %s needed%s", flow,
           hold.held() ? "In - Out" : "In (default)", measured, bar, needed, hold.interrupted() ? " | paused" : "");
  consoleStart(false);   // the pump runs: the short wait
  consolePrintln(line);
}

// Nothing comes back but the weights (model/MachineEvents.h). idle: nothing runs and nothing is about to.
void MachineControl::askTare(bool idle) {
  taresAsked_++;
  events_.tareScale(idle);
}

// Short push of the encoder outside the settings mode and the profile screen: a tare, only at rest (the weight of a running extraction, or of
// its drops after the stop, must not jump) and with the scale there.
void MachineControl::tareAsked() {
  const uint32_t now = millis();
  const bool idle = !extraction_.isActive() && !extraction_.descaling() && !extraction_.hasNoWaterError() && !extraction_.settlePending() &&
                    !modes_.steaming() && !modes_.cooldown();
  if (idle && cup_.scaleReady(now)) {
    askTare(true);
  }
}

// ------------------------------------------------------------
// What the serial console asks of the control (model/ConsoleRequests.h), and the settings of the phone (replaceSettings()).

// Something runs, or has just ended (it ran in the last snapshot: its end is not published yet, so not shown): the console may
// start nothing. Nor while the machine is locked in "Descale", whatever has ended it: no calibration, no valve by hand, no change of the profiles, and no
// restart asked by the network, which would release the lock without a word.
bool MachineControl::busy() const {
  return extraction_.descaling() || modes_.steaming() || modes_.cooldown() || extraction_.isActive() || snapshot_.active || extraction_.settlePending();
}

// What the cup counter takes from the settings: the loss and the gains of the learned stop delays (tenths in the settings). Given at the
// start of the machine, at the start of an extraction (a gain changed in the menu counts from the next start) and after a phone change.
// The other places that correct the loss (CAL, weight, menu) give the loss alone on purpose: the gains must not apply earlier.
void MachineControl::applyCupSettings() {
  const Settings &settings = settings_;
  cup_.setLossMl(settings.loss);
  cup_.setFlowLearningGain(settings.flowStopGain / 10.0f);
  cup_.setScaleLearningGain(settings.scaleStopGain / 10.0f);
}

// Settings changed from the console: applied and WRITTEN at once. boilerSwitched: the change was the one of the boiler. The draft of
// the interface is replaced by the application, which asked (CoffeeMachine::applyRemoteSettings()).
// false: a block could not be written, the entry that waited included.
bool MachineControl::replaceSettings(const Settings &settings, bool boilerSwitched) {
  bool written = writeJournalEntry();   // the entry first: it was made with the old values
  calOffered_ = false;   // its estimate was made with the old values
  settings_ = settings;
  applyCupSettings();
  written = saveSettingsNow() && written;   // applies the setpoint (and its offset) too
  written = store_.saveRemote(settings_) && written;
  settingsReplaced_++;         // published in the snapshot: an event is a count
  if (boilerSwitched && settings_.boiler) {
    modes_.noteActivity(millis());   // the boiler switched on again is an action: it wakes the machine, else nothing would heat
    modes_.wakeUp();
  }
  return written;
}

bool MachineControl::profilesFree(uint32_t now) const {
  return !busy() && flashQuiet() && !manualValve_ && !extraction_.hasNoWaterError() && !settings_.utility && !restartWaits_ && !restartAsked_ &&
         !journal_.waiting() && !journal_.writePending() && !journal_.curvePending() &&
         modes_.idleFor(now, PROFILE_CHANGE_IDLE_MS);
}

void MachineControl::beforeProfilesChange() {
  learning_.flushProfile();
  saveSettingsNow();
}

// The chosen profile is found again by its slot; a slot without a profile any more gives "current_auto". CAL is no longer offered: its loss may be
// the one of a profile that is gone.
void MachineControl::profilesChanged() {
  settings_ = store_.load();
  calOffered_ = false;
  applyCupSettings();
  learning_.profilesChanged((uint8_t)settings_.profile);
  saveSettingsNow();   // the slot of the profile found, else the one that takes the slot later would be chosen with it
  settingsReplaced_++;
}

// The settings in force are to be written to the EEPROM once the user has stopped changing things for SETTINGS_SAVE_DELAY_MS (storage_: a
// block of the data flash is erased and programmed for each write, and the loop waits for it). The temperature (of the mode) is applied
// to the heater at once.
void MachineControl::saveSettings() {
  storage_.saveSettings();
  applySetpoint();
}

// The same, written at once: the extraction that starts must not be delayed by a write, and does not allow one.
bool MachineControl::saveSettingsNow() {
  const bool written = storage_.saveSettingsNow();
  applySetpoint();
  return written;
}

void MachineControl::applySetpoint() {
  const Settings &settings = settings_;
  heater_.setSetpoint((modes_.steaming() ? settings.steamingTemperature : settings.temperature) + settings.tempOffset);
  heater_.setFullPowerBelow(modes_.steaming() ? STEAM_FULL_POWER_BELOW : 0.0);
}

void MachineControl::updateCalibration(uint32_t now) {
  if (calibration_.active()) {
    calibration_.update(now, pressure_.bar(), pressure_.valid(), flow_.getVolumeIn(), pressure_.windowBar(), pressure_.windows(),
                        flow_.getVolumeOut(), cup_.scaleGrams(), cup_.scaleFresh(now));
    modes_.noteActivity(now);
  }
  const bool wasCalibrating = calibrating_;
  const bool pumpWasOn = pumpOn();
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
    // off) are one idle answer, printed over the next passes. In a series of "c opv" the pump rests between two measurements and may
    // start again at any pass: the step is still going on (flashQuiet()), so its lines keep the short wait.
    if (calibrating_ != wasCalibrating || pumpOn() != pumpWasOn) {
      consoleStart(flashQuiet());
    }
    consolePrintln(line);
  } else {
    storeOpvPressure();   // once every line is said: the one of the storage comes last
  }
}

// "c opv [count] save", complete: the mean goes to the writes that wait (a quiet pass, the pump off)
void MachineControl::storeOpvPressure() {
  float bar;
  if (calibration_.takeOpvToStore(bar)) {
    storage_.saveOpvPressure(bar);
  }
}

// Console line o (the text is ConsoleCommands'): the valve by hand. Refused when anything runs (the pump or the valve belong to it), checked
// on the real state: another command of this pass may have started a calibration.
bool MachineControl::openValve(bool open) {
  if (!open) {
    if (manualValve_) {
      manualValve_ = false;
      extraction_.setValveByHand(false);
    }
    return true;
  }
  if (valveTaken() || modes_.switchedOff()) {
    return false;
  }
  manualValve_ = true;
  extraction_.setValveByHand(true);
  return true;
}

// Console line c (opv, filter): checked again here with the real state, the snapshot of the console may be older than a command of this
// pass (the start button pushed in it: the extraction runs, the snapshot does not say so yet). The extraction and the calibration must
// never own the pump together.
bool MachineControl::startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t value) {
  if (calibration_.active() || busy() || extraction_.state() == EXTRACTION_ERROR_NO_WATER || modes_.standby() || platformContactsLost()) {
    return false;
  }
  modes_.noteActivity(now);   // no standby in the middle of it
  if ((step == PRESSURE_CAL_FLOW_SCALE || step == PRESSURE_CAL_FLOW_OPEN) && !cup_.scaleFresh(now)) {
    return false;   // nothing to weigh with: the pump does not start (the console has said why)
  }
  storeOpvPressure();   // the result of the step before, if it still waits
  calibration_.start(step, now, flow_.getVolumeIn(), value);
  return true;
}

// Console line c zero: the transducer reads 0 bar now (the user knows it: the machine at rest, the pressure let out by a flush). The ratio
// of its filtered pressure becomes the zero, kept in the EEPROM. Refused out of 0.4..0.6 V: a pressure left in the circuit, or another
// transducer.
PressureZeroAnswer MachineControl::zeroPressure() {
  PressureZeroAnswer answer = {};
  answer.bar = pressure_.bar();
  answer.before = pressure_.zeroRatio();
  answer.ratio = answer.before + answer.bar * (PRESSURE_SPAN_RATIO / PRESSURE_FULL_SCALE_BAR);
  answer.accepted = answer.ratio >= PRESSURE_ZERO_MIN_RATIO && answer.ratio <= PRESSURE_ZERO_MAX_RATIO;

  if (answer.accepted) {
    pressure_.setZeroRatio(answer.ratio);
    answer.stored = store_.savePressureZero(answer.ratio);
  }
  return answer;
}

// Console line b: the line of the transducer, then the pressure of the OPV kept by "c opv [count] save" (shown only, nothing uses it)
void MachineControl::pressureStatus(char *text, size_t size) {
  pressure_.takeStatus(text, size);
  char opv[12] = "none";
  const float bar = store_.loadOpvPressure();
  if (bar > 0.0f) {
    formatFixed(opv, sizeof(opv), bar, 2);
  }
  const size_t used = strlen(text);
  snprintf(text + used, size - used, " | OPV stored %s%s", opv, bar > 0.0f ? " bar" : "");
}

// The entry of the journal that waits is written before a value it was made with is changed by the console
bool MachineControl::writeJournalEntry() {
  return !journal_.writePending() || journal_.write();
}

bool MachineControl::setLearnedValue(const char *name, uint8_t profile, float seconds) {
  const bool entryWritten = writeJournalEntry();   // the entry first: it was made with the old delay
  if (strcmp(name, "opv") == 0) {
    return store_.saveOpvPressure(seconds) && entryWritten;   // the pressure of the OPV, only shown (console line b): not a value of the learning
  }
  return learning_.setLearnedValue(name, profile, seconds) && entryWritten;
}

// The valve held open by hand is taken back when something starts (it sets the valve for itself) or after an overpressure. The steaming
// mode does not touch the valve: it is closed here, once (the extraction, the calibration and the cooldown own the valve and the pump).
void MachineControl::updateManualValve() {
  if (manualValve_ && valveTaken()) {
    manualValve_ = false;
    if (modes_.steaming() && !calibration_.active() && !modes_.cooldown() && !extraction_.pressureLocked()) {
      extraction_.setValveByHand(false);
    }
  }
}

bool MachineControl::stopCalibration(const char *why) {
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
