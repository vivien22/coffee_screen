/*
  MachineControl: the control of the machine. It owns every module that measures, decides or drives, and connects them:

      requests of the user (MachineRequests) ───┐
      requests of the console (ConsoleRequests) ┼──> extraction / settings in force / modes ──> pump, valve, heater
      weights of the scale ─────────────────────┘
      temperature probe ──> heater controller (+ the flow of the extraction)
      extraction, temperature, heater, modes ──> the snapshot ──> whoever shows the machine

  What it does: starts, stops, flush, warm up, the tare, the calibration of the pressure, the safeties (their rules, and the list of
  all of them: SafetyRules.h), the loss and its corrections (CAL, the scale), the journal of the extractions, the writes to the data flash. The modules
  (TemperatureSensor, HeaterController, ExtractionController, CupCounter, ShotLearning, MachineModes...) do not know each other:
  every decision that involves several of them is here.

  It knows NOTHING of the user's side: no screen, no gesture, no serial line (the layers forbid the includes). The only ways in are
  its public members:
    - what the user asks (model/MachineRequests.h) and what the console asks (model/ConsoleRequests.h), decided here on the REAL
      state, whatever the one who asks believed (it judged on a snapshot);
    - the steps of a pass, which the application calls in their order (app/CoffeeMachine.cpp): this class has no loop of its own and
      measures no time of its own, so that the order of a pass is written in ONE place;
    - the snapshot (model/MachineSnapshot.h), taken once per pass, and the settings in force, both read only: all that the screen
      and the console know of the machine. What they must see once (the scale has just connected) is a count in the snapshot.

  And one way out: what it tells by itself (the tare asked of the scale, the samples of an extraction, the journal that changed) goes to
  model/MachineEvents.h, given by the application. Only the lines for a person (calibration, HELD FLOW) are printed here.

  The settings in force are its own (settings_): the control, the boiler, the modes, the journal and the storage read them. What
  the user is setting is a draft, in the interface; settingsValidated() is the only way from the draft to the settings in force (the
  phone replaces them: replaceSettings(), and the application replaces the draft). The steaming mode, the cooldown of the boiler and
  the standby are modes_ (MachineModes.h), which also tells the boiler whether it may heat.

  The data flash: the writes that can wait are storage_ (storage/StorageScheduler.h), run by updateStorage(); it never writes
  while the pump may have to stop (flashQuiet()), and the application adds when the screen allows it. The writes that cannot wait
  (the settings before a start, the journal entry before a value it was made with changes) are done here, at once.

  On the ESP32 this is the control task: the requests become messages of a queue, the snapshot a copy taken under a mutex.
*/

#pragma once
#include <Arduino.h>

#include "../../hw/drivers/FlowSensor.h"
#include "../../hw/drivers/PumpDimmer.h"
#include "../../hw/drivers/PressureSensor.h"
#include "../../hw/drivers/TemperatureSensor.h"
#include "../../hw/drivers/WaterLevel.h"
#include "../../common/model/Settings.h"
#include "../../common/model/MachineSnapshot.h"
#include "../../common/model/MachineEvents.h"
#include "../../common/model/MachineRequests.h"
#include "../../common/model/ConsoleRequests.h"
#include "../storage/SettingsStore.h"
#include "../storage/StorageScheduler.h"
#include "../pump/PressureCalibration.h"
#include "../boiler/HeaterController.h"
#include "ExtractionJournal.h"
#include "JournalLines.h"
#include "ExtractionController.h"
#include "PastCoffees.h"
#include "ShotLearning.h"
#include "MachineModes.h"
#include "MachineSwitch.h"

class MachineControl : public MachineRequests, public ConsoleRequests, private MachineModesHost {
  public:
    explicit MachineControl(MachineEvents &events);   // events: who is told the tare, the samples, the journal (model/MachineEvents.h)

    // ----- The start, in this order. The application records why the board restarted between the first two, and the interface
    // shows its welcome picture between the last two (the sensors start under it).
    void beginOutputs();   // the heater, the pump and the valve off, before anything else
    void loadSettings();   // the settings in force, from the data flash
    bool beginSwitch();    // the ON/OFF switch as it is now. true: the machine is off, the screen is to stay dark
    void beginSensors();   // the probe, the flow sensors, the transducer; the setpoint, the loss, what was learned; the first snapshot

