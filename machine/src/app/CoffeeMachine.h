/*
  CoffeeMachine: the application. It owns every module and connects them:

      encoder, buttons, steam switch ──> ui_ (UserInterface) ──> requests ──> extraction / settings in force / modes
      temperature sensor ───────> heater controller (+ flow from the extraction)
      extraction, temperature, heater, modes ──> snapshot_ ──> ui_ ──> screen

  The modules (TemperatureSensor, HeaterController, ExtractionController, UserInterface,
  SettingsStore) do not know each other: all the decisions that involve several of them
  are here.

  It is the control (step 13c of logs/architecture_plan.md): starts, stops, flush, warm up, tare, calibration, safeties, loss, journal.
  The gestures, the settings mode and the screen are ui_ (ui/UserInterface.h), which only sees the snapshot and asks through
  MachineRequests; the control never reads what the interface is doing.

  The settings in force are its own (settings_): the control, the boiler, the modes, the journal and the storage read them. What the
  user is setting is a draft, in the interface; settingsValidated() is the only way from the draft to the settings in force (the phone
  replaces both: applyRemoteSettings()). The steaming mode, the cooldown of the boiler and the standby are modes_
  (control/MachineModes.h), which also tells the boiler whether it may heat.
*/

#pragma once
#include <Arduino.h>

#include "../drivers/FlowSensor.h"
#include "../drivers/PumpDimmer.h"
#include "../drivers/PressureSensor.h"
#include "../model/Settings.h"
#include "../storage/SettingsStore.h"
#include "../storage/StorageScheduler.h"
#include "../control/ExtractionJournal.h"
#include "../control/JournalLines.h"
#include "../pump/PressureCalibration.h"
#include "../console/SerialConsole.h"
#include "../console/ConsoleCommands.h"
#include "../platform/Perf.h"
#include "../drivers/TemperatureSensor.h"
#include "../boiler/HeaterController.h"
#include "../control/ExtractionController.h"
#include "../model/MachineSnapshot.h"
#include "../model/MachineRequests.h"
#include "../ui/UserInterface.h"
#include "../control/ShotLearning.h"
#include "../control/MachineModes.h"

class CoffeeMachine : private ConsoleHost, private ConsoleRequests, private MachineRequests, private MachineModesHost {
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
    // What the interface asks (MachineRequests, ui/UserInterface.h)
    void activity(uint32_t at) override;
    void wake() override;
    void startPushed() override;   // extraction running: handleExtractionPush(); nothing running: the tare if needed, then the start
    void selectPushed(bool warm) override;   // short (flush, or its stop), double or long (warm up)
    void tareAsked() override;     // short push of the encoder: a tare, when nothing runs and the scale is there
    void steamSwitched(bool closed) override;
    void settingsValidated(const Settings &settings) override;   // the draft becomes the settings in force (but their losses)
    void cupWeightEntered(uint8_t grams, bool changed) override;   // CAL: the weight goes to the journal (if changed), the loss (or barloss: learning_) is corrected
    void startExtraction(uint32_t pressTime);   // write the settings and start the AUTO extraction
    void askTare();            // the line "TARE" on the console: the bridge or the phone app tares the scale
    void updateTareStart(uint32_t now);   // the extraction asked by the start button waits for the tared weight
    void handleExtractionPush();   // what the start / stop button does while something runs: end the extraction, the flush or the warm up
    void startFlush();         // push of the select button, nothing running
    void startWarm();          // double or long push of the select button: replaces the flush
    bool readyForWater();      // a flush or a warm up can start: the settings are written
    void captureJournal();     // the extraction is over: its line for the journal is made (and the recording of its curve stops)
    void checkPressure(uint32_t now);   // the overpressure safety: stops everything for good, journalled
    void calibrateByWeight();     // the scale weighed the cup: the loss (or barloss: learning_) is corrected with the weight, no CAL offered
    // The steps of update(), in their order 
    void updateConsole();      // the console: its commands, the lines of the phone, the weight of the scale, the battery
    bool updateDimmer(uint32_t now, PerfScope &pass);   // the dimmer and its fault; true when this pass counts with the pump on
    uint32_t updateInputs();   // section 1: the gestures (ui_), the start that waited for the tare, the timeout of the settings mode; returns "now"
    void updateControl(uint32_t now);      // section 2: the pressure and its safety, the extraction, the cooldown, the calibration
    void updateExtraction(uint32_t now);   // (in updateControl(), not in the steaming mode)
    void updateBoiler(uint32_t now);       // section 3: the probe, the standby, the heater
    void updateScreen(uint32_t now);       // section 4: the screen (ui_, fed by the snapshot), the steaming mode that starts
    void saveSettings() override;   // the settings in force are to be saved (written SETTINGS_SAVE_DELAY_MS after the last change) and the setpoint is applied
    void saveSettingsNow();    // the same, written at once (before an extraction starts)
    void applySetpoint();      // the temperature setpoint of the mode to the heater
    void applyCupSettings();   // the loss and the two learning gains of the settings to the cup counter (begin, start, phone)
    void updateCalibration(uint32_t now);        // the pump and the valve of a step of the calibration, its lines
    void updateManualValve();                    // the valve held by hand is taken back when something starts
    bool stopCalibration(const char *why) override;   // true if one was running (stopped)

