/*
  CoffeeMachine: the application. It owns every module and connects them:

      encoder, buttons ──> user actions ──> screen / extraction / settings / heater setpoint
      temperature sensor ───────> heater controller (+ flow from the extraction)
      extraction, temperature, heater ──> screen

  The modules (TemperatureSensor, HeaterController, ExtractionController, ScreenController,
  SettingsStore) do not know each other: all the decisions that involve several of them
  are here.

  The settings in force are its own (editor_): the screen only reads them, and a change it must animate goes through panel_
  (the editor first, then the screen told).
*/

#pragma once
#include <Arduino.h>

#include "../drivers/CJMCU111.h"
#include "../drivers/StartButton.h"
#include "../drivers/SteamSwitch.h"
#include "../drivers/FlowSensor.h"
#include "../drivers/PumpDimmer.h"
#include "../drivers/PressureSensor.h"
#include "../settings/Settings.h"
#include "ExtractionJournal.h"
#include "../boiler/BoilerCooldown.h"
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

class CoffeeMachine : private ConsoleHost {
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
    // User actions
    void pollEncoder();        // the turns of the encoder and its long push
    void pollSelectButton();   // the select button: flush, warm up, edit / validate in the settings mode (see the .cpp)
    void pollStartButton();    // the start / stop button: acts on the push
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
    void endSettingsMode();    // the mode ends, on the machine and on the screen
    bool readyForWater();      // a flush or a warm up can start: what was being set is kept, the volume is selected
    void navigateSettings(int16_t steps);   // settings mode, navigation: a turn goes to the next / previous parameter (wraps around)
    void toggleEdit();         // settings mode, push of the select button: navigation -> edit of the parameter shown -> validated, navigation
    bool validateParameter();  // the parameter edited is validated (CAL applied, settings saved); false: CAL went back to the volume
    void showHoldArc(uint32_t now);   // the progress arc of the encoder held (nothing running)
    void pollSteamSwitch();    // a move of the steam switch: closed asks for the steaming mode, open leaves it
    void enterSteamingWhenFree(uint32_t now);   // the mode asked for starts once nothing is going on
    void enterSteaming();
    void leaveSteaming();      // back to the brewing through the cooldown of the boiler (the switch opened, or the mode timed out)
    void updateCooldown(uint32_t now);
    void stopCooldown();       // stopped from outside: the brewing screen comes back
    void captureJournal();     // the extraction is over: its line for the journal is made (and the recording of its curve stops)
    void checkPressure(uint32_t now);   // the overpressure safety: stops everything for good, journalled
    void validateCalibration();   // CAL validated: the weight goes to the journal (if changed), the loss is corrected
    void calibrateByWeight();     // the scale weighed the cup: the loss is corrected with the weight, no CAL offered
    void updateExtraction(uint32_t now);   // sections 2 and 4 of update()
    void showExtraction(uint32_t now);
    void showWeighedArc(uint32_t now);   // the progress arc of an extraction weighed by the scale
    void showWeightArc(uint32_t now);    // its main phase: the weight in the cup against the target
    void saveSettings();       // the settings are to be saved (written SETTINGS_SAVE_DELAY_MS after the last change) and the setpoint is applied
    void saveSettingsNow();    // the same, written at once (before an extraction starts)
    void applySetpoint();      // the temperature setpoint of the mode to the heater
    void updateCalibration(uint32_t now);        // the pump and the valve of a step of the calibration, its lines
    bool stopCalibration(const char *why) override;   // true if one was running (stopped)

    // What the serial console asks (ConsoleHost, console/ConsoleCommands.h)
    bool busy() const override;
    bool inStandby() const override { return standby_; }
    void noteActivity(uint32_t now) override { lastActivityAt_ = now; }
    float flowStopDelay(uint8_t profile) override;
    float barLoss(uint8_t profile) override;
    void setLearnedValue(const char *name, uint8_t profile, float seconds) override;
    void applyRemoteSettings(const Settings &settings, bool boilerSwitched) override;
    void writeFlash(uint32_t now);   // the writes to the data flash that are due, one block operation at most per pass, never during an extraction
    bool flashQuiet() const override;   // nothing that a block operation of the flash could delay is going on
    void wakeUp();             // end of the standby: the heater works again, the real screen comes back
    void adjustActiveParameter(int16_t delta);

    FlowSensor flow_;
    CJMCU111 encoder_;
    SettingsStore store_;
    ExtractionJournal journal_;   // the line and the flow curve of the AUTO extraction, for the journal of the last extractions
    SerialConsole console_;   // the commands of the USB serial line (j = the journal, p = the performance trace)
    TemperatureSensor temperature_;
    HeaterController heater_;
    ExtractionController extraction_;
    PressureSensor pressure_;   // the pressure transducer (read by a timer interrupt, filtered here)
    PumpDimmer dimmer_;       // the power of the pump (the SSR, after it, is switched by the extraction)
    ParameterEditor editor_;   // the settings being edited and the parameter selected: the one owner of the settings in force
    ScreenController screen_;  // reads editor_
    ParameterPanel panel_{editor_, screen_};   // the changes of editor_ that the screen follows (after editor_ and screen_)
    BoilerCooldown cooldown_; // the cooldown of the boiler after the steaming mode
    PressureCalibration calibration_;   // the steps of the calibration of the pressure (console line c)
    bool calibrating_ = false;          // a step was running on the previous pass: its pump is stopped when it ends
    // The answers to the serial commands (after every module it refers to)
    ConsoleCommands commands_{{console_, editor_, store_, journal_, temperature_, extraction_, pressure_, dimmer_, flow_,
                               calibration_, *this}};