    // ----- What the machine is: read only -----
    // As taken in the last pass (after the control and the boiler, before the screen): see MachineSnapshot.h
    const MachineSnapshot &snapshot() const { return snapshot_; }
    // What the machine learned, for the list of the console: published by the learning when a value changes (model/LearnedValues.h)
    const LearnedValues &learned() const { return learning_.learned(); }
    const Settings &settings() const { return settings_; }   // in force
    const Journal &journal() const { return journal_.journal(); }   // the last extractions, as the console sends them

    // ----- What the user asks (MachineRequests, sent by ui/UserInterface) -----
    void activity(uint32_t at) override;
    void wake() override;
    void startPushed() override;   // extraction running: handleExtractionPush(); nothing running: the start, at once (and the tare if needed)
    void stopAsked() override;     // the console: what runs is ended, on the real state; nothing else can come of it
    void selectPushed(bool warm) override;   // short (flush, or its stop), double or long (warm up); no water with a utility
    void tareAsked() override;     // short push of the encoder: a tare, when nothing runs and the scale is there
    void pastCoffeesTurned(int16_t older, bool overResult) override { pastCoffees_.turn(older, overResult, millis()); }
    void pastCoffeesClosed() override { pastCoffees_.close(); }
    void pressureTurned(int16_t steps) override { extraction_.turnPressure(steps, millis()); }
    void steamSwitched(bool closed) override;
    void settingsValidated(const Settings &settings) override;   // the draft becomes the settings in force (but their losses)
    void lossReset() override;
    void cupWeightEntered(uint8_t grams, bool changed) override;   // CAL: the weight goes to the journal (if changed), the loss (or barloss: learning_) is corrected