    // What the serial console asks (model/ConsoleRequests.h; the settings: ConsoleHost, console/ConsoleCommands.h)
    bool busy() const;   // something runs, or has just ended: the valve by hand and the settings of the phone wait
    float flowStopDelay(uint8_t profile) override { return learning_.flowStopDelay(profile); }
    float scaleStopDelay() override { return cup_.scaleStopDelaySeconds(); }
    float barLoss(uint8_t profile) override { return learning_.barLoss(profile); }
    void setLearnedValue(const char *name, uint8_t profile, float seconds) override;   // the journal entry that waits is written first
    const Settings &settingsForChange() override;   // the draft is validated (the interface is asked), then the settings in force are given
    bool startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t level) override;   // checked again: false = refused
    bool openValve(bool open) override;   // checked again: false = refused (closing is always accepted)
    float pressureBar() override { return pressure_.bar(); }
    float pressureZero() override { return pressure_.zeroRatio(); }
    void setPressureZero(float ratio) override;
    void pressureStatus(char *text, size_t size) override { pressure_.takeStatus(text, size); }
    void probeDiagnosis(char *text, size_t size) override { temperature_.takeDiagnosis(text, size); }
    bool probeOutOfRangeLine(uint8_t index, char *text, size_t size) override { return temperature_.outOfRangeLine(index, text, size); }
    void dimmerStatus(uint32_t now, char *text, uint16_t size) override { dimmer_.takeStatus(now, text, size); }
    void writeJournalEntry();   // the entry that waits is written before a value it was made with changes
    void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) override {   // for the list of the settings
      learning_.firstDropValues(profile, delaySeconds, typicalMl);
    }
    bool usesFirstDrop(const Settings &view, uint8_t profile) override { return ShotLearning::usesFirstDrop(view, profile); }
    void applyRemoteSettings(const Settings &settings, bool boilerSwitched) override;
    bool flashQuiet() const override;   // nothing that a block operation of the flash could delay is going on

    FlowSensor flow_;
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
    Settings settings_ = {};   // the settings in force, from settingsValidated(): what everything but the interface reads (before storage_ and modes_)
    StorageScheduler storage_{store_, settings_, journal_, learning_};   // the writes to the data flash that can wait, and their order
    MachineSnapshot snapshot_;        // taken by takeSnapshot() in every pass: the one instance (before ui_)
    UserInterface ui_{*this, snapshot_};   // the gestures, the settings mode, the draft of the settings and the screen
    PressureCalibration calibration_;   // the steps of the calibration of the pressure (console line c)
    bool calibrating_ = false;          // a step was running on the previous pass: its pump is stopped when it ends
    bool manualValve_ = false;          // the valve opened by hand (console line o)
    // The answers to the serial commands (after every module it refers to)
    ConsoleCommands commands_{{console_, settings_, snapshot_, *this, *this}};

    StartSettings startSettings_;     // the settings the last extraction started with (for the journal, JournalLines.h)
    uint32_t slowPassUs_ = 0;         // the longest pass with the pump running in the extraction going on (for the journal, Journal.h)
    bool oddPass_ = false;            // the passes alternate while a journal is sent: the journal in the even ones, the screen in the odd ones
    bool pumpWasOn_ = false;          // the pump ran at the end of the previous pass (the trace of the passes with the pump on, Perf.h)
    bool tareStartPending_ = false;   // the start button was pushed, the extraction waits for the tared weight (updateTareStart)
    uint32_t tareAskedAt_ = 0;
    uint8_t scaleBattery_ = 0;        // the battery of the scale (%), from its last line (shown a moment by ui_)
    bool scaleBatteryKnown_ = false;  // a battery line was received: it is shown again when the scale goes
    uint8_t scaleBatteryLines_ = 0;   // how many were received (wraps around) and when the last one came: the interface sees the scale
    uint32_t scaleBatteryAt_ = 0;     // connect in the snapshot, and shows the battery a moment
    bool calOffered_ = false;         // the last extraction can be calibrated with the weight of its cup, not weighed: CAL is in the menu
    uint16_t calEstimateMl_ = 0;      // what it gave, the first value of CAL
    // The steaming mode, the cooldown of the boiler, the standby and the time of the last action (after every module it refers to)
    MachineModes modes_{{extraction_, flow_, temperature_, settings_, calibration_, *this}};
};