    bool wasExtracting_;   // to show the final values of an extraction
    ExtractionState lastState_ = EXTRACTION_IDLE;   // state seen while the extraction was active (to know if a flush ended)
    StartButton selectButton_{PIN_SELECT_BUTTON};
    // What the push of the select button that is going on may still do (at LONG_PUSH_MS or at its release)
    enum SelectHold : uint8_t { SELECT_NOTHING, SELECT_FLUSH, SELECT_SETTINGS };
    SelectHold selectHold_ = SELECT_NOTHING;
    bool selectClicked_ = false;        // a push that a second one may follow (flush, settings mode) was released at selectReleasedAt_
    uint32_t selectReleasedAt_ = 0;
    bool settingsMode_ = false;         // settings mode (no flush, no warm up): a turn navigates, the select button edits (see settingsEditing_)
    bool settingsEditing_ = false;      // settings mode: the parameter shown is being edited (its row blinks, a turn changes the value)
    SteamSwitch steamSwitch_{PIN_STEAM_SWITCH};
    bool steamAsked_ = false;          // the switch was closed and the steaming mode has not started yet
    bool steaming_ = false;           // steaming mode (see enterSteaming)
    bool settingsPending_ = false;    // settings changed (pendingSettings_) and not written yet
    Settings pendingSettings_;        // as they were at the last change: what is being edited afterwards is not saved with them
    uint32_t settingsChangedAt_ = 0;
    void flushStopDelay();   // writes the learned flow delay of the last extraction now, if it is still waiting (and the loss from 1 bar)
    void keepBarLoss(float before);   // a calibration changed barLoss_: bounded, given to the extraction, to be written
    bool stopDelayPending_ = false;   // the learned stop delay is to be written (the one of extractionProfile_)
    uint8_t extractionProfile_ = 0;   // the profile of the last extraction (its stop delay is learned and saved)
    bool scaleStopDelayPending_ = false;   // the same for the one learned on the scale
    float barLoss_ = DEFAULT_BAR_LOSS_ML;  // the loss counted from 1 bar of extractionProfile_ (coffee/FlowVolume.h)
    bool barLossPending_ = false;          // corrected, and not written yet
    bool firstDropPending_ = false;        // the first drop of extractionProfile_ was learned, not written yet (coffee/FirstDrop.h)
    void loadFirstDrop();
    void saveFirstDrop();
    void learnFirstDrop(bool weighed);
    void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) override;   // for the list of the settings
    bool usesFirstDrop(const Settings &view, uint8_t profile) override;
    bool arcOnDrops_ = false;   // the arc of a weighed extraction stays after its stop, while the drops are measured
    uint32_t slowPassUs_ = 0;         // the longest pass with the pump running in the extraction going on (for the journal, Journal.h)
    bool oddPass_ = false;            // the passes alternate while a journal is sent: the journal in the even ones, the screen in the odd ones
    bool pumpWasOn_ = false;          // the pump ran at the end of the previous pass (the trace of the passes with the pump on, Perf.h)
    bool tareStartPending_ = false;   // the start button was pushed, the extraction waits for the tared weight (updateTareStart)
    uint32_t tareAskedAt_ = 0;
    uint32_t targetShownUntil_ = 0;   // the target stays on the screen, not the weight of the scale, until then
    uint8_t scaleBattery_ = 0;        // the battery of the scale (%), shown while scaleBatteryShown_, until scaleBatteryUntil_
    bool scaleBatteryShown_ = false;
    bool scaleBatteryKnown_ = false;  // a battery line was received: it is shown again when the scale goes
    bool scaleWasThere_ = false;      // the scale sent weights on the last pass
    uint32_t scaleBatteryUntil_ = 0;
    bool standby_ = false;            // the heater is off after STANDBY_MINUTES without activity
    uint32_t standbySince_ = 0;      // when it began: the screen goes off STANDBY_SCREEN_OFF_MINUTES later
    uint32_t lastActivityAt_ = 0;
    uint32_t cooldownTraceAt_ = 0;    // the last trace line of the cooldown (one a second)
    bool calibrationOffered_ = false; // CAL was offered for the last extraction
    bool resultShown_ = false;        // the values of an extraction are still on the screen
    bool resultBeforeFlush_ = false;  // they were when the flush started: they come back at its end
    StartButton startButton_{PIN_START_BUTTON};
    uint32_t resultShownUntil_ = 0;   // end of that display (EXTRACTION_RESULT_DISPLAY_MS after the end)
    MachineSnapshot snapshot_;        // taken by takeSnapshot() in every pass: the one instance
};
