// CoffeeMachine.cpp: the start and the pass of the main loop (who runs when), and what a change of the settings from the console asks
// of the control and the interface together (ConsoleHost).

#include "CoffeeMachine.h"
#include "../core/storage/BootLog.h"
#include "../hw/platform/ConsoleOut.h"
#include "../hw/platform/Platform.h"

// Start order matters: the outputs (heater, pump, valve) are switched off first, then the saved settings are loaded
// and every module is started with them.
void CoffeeMachine::begin() {
  console_.begin();
  if (link_ != nullptr) {
    console_.setSource(link_);
  }

  control_.beginOutputs();   // first: heater, pump and valve off

  bootLogRecord(platformResetCause(), platformTraceRead());   // why the board restarted (command p): kept in RAM, written later
  platformTraceCommand(TRACE_COMMAND_NONE);
  platformTrace(TRACE_OTHER);

  if (profiles_ != nullptr) {
    profiles_->begin();      // before the settings: they are those of the profiles there are
  }
  control_.loadSettings();

  ui_.begin(control_.settings(), control_.beginSwitch());   // the welcome picture is shown from here, for WELCOME_MS (nothing with the machine off)

  // The sensors start while the picture is shown (the probe waits 100 ms): the screen stays dark for less time
  // afterwards. The encoder does not: a push during the picture must not start anything.
  control_.beginSensors();   // (ends with the first snapshot: what the first screen shows, what the gestures of the first pass are judged on)

  ui_.showFirstScreen();
  control_.activity(millis());

  if (link_ != nullptr) {
    link_->begin();   // last: the machine is whole without it
  }
}

// One pass of the main loop, called as often as possible (no delay anywhere). A row of steps, in this order:
//   console, inputs (1), pressure and control (2), dimmer, storage, probe and boiler (3), snapshot, screen (4).
// On the ESP32 the steps of the control and those of the interface will be the bodies of two tasks; the mechanisms of the R4 (oddPass_,
// TaskScope, PerfScope, platformTrace, the journal sent in pieces) stay until then.
void CoffeeMachine::update() {
  PerfScope pass(PERF_LOOP);   // the time of this pass, console included, until the end of update()
  const uint32_t passStart = micros();

  // The two longest tasks of a pass never share one: the journal goes on (a search of a curve in the data flash, ~29 ms) in the even
  // passes, the screen draws (up to ~26 ms) in the odd ones, while a journal is being sent (else it draws in every pass). A pass lasts
  // well under 1 ms otherwise: either waits that much at most. Both together could have made a pass of ~55 ms, longer than the period
  // of the pump regulation (50 ms).
  oddPass_ = !oddPass_;

  // ----- Console -----
  // How long this pass may wait for whoever reads the console, in all (platform/ConsoleOut.h): every answer and every line printed
  // until the end of the pass draws on it. The state now says which budget; an answer printed after something started says its own.
  consolePassStart(control_.flashQuiet());
  updateConsole();

  // ----- 1. User actions -----
  const uint32_t now = updateInputs();
  tellLink();   // at once: a gesture may have started the pump

  // ----- 2. Pressure and flow sensors (every pass), then the extraction and the cooldown (not in the steaming mode: no extraction) -----
  updateControl(now);

  // ----- The pump dimmer -----
  const bool pumpPass = updateDimmer(now, pass);
  commands_.answerRequests(now);     // the commands p, e, h, d and l of the serial console
  control_.checkSteamTimeout(now);   // the steaming mode forgotten: back to the brewing, through the cooldown

  // ----- Storage -----
  updateStorage(now);

  // ----- 3. Temperature, standby and heater -----
  updateBoiler(now);

  // What the machine is now, for what shows it (MachineSnapshot.h): the control and the boiler are done for this pass
  control_.takeSnapshot(now);

  // ----- 4. What the screen shows: fed by the snapshot alone (ui/UserInterface.h), then drawn -----
  updateScreen(now);

  // ----- The answer to a gesture of the console: what the machine is AFTER it (the snapshot, the interface), the steaming mode included -----
  commands_.answerGesture();

  tellLink();
  perfEndTasks(pumpPass);
  if (pumpPass) {
    control_.notePumpPass(passStart);   // the longest of an extraction goes to its line of the journal
  }
}

