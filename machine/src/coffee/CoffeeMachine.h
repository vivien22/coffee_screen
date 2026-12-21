/*
  CoffeeMachine: the application. It owns every module and connects them:

      encoder, buttons ──> input_ (UserInput) ──> user events ──> screen / extraction / settings / heater setpoint
      temperature sensor ───────> heater controller (+ flow from the extraction)
      extraction, temperature, heater ──> screen

  The modules (TemperatureSensor, HeaterController, ExtractionController, ScreenController,
  SettingsStore) do not know each other: all the decisions that involve several of them
  are here.

  The settings in force are its own (settings_): the control, the boiler, the modes, the journal and the storage read them. What the
  user is setting is a draft (editor_), read by the screen; saveSettings() / saveSettingsNow() validate it, the only way from the draft
  to the settings in force. A change the screen must animate goes through panel_
  (the editor first, then the screen told). The steaming mode, the cooldown of the boiler and the standby are modes_
  (coffee/MachineModes.h), which also tells the boiler whether it may heat.
*/

#pragma once
#include <Arduino.h>

#include "../drivers/FlowSensor.h"
#include "../drivers/PumpDimmer.h"
#include "../drivers/PressureSensor.h"
#include "../settings/Settings.h"
#include "../settings/StorageScheduler.h"
#include "ExtractionJournal.h"
#include "JournalLines.h"
#include "../pump/PressureCalibration.h"
#include "../console/SerialConsole.h"
#include "../console/ConsoleCommands.h"
#include "../platform/Perf.h"
#include "../drivers/TemperatureSensor.h"
#include "../boiler/HeaterController.h"
#include "ExtractionController.h"
#include "../display/ScreenController.h"
#include "../settings/ParameterEditor.h"
#include "ParameterPanel.h"
#include "MachineSnapshot.h"
#include "ScreenFeed.h"
#include "UserInput.h"
#include "ShotLearning.h"
#include "MachineModes.h"

class CoffeeMachine : private ConsoleHost, private UserInputHost, private MachineModesHost {
  public:
    CoffeeMachine();

    // Call in setup()
    void begin();

    // Call on every loop pass: cooperative loop, no delay().
    void update();

    // What the machine is, as taken in the last pass (after the control and the boiler, before the screen): see MachineSnapshot.h
    const MachineSnapshot &snapshot() const { return snapshot_; }

  private:
    void takeSnapshot(uint32_t now);   // end of section 3 of update(): snapshot_ from the modules, once per pass
    // User actions: the gestures are read by input_ (coffee/UserInput.h), which gives their events here
    void userEvent(const UserEvent &event) override;   // what each event does to the machine
    bool profileScreen() const override { return screen_.profileScreen(); }
    bool extractionActive() const override { return extraction_.isActive(); }
    bool flushRunning() const override { return extraction_.isFlush(); }
    void handleStartButton();  // extraction running: handleExtractionPush(); nothing running: keep the settings, volume, start
    void startExtraction(uint32_t pressTime);   // keep the settings and start the AUTO extraction
    void askTare();            // the line "TARE" on the console: the bridge or the phone app tares the scale
    void tareAtRest();         // short push of the encoder: a tare, when nothing runs and the scale is there
    void updateTareStart(uint32_t now);   // the extraction asked by the start button waits for the tared weight
    void handlePush(PushEvent pushEvent);   // short (flush; settings mode: start / validate the edit), double or long (warm up)
    void handleExtractionPush();   // what the start / stop button does while something runs: end the extraction, the flush or the warm up
    void startFlush();         // push of the select button, nothing running
    void startWarm();          // double or long push of the select button: replaces the flush
    void toggleSettingsMode(); // long push of the encoder
    void leaveSettingsMode();  // long push of the encoder, or timeout
    void endSettingsMode() override;   // the mode ends, on the machine and on the screen (also asked by modes_)
    bool readyForWater();      // a flush or a warm up can start: what was being set is kept, the volume is selected
    void navigateSettings(int16_t steps);   // settings mode, navigation: a turn goes to the next / previous parameter (wraps around)
    void toggleEdit();         // settings mode, push of the select button: navigation -> edit of the parameter shown -> validated, navigation
    bool validateParameter();  // the parameter edited is validated (CAL applied, settings saved); false: CAL went back to the volume
    void showHoldArc(uint32_t now, unsigned long held);   // the progress arc of the encoder held (nothing running)
    void captureJournal();     // the extraction is over: its line for the journal is made (and the recording of its curve stops)
    void checkPressure(uint32_t now);   // the overpressure safety: stops everything for good, journalled
    void validateCalibration();   // CAL validated: the weight goes to the journal (if changed), the loss (or barloss: learning_) is corrected
    void calibrateByWeight();     // the scale weighed the cup: the loss (or barloss: learning_) is corrected with the weight, no CAL offered
    // The steps of update(), in their order 
    void updateConsole();      // the console: its commands, the lines of the phone, the weight of the scale, the battery
    bool updateDimmer(uint32_t now, PerfScope &pass);   // the dimmer and its fault; true when this pass counts with the pump on
    uint32_t updateInputs();   // section 1: the gestures, the start that waited for the tare, the timeout of the settings mode; returns "now"
    void updateControl(uint32_t now);      // section 2: the pressure and its safety, the extraction, the cooldown, the calibration
    void updateExtraction(uint32_t now);   // (in updateControl(), not in the steaming mode)
    void updateBoiler(uint32_t now);       // section 3: the probe, the standby, the heater
    void updateScreen(uint32_t now);       // section 4: what the screen shows (fed by the snapshot), the steaming mode that starts
    void saveSettings() override;   // the draft is validated: it becomes the settings in force, which are to be saved (written SETTINGS_SAVE_DELAY_MS after the last change) and the setpoint is applied
    void correctLoss(float loss);   // a weighing corrected the loss: in force at once, and in the draft (which is not validated by it)
    void saveSettingsNow();    // the same, written at once (before an extraction starts)
    void applySetpoint();      // the temperature setpoint of the mode to the heater
    void applyCupSettings();   // the loss and the two learning gains of the settings to the cup counter (begin, start, phone)
    void updateCalibration(uint32_t now);        // the pump and the valve of a step of the calibration, its lines
    void handleValveLine(const char *line);      // console line o: the valve opened / closed by hand
    void updateManualValve();                    // the valve held by hand is taken back when something starts
    bool stopCalibration(const char *why) override;   // true if one was running (stopped)

