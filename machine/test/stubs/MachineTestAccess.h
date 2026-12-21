// The test accesses of the machine and of its modules: what test/test_machine.cpp reaches inside the classes it runs as a whole. Each
// class names ONE `friend struct <Class>TestAccess`, defined here, with one function per thing reached and why the public interface
// is not enough for it. The bodies of the tests do not call these structs: they call the helpers at the top of test_machine.cpp,
// which decide how a value is read or an action made (a pin, the snapshot, the console, or one of these).
//
// The order of preference (machine/CLAUDE.md, "Tests"): 1. what is seen from outside (pins[], the clock, Serial, EEPROM, the stub
// dimmer and pressure, the snapshot); 2. a public const accessor that the firmware could use too; 3. these.

#pragma once
#include "src/app/CoffeeMachine.h"

// ----- The application: its three sides -----
// CoffeeMachine publishes begin(), update() and the snapshot: all a sketch needs. The tests of the machine as a whole also look at
// the real state between two passes (the snapshot is the state of the end of the last pass) and call one side alone.
struct CoffeeMachineTestAccess {
  static MachineControl &control(CoffeeMachine &machine) { return machine.control_; }
  static UserInterface &ui(CoffeeMachine &machine) { return machine.ui_; }
  // The console and its commands: a line handled now, without the pass (and its other steps) that would read it from Serial
  static SerialConsole &console(CoffeeMachine &machine) { return machine.console_; }
  static ConsoleCommands &commands(CoffeeMachine &machine) { return machine.commands_; }
};

// ----- The control -----
struct MachineControlTestAccess {
  // Its modules. Their public interfaces are what the tests use: the state of the extraction at this very moment (after a request,
  // before the pass that would put it in the snapshot), the modes, the journal, the learning...
  static FlowSensor &flow(MachineControl &control) { return control.flow_; }
  static TemperatureSensor &probe(MachineControl &control) { return control.temperature_; }
  static HeaterController &heater(MachineControl &control) { return control.heater_; }
  static CupCounter &cup(MachineControl &control) { return control.cup_; }
  static ExtractionController &extraction(MachineControl &control) { return control.extraction_; }
  static PressureSensor &pressure(MachineControl &control) { return control.pressure_; }
  static ShotLearning &learning(MachineControl &control) { return control.learning_; }
  static ExtractionJournal &journal(MachineControl &control) { return control.journal_; }
  static PressureCalibration &calibration(MachineControl &control) { return control.calibration_; }
  static MachineModes &modes(MachineControl &control) { return control.modes_; }
  static StorageScheduler &storage(MachineControl &control) { return control.storage_; }

  // The settings in force, to change one behind the back of the interface (a loss corrected by the control while the user edits)
  static Settings &settings(MachineControl &control) { return control.settings_; }

  // The valve is held open by hand (console line o). The pin alone does not say why the valve is open.
  static bool manualValve(const MachineControl &control) { return control.manualValve_; }
  // CAL is offered and the battery of the scale, as the control holds them NOW: the tests compare the snapshot with them
  static bool calOffered(const MachineControl &control) { return control.calOffered_; }
  static uint8_t scaleBattery(const MachineControl &control) { return control.scaleBattery_; }
  static bool scaleBatteryKnown(const MachineControl &control) { return control.scaleBatteryKnown_; }
  // What makes the valve by hand and the calibration wait
  static bool busy(const MachineControl &control) { return control.busy(); }

  // The private steps behind the requests, called directly: the request (startPushed(), selectPushed()) decides on the state which
  // of them runs; a test that wants THIS one whatever the state (a flush started while one runs, a start in the standby) calls it.
  static void startExtraction(MachineControl &control, uint32_t pressTime) { control.startExtraction(pressTime); }
  static void startFlush(MachineControl &control) { control.startFlush(); }
  static void startWarm(MachineControl &control) { control.startWarm(); }
};