// Console step of update(): answers the commands, takes the lines and the weight the phone sent (reads millis() itself).
void CoffeeMachine::updateConsole() {
  platformTrace(TRACE_CONSOLE);
  {
    TaskScope task(TASK_CONSOLE);
    console_.update(control_.journal(), control_.flashQuiet(), !oddPass_);   // answers a command of the serial line (reads only)
    // A turn of the line g lasts one pass per detent: the lines that follow wait for its end (at most GESTURE_TURN_MAX passes), they were
    // written for what the machine is after it
    const bool turning = ui_.remotePending();
    if (const char *line = turning ? nullptr : console_.takeSettingsLine()) {
      consoleStart(control_.flashQuiet());
      commands_.handleSettingsLine(line);
    }
    if (const char *line = turning ? nullptr : console_.takeCalibrationLine()) {
      consoleStart(control_.flashQuiet());
      commands_.handleCalibrationLine(line, millis());
    }
    if (const char *line = turning ? nullptr : console_.takeValveLine()) {
      consoleStart(control_.flashQuiet());
      commands_.handleValveLine(line);
    }
    if (const char *line = turning ? nullptr : console_.takeTraceLine()) {
      consoleStart(control_.flashQuiet());
      commands_.handleTraceLine(line);
    }
    if (const char *line = turning ? nullptr : console_.takeGestureLine()) {
      consoleStart(control_.flashQuiet());
      commands_.handleGestureLine(line);   // made in section 1 of this pass, answered at its end
    }
    float grams;
    if (console_.takeWeight(grams)) {
      control_.scaleWeight(grams, millis());   // a weight of the Bluetooth scale, sent by the phone app (volume/Scale.h)
    }
    uint8_t battery;
    if (console_.takeBattery(battery)) {
      control_.scaleBatteryArrived(battery, millis());   // the scale has just connected: the interface sees it in the snapshot
    }
    takeFromLink();
  }
}

// The same two, from the scale the board holds itself. The time of a weight is the one it is taken at, as for a line of the console: each pass
// takes the newest one, a pass (some ms) after its arrival.
void CoffeeMachine::takeFromLink() {
  if (link_ == nullptr) {
    return;
  }
  uint8_t battery;
  if (link_->takeBattery(battery)) {
    control_.scaleBatteryArrived(battery, millis());
  }
  float grams;
  if (link_->takeWeight(grams)) {
    control_.scaleWeight(grams, millis());
  }
}

void CoffeeMachine::tellLink() {
  if (link_ != nullptr) {
    const MachineSnapshot &machine = control_.snapshot();
    link_->machineIs({control_.flashQuiet(), machine.machineOff, machine.temperatureValid, machine.celsius, control_.settings().boiler, machine.probeSilent});
  }
}

// Section 1 of update(). The gestures (ui/UserInterface.h), judged on the snapshot of the last pass; what they ask of the control is
// done at once (its requests): encoder, its hold, select button, start button, steam switch. Done before reading the clock: an
// action may start an extraction, whose start time must not be later than "now".
uint32_t CoffeeMachine::updateInputs() {
  platformTrace(TRACE_INPUTS);
  {
    TaskScope task(TASK_INPUTS);
    ui_.pollInputs();
  }

  // Read AFTER the gestures: an extraction that started there took its own times from millis() (and may have written the settings: a
  // block of the data flash takes about 50 ms). A "now" older than the start of the phase would make every elapsed time of this pass
  // wrap around to about 49 days (no-flow safety: "no water", the timed phases ended at once).
  const uint32_t now = millis();

  ui_.checkSettingsTimeout(now);
  ui_.checkPastCoffeeTimeout(now);
  ui_.checkProfileChoice();
  return now;
}

// Section 2 of update(): the pressure and its safety, then the extraction and the cooldown of the boiler (not in the steaming mode), the
// calibration of the pressure.
void CoffeeMachine::updateControl(uint32_t now) {
  {
    TaskScope task(TASK_PRESSURE);
    control_.updatePressure(now);
    commands_.answerPressure();   // the command b of the serial console
  }

  platformTrace(TRACE_EXTRACTION);
  {
    TaskScope task(TASK_EXTRACTION);
    control_.updateWater(now, !console_.sendingJournal());
  }
}

// Dimmer step of update(): the level of the extraction to the dimmer, its fault. Returns pumpPass (the pass counts with the pump on).
bool CoffeeMachine::updateDimmer(uint32_t now, PerfScope &pass) {
  platformTrace(TRACE_DIMMER);
  // A pass counts in the loop time with the pump on (command p) when the pump ran from its start to its end: not the pass that starts
  // it (the settings are written before the pump starts, ~50 ms: the regulation has not begun) nor the one that stops it
  const bool pumpOn = control_.pumpOn();
  const bool pumpPass = pumpOn && pumpWasOn_;   // the task times of this pass count with the pump on by the same rule (perfEndTasks())
  if (pumpPass) {
    pass.also(PERF_LOOP_PUMP);
  }
  pumpWasOn_ = pumpOn;
  {
    TaskScope task(TASK_DIMMER);
    control_.updateDimmer(now);
  }
  control_.checkDimmerFault();
  control_.checkContactsFault();
  control_.checkMachineSwitch(now);
  return pumpPass;
}