    // What the serial console asks (ConsoleHost, console/ConsoleCommands.h)
    bool busy() const override;
    bool inStandby() const override { return modes_.standby(); }   // (asked by the console and by input_)
    void noteActivity(uint32_t now) override { modes_.noteActivity(now); }
    float flowStopDelay(uint8_t profile) override { return learning_.flowStopDelay(profile); }
    float barLoss(uint8_t profile) override { return learning_.barLoss(profile); }
    void setLearnedValue(const char *name, uint8_t profile, float seconds) override { learning_.setLearnedValue(name, profile, seconds); }
    void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) override {   // for the list of the settings
      learning_.firstDropValues(profile, delaySeconds, typicalMl);
    }
    bool usesFirstDrop(const Settings &view, uint8_t profile) override { return ShotLearning::usesFirstDrop(view, profile); }
    void applyRemoteSettings(const Settings &settings, bool boilerSwitched) override;
    bool flashQuiet() const override;   // nothing that a block operation of the flash could delay is going on
    void adjustActiveParameter(int16_t delta);

    FlowSensor flow_;
    UserInput input_;   // the encoder, the buttons and the steam switch, the settings mode: the gestures, as events
    SettingsStore store_;
    ExtractionJournal journal_;   // the line and the flow curve of the AUTO extraction, for the journal of the last extractions
    SerialConsole console_;   // the commands of the USB serial line (j = the journal, p = the performance trace)
    TemperatureSensor temperature_;
    HeaterController heater_;
    CupCounter cup_{flow_};   // the sources of the volume (flow sensors, scale) and what is learned on them (before extraction_ and learning_)
    ExtractionController extraction_;
    PressureSensor pressure_;   // the pressure transducer (read by a timer interrupt, filtered here)
    PumpDimmer dimmer_;       // the power of the pump (the SSR, after it, is switched by the extraction)
    ShotLearning learning_{extraction_, cup_, store_};   // the stop delays, barloss and first drop learned, and their writes (after both)
    Settings settings_ = {};   // the settings in force (validated), from saveSettings(): what everything but the screen reads (before storage_ and modes_)
    StorageScheduler storage_{store_, settings_, journal_, learning_};   // the writes to the data flash that can wait, and their order
    ParameterEditor editor_;   // the draft of the settings, as the user edits them, and the parameter selected
    ScreenController screen_;  // reads editor_
    ParameterPanel panel_{editor_, screen_};   // the changes of editor_ that the screen follows (after editor_ and screen_)
    PressureCalibration calibration_;   // the steps of the calibration of the pressure (console line c)
    bool calibrating_ = false;          // a step was running on the previous pass: its pump is stopped when it ends
    bool manualValve_ = false;          // the valve opened by hand (console line o)
    // The answers to the serial commands (after every module it refers to)
    ConsoleCommands commands_{{console_, editor_, store_, journal_, temperature_, extraction_, cup_, pressure_, dimmer_, flow_,
                               calibration_, *this}};

    StartSettings startSettings_;     // the settings the last extraction started with (for the journal, JournalLines.h)
    uint32_t slowPassUs_ = 0;         // the longest pass with the pump running in the extraction going on (for the journal, Journal.h)
    bool oddPass_ = false;            // the passes alternate while a journal is sent: the journal in the even ones, the screen in the odd ones
    bool pumpWasOn_ = false;          // the pump ran at the end of the previous pass (the trace of the passes with the pump on, Perf.h)
    bool tareStartPending_ = false;   // the start button was pushed, the extraction waits for the tared weight (updateTareStart)
    uint32_t tareAskedAt_ = 0;
    uint8_t scaleBattery_ = 0;        // the battery of the scale (%), from its last line (shown a moment by feed_)
    bool scaleBatteryKnown_ = false;  // a battery line was received: it is shown again when the scale goes
    MachineSnapshot snapshot_;        // taken by takeSnapshot() in every pass: the one instance
    ScreenFeed feed_{screen_, editor_};   // section 4 of update(): the screen fed by snapshot_ (and what only the screen keeps)
    // The steaming mode, the cooldown of the boiler, the standby and the time of the last action (after every module it refers to)
    MachineModes modes_{{extraction_, flow_, temperature_, settings_, calibration_, *this}};
};