    // ----- What the serial console asks (ConsoleRequests, sent by console/ConsoleCommands) -----
    bool flashQuiet() const override;   // nothing that a block operation of the flash could delay is going on
    bool setLearnedValue(const char *name, uint8_t profile, float seconds) override;   // the journal entry that waits is written first
    bool startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t value) override;   // checked again: false = refused
    bool stopCalibration(const char *why) override;   // true if one was running (stopped)
    bool openValve(bool open) override;   // checked again: false = refused (closing is always accepted)
    PressureZeroAnswer zeroPressure() override;
    void pressureStatus(char *text, size_t size) override;   // with the pressure of the OPV that is stored
    void probeDiagnosis(char *text, size_t size) override;   // with the longest time without a reading, and how often it cut the heater
    bool probeOutOfRangeLine(uint8_t index, char *text, size_t size) override { return temperature_.outOfRangeLine(index, text, size); }
    void dimmerStatus(uint32_t now, char *text, uint16_t size) override { dimmer_.takeStatus(now, text, size); }
    void waterStatus(char *text, uint16_t size) override { waterLevel_.takeStatus(text, size); }
    void traceBoiler(bool on) override;
    bool boilerTraced() const override { return boilerTraced_; }

    // The settings changed from the phone replace those in force: applied and WRITTEN at once (the entry of the journal that waits
    // first). Asked by the application, which replaces the draft of the interface too: not a request of the console alone.
    bool replaceSettings(const Settings &settings, bool boilerSwitched);

    // The profiles of a board that keeps them in files (model/ProfileKeeper.h; not the Nano R4), changed by the application at rest only.
    // profilesFree(): nothing runs nor has just ended, no utility is chosen, the last coffee is written, and nobody has touched the machine for PROFILE_CHANGE_IDLE_MS.
    bool profilesFree(uint32_t now) const;
    void beforeProfilesChange();   // what waits for the profiles as they are is written
    void profilesChanged();        // the settings and the learned values are read again: the places in the menu may have moved

    // ----- The steps of a pass, in the order the application calls them (app/CoffeeMachine.cpp: update()) -----
    // What came by the serial line
    void scaleWeight(float grams, uint32_t at) { cup_.sample(grams, at); }   // a weight of the Bluetooth scale (volume/Scale.h)
    void scaleBatteryArrived(uint8_t percent, uint32_t at);   // its battery: the scale has just connected

    void updatePressure(uint32_t now);   // the transducer, filtered, and the overpressure safety
    // What drives the pump and the valve: the extraction, the cooldown, the calibration, the valve by hand. consoleFree: the console is not
    // sending the journal, the samples of the extraction may be printed (LiveSamples.h)
    void updateWater(uint32_t now, bool consoleFree);

    bool pumpOn() const { return extraction_.pumpLevel() > 0; }
    void updateDimmer(uint32_t now);     // the level of the extraction to the dimmer (drivers/PumpDimmer.h); at rest, the water of the tank
    void checkDimmerFault();             // the dimmer hung while the pump runs: everything stops
    void checkContactsFault();           // the buttons are not read any more while the pump runs: the same
    void checkMachineSwitch(uint32_t now);   // the ON/OFF switch, on a board that stays powered: off = everything stops, back on = updateStorage() restarts the board

    void checkSteamTimeout(uint32_t now) { modes_.checkSteamTimeout(now); }   // the steaming mode forgotten: back to the brewing, through the cooldown

    // The writes to the data flash that waited: ONE block at most, none while the pump may have to stop (flashQuiet()), and none
    // unless the application says the screen allows it (screenQuiet). snapshotStale(): the snapshot of the last pass no longer says
    // what the machine is, in a way the screen will draw in this very pass.
    bool snapshotStale() const;
    void askRestart() { restartAsked_ = true; }   // the board restarts by itself, once nothing runs and nobody touches the machine (updateStorage())
    // The machine switched on again (checkMachineSwitch()): what waits is written without its delays, one block per pass too, then the board
    // restarts here (it does not return), after MACHINE_RESTART_WAIT_MS at most.
    void updateStorage(uint32_t now, bool screenQuiet);

    // The past coffees the user looks at, read from the data flash: ONE reading per pass at most, with the pump off, and drawn in a later
    // pass. true if this pass has read something.
    bool readPastCoffee(uint32_t now);

    void updateProbe(uint32_t now) { temperature_.update(now); }
    void updateStandby(uint32_t now) { modes_.updateStandby(now); }   // before the heater: an extraction wakes the machine
    void updateHeater(uint32_t now, bool consoleFree);   // with what the modes allow. consoleFree: as updateWater(), for the trace of the boiler

    void takeSnapshot(uint32_t now);     // what the machine is now: snapshot_ from the modules, once per pass (again if the steaming mode starts)

    // After the screen was fed: the steaming mode asked starts once nothing is going on (true: it has started; the snapshot is to be
    // taken again, so that the interface sees it in this very pass). Not before the line of the extraction is made for the journal: the
    // extraction is not updated in the mode, so a dimmer fault, found after its step of the pass, would have no line until the mode ends.
    bool enterSteamingWhenFree(uint32_t now) { return !journal_.waiting() && modes_.enterSteamingWhenFree(now); }

    // The pass that began at startedAtUs (micros()) ran with the pump on from its start to its end: the longest one of the extraction
    // going on is kept for its line of the journal
    void notePumpPass(uint32_t startedAtUs);

  private:
    friend struct MachineControlTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    void startExtraction(uint32_t pressTime);   // write the settings and start the extraction of the profile in force
    void tellHeldFlow();   // the line "HELD FLOW ..." on the console, once, when a phase takes the flow of the one before
    void askTare(bool idle);   // the scale is to be tared, and counted for the snapshot (idle: nothing is starting)
    void handleExtractionPush();   // what the start / stop button does while something runs: end the extraction, the flush or the warm up
    void startFlush();         // push of the select button, nothing running
    void startWarm();          // double or long push of the select button: replaces the flush
    bool readyForWater();      // a flush or a warm up can start: the settings are written
    void captureJournal();     // the extraction is over: its line for the journal is made (and the recording of its curve stops)
    void checkPressure(uint32_t now);   // the overpressure safety: stops everything for good, journalled
    void checkUtility();                // the faults that pause "Descale", a flush against the blind basket
    void checkBlindStart();             // the extraction started before it was known that the transducer gives nothing
    PauseReason descaleFault() const;   // the fault that keeps "Descale" paused
    void calibrateByWeight();     // the scale weighed the cup: the loss (or barloss: learning_) is corrected with the weight, no CAL offered
    void tellBoilerStep(bool consoleFree);      // the trace of the boiler, when it is on: the step this pass made
    void takePressureCurve(bool justStopped);   // (in takeSnapshot())
    void updateExtraction(uint32_t now, bool consoleFree);   // (in updateWater(), not in the steaming mode)
    void saveSettings();       // the settings in force are to be saved (written SETTINGS_SAVE_DELAY_MS after the last change) and the setpoint is applied
    bool tankEmpty();               // the sensor of the tank reads 0 %
    bool waterRefused() override;   // (MachineModesHost) nothing that needs water starts: the tank is empty, no button could stop the pump, or the machine is off
    bool saveSettingsNow();    // the same, written at once (before an extraction starts)
    void applySetpoint() override;   // (MachineModesHost) the temperature setpoint of the mode to the heater
    void applyCupSettings();   // the loss and the two learning gains of the settings to the cup counter (begin, start, phone)
    void updateCalibration(uint32_t now);        // the pump and the valve of a step of the calibration, its lines
    void storeOpvPressure();                     // the result of "c opv [count] save", if there is one, to the writes that wait
    void updateManualValve();                    // the valve held by hand is taken back when something starts
    // The temperature the user sees: the probe is screwed on the boiler, hotter than the water at the grouphead by the offset
    double shownCelsius() const { return temperature_.celsius() - settings_.tempOffset; }
    bool busy() const;   // something runs, or has just ended: the valve by hand and the calibration wait
    bool valveTaken() const { return busy() || calibration_.active() || extraction_.pressureLocked(); }   // not to be held by hand
    bool writeJournalEntry();   // the entry that waits is written before a value it was made with changes

    MachineEvents &events_;
    FlowSensor flow_;
    SettingsStore store_;
    ExtractionJournal journal_{events_};   // the line and the flow curve of the AUTO extraction, for the journal of the last extractions
    TemperatureSensor temperature_;
    HeaterController heater_;
    bool probeSilent_ = false;        // SafetyRules::probeSilentHeaterOff() in the last pass
    uint16_t probeCuts_ = 0;          // how many times it began since the start (command p)
    bool boilerTraced_ = false;       // the trace of the boiler is on (console line t)
    bool boilerRestartUntold_ = false;   // the model restarted at a step that was not taken: said with the next one
    CupCounter cup_{flow_};   // the sources of the volume (flow sensors, scale) and what is learned on them (before extraction_ and learning_)
    ExtractionController extraction_;
    PressureSensor pressure_;   // the pressure transducer (read by a timer interrupt, filtered here)
    PumpDimmer dimmer_;       // the power of the pump (the SSR, after it, is switched by the extraction)
    WaterLevel waterLevel_;   // the water of the tank, on the bus of the dimmer
    ShotLearning learning_{extraction_, cup_, store_};   // the stop delays, barloss and first drop learned, and their writes (after both)
    Settings settings_ = {};   // the settings in force, from settingsValidated(): what everything but the interface reads (before storage_ and modes_)
    StorageScheduler storage_{store_, settings_, journal_, learning_, events_};   // the writes to the data flash that can wait, and their order
    MachineSnapshot snapshot_;        // taken by takeSnapshot() in every pass: the one instance
    MachineSwitch switch_;            // the ON/OFF switch of the machine (always on where it cuts the board: the Nano R4)
    bool restartWaits_ = false;       // it was switched on again: the board restarts once what waits is written (updateStorage())
    bool restartAsked_ = false;       // the link wants a restart: the same, but at rest only (restartAtRest())
    bool restartResting_ = false;     // that rest has begun, at restartAskedAt_
    bool restartAtRest(uint32_t now);
    bool faultLatched() const;
    uint32_t restartAskedAt_ = 0;     // since when
    PressureCalibration calibration_;   // the steps of the calibration of the pressure (console line c)
    bool calibrating_ = false;          // a step was running on the previous pass: its pump is stopped when it ends
    bool manualValve_ = false;          // the valve opened by hand (console line o)

    PastCoffees pastCoffees_{journal_.journal()};   // those the user looks at again (after journal_)
    bool pastReadNow_ = false;        // readPastCoffee() has read something in this pass
    StartSettings startSettings_;     // the settings the last extraction started with (for the journal, JournalLines.h)
    uint8_t heldFlowsTold_ = 0;       // the flows held (extraction_.heldFlowCount()) already told on the console
    uint32_t slowPassUs_ = 0;         // the longest pass with the pump running in the extraction going on (for the journal, Journal.h)
    uint8_t scaleBattery_ = 0;        // the battery of the scale (%), from its last line
    bool scaleBatteryKnown_ = false;  // a battery line was received: it is shown again when the scale goes
    uint8_t taresAsked_ = 0;   // how many tares were asked of the scale (wraps around)
    uint8_t scaleBatteryLines_ = 0;   // how many were received (wraps around) and when the last one came: the interface sees the scale
    uint32_t scaleBatteryAt_ = 0;     // connect in the snapshot, and shows the battery a moment
    uint8_t settingsReplaced_ = 0;    // how many times the settings in force were replaced from the phone (wraps around): the snapshot
    bool calOffered_ = false;         // the last extraction can be calibrated with the weight of its cup, not weighed: CAL is in the menu
    uint16_t calEstimateMl_ = 0;      // what it gave, the first value of CAL
    // The steaming mode, the cooldown of the boiler, the standby and the time of the last action (after every module it refers to)
    MachineModes modes_{{extraction_, flow_, temperature_, settings_, calibration_, *this}};
};