// Storage step of update(): the settings, the journal, the learned values and the curves that wait for a quiet moment
// (storage/StorageScheduler.h). The control never writes while the pump may have to stop; what is decided here is when the SCREEN
// allows a block (~50 ms without a drawing):
//   - not while it animates;
//   - not in the pass where the snapshot is about to change what it shows (the final volume after the stop, a change of mode: the
//     fade is not in animating() yet). The next pass may write.
// The board restarts from here once the machine is switched on again (MachineControl::updateStorage()).
void CoffeeMachine::updateStorage(uint32_t now) {
  platformTrace(TRACE_FLASH);
  bool hasRead;
  {
    TaskScope task(TASK_RECALL);
    hasRead = control_.readPastCoffee(now);   // for the user who looks at them: long, so nothing is written in that pass
  }
  if (link_ != nullptr && link_->restartAsked()) {
    control_.askRestart();
  }
  {
    TaskScope task(TASK_FLASH);
    const bool screenQuiet = !hasRead && !ui_.animating() && !control_.snapshotStale();
    if (screenQuiet) {
      changeProfile(now);
    }
    control_.updateStorage(now, screenQuiet);
  }
}

// Never under a coffee, a flush, a value being set, a profile being chosen, a result or a past coffee on the screen: the change waits, and the one who sent
// it gives it up after a few seconds. The screen, the draft and the settings then follow as after a change from the phone.
void CoffeeMachine::changeProfile(uint32_t now) {
  if (profiles_ == nullptr || !profiles_->changeWaits() || !control_.profilesFree(now) || !ui_.showsRest()) {
    return;
  }
  ui_.validateDraft();
  control_.beforeProfilesChange();
  if (profiles_->applyChange()) {
    control_.profilesChanged();
    ui_.profilesReplaced(control_.settings());
  } else {
    control_.beforeProfilesChange();   // the settings are written again, if the change blanked some before the flash refused it
  }
}

// Section 3 of update(): the probe, then the standby (an extraction wakes the machine), then the heater with what the modes allow.
void CoffeeMachine::updateBoiler(uint32_t now) {
  platformTrace(TRACE_PROBE);
  {
    TaskScope task(TASK_PROBE);
    control_.updateProbe(now);
  }

  TaskScope heaterTask(TASK_HEATER);
  control_.updateStandby(now);
  platformTrace(TRACE_HEATER);
  control_.updateHeater(now, !console_.sendingJournal());
}

// Section 4 of update(): what the screen shows, from the snapshot, then the drawing of what changed.
void CoffeeMachine::updateScreen(uint32_t now) {
  platformTrace(TRACE_SCREEN);
  {
    TaskScope showTask(TASK_SHOW);
    ui_.keepLockedProfile(control_.settings());
    ui_.showMachine();
    if (control_.enterSteamingWhenFree(now)) {   // here: what ended in this pass has been shown and journalled
      control_.takeSnapshot(now);   // the steaming mode starts: the settings mode is left, and the status shows it in this very pass
      ui_.followMachine();
    }
    ui_.showStatus();   // the temperature, the heater, the settings mode, the pressure
  }
  if (oddPass_ || !console_.sendingJournal()) {   // (the journal goes on in the other passes: see update())
    PerfScope drawing(PERF_SCREEN);
    TaskScope task(TASK_SCREEN);
    ui_.draw(now);
    perfTask(TASK_GRAPH, ui_.takeGraphMicros());   // 0 in the passes that draw no graph: only the longest time is kept
    perfTask(TASK_RING, ui_.takeRingMicros());
  }
}

// ------------------------------------------------------------
// A setting changed from the console (ConsoleHost): the two sides it concerns, in the order that loses nothing.

// What the user was setting on the machine is validated first: the value of the console is then built from settings in force that
// hold it.
const Settings &CoffeeMachine::settingsForChange() {
  ui_.validateDraft();
  return control_.settings();
}

// The control applies and writes them; then the draft is replaced too: what was being set on the machine is kept (it is in settings),
// the settings mode is left and the volume is selected.
bool CoffeeMachine::applyRemoteSettings(const Settings &settings, bool boilerSwitched) {
  const bool written = control_.replaceSettings(settings, boilerSwitched);
  ui_.settingsReplaced(settings);
  return written;
}