// ----- The modes -----
struct MachineModesTestAccess {
  // Forced, to reach a branch without the minutes or the heating that lead to it (the standby comes after STANDBY_MINUTES without
  // activity, the steaming mode through the switch and its passes)
  static bool &steaming(MachineModes &modes) { return modes.steaming_; }
  static bool &standby(MachineModes &modes) { return modes.standby_; }
  // The cooldown itself (how it ended, its water): the modes only say whether one runs
  static BoilerCooldown &cooldown(MachineModes &modes) { return modes.cooldown_; }
  // When the standby began: the screen goes off screenOffMinutes later
  static uint32_t standbySince(const MachineModes &modes) { return modes.standbySince_; }
};

// ----- What is learned -----
struct ShotLearningTestAccess {
  // barloss as it is held: barLoss(profile) loads the profile asked first, which is not a plain read
  static float barLoss(const ShotLearning &learning) { return learning.barLoss_; }
  // A learned stop delay waits to be written: forced, to have a write pending at a chosen pass
  static void setStopDelayPending(ShotLearning &learning) { learning.stopDelayPending_ = true; }
};

// ----- The writes that wait -----
struct StorageSchedulerTestAccess {
  // When the settings changed: moved back, so that their write is due now without SETTINGS_SAVE_DELAY_MS of passes
  static uint32_t &settingsChangedAt(StorageScheduler &storage) { return storage.settingsChangedAt_; }
};

// ----- The extraction and its pump -----
struct PumpControllerTestAccess {
  // When the last step of the regulation was due: the grid of the steps, which the level of the pump does not show (a step may
  // ask the same level)
  static uint32_t controlAt(const PumpController &pump) { return pump.controlAt_; }
};
struct ExtractionControllerTestAccess {
  static const PumpController &pump(const ExtractionController &extraction) { return extraction.pump_; }
  // The pump is regulated (pressure or flow) in the phase that runs
  static bool pumpRegulated(const ExtractionController &extraction) { return extraction.pumpRegulated(); }
};

// ----- The cup -----
struct CupCounterTestAccess {
  // The volume by the scale: its tare and whether the cup was disturbed, which the counter does not publish
  static ScaleVolume &scaleVolume(CupCounter &cup) { return cup.scaleVolume_; }
};

// ----- The user's side -----
struct UserInterfaceTestAccess {
  // Its parts, used through their public interfaces
  static ParameterEditor &editor(UserInterface &ui) { return ui.editor_; }
  static ScreenController &screen(UserInterface &ui) { return ui.screen_; }
  static ParameterPanel &panel(UserInterface &ui) { return ui.panel_; }
  static UserInput &input(UserInterface &ui) { return ui.input_; }
  static ScreenFeed &feed(UserInterface &ui) { return ui.feed_; }

  // What each gesture does, called directly: the real gesture is a sequence of levels on a pin over several passes (debounce, the
  // window of the double push), and most scenarios count their passes and their milliseconds
  static void handleStartButton(UserInterface &ui) { ui.handleStartButton(); }
  static void handlePush(UserInterface &ui, PushEvent event) { ui.handlePush(event); }
  static void adjustActiveParameter(UserInterface &ui, int16_t delta) { ui.adjustActiveParameter(delta); }
  static void toggleSettingsMode(UserInterface &ui) { ui.toggleSettingsMode(); }
  static void leaveSettingsMode(UserInterface &ui) { ui.leaveSettingsMode(); }
  static void toggleEdit(UserInterface &ui) { ui.toggleEdit(); }
  static void navigateSettings(UserInterface &ui, int16_t steps) { ui.navigateSettings(steps); }
  static bool validateParameter(UserInterface &ui) { return ui.validateParameter(); }

  // The last action the interface counted: the time left before the settings mode times out
  static uint32_t lastActionAt(const UserInterface &ui) { return ui.lastActionAt_; }
};

struct ParameterEditorTestAccess {
  // The draft, to change a value by hand (not the user's way: the turns of the encoder are bounded and go through the menu)
  static Settings &settings(ParameterEditor &editor) { return editor.settings_; }
};
