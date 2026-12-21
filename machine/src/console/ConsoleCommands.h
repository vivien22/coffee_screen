/*
  ConsoleCommands: the answers to the commands of the USB serial line that need the machine (SerialConsole only reads the letters
  and the lines): s (the settings), c (the calibration of the pressure), o (the valve), b, p, e, h and d (status lines).

  Step 15 of logs/architecture_plan.md: it sees the machine through the snapshot (coffee/MachineSnapshot.h, taken at the end of the pass
  before: the console is the first step of a pass, so nothing changed since), the settings in force (read only) and the few drivers
  that b, p and d print. What changes the state of the machine goes through ConsoleHost, a narrow set of requests that CoffeeMachine
  answers (the future queue towards the control). A request that touches the pump or the valve is checked again by the control on its
  real state and answers accepted / refused: two commands can arrive in the same pass, the snapshot may be older than the first.

  The format of the lines is read by the bridge, the journal page and the app: do not change it on one side only.
*/

#pragma once
#include <Arduino.h>

#include "SerialConsole.h"
#include "../drivers/PumpDimmer.h"
#include "../drivers/PressureSensor.h"
#include "../drivers/TemperatureSensor.h"
#include "../settings/Settings.h"
#include "../pump/PressureCalibration.h"
#include "../coffee/MachineSnapshot.h"

// What the commands ask of the machine
class ConsoleHost {
  public:
    virtual bool flashQuiet() const = 0;   // nothing runs: a long answer may be written
    virtual bool stopCalibration(const char *why) = 0;   // true if one was running (stopped)

    // The values the machine learned
    virtual float flowStopDelay(uint8_t profile) = 0;
    virtual float scaleStopDelay() = 0;
    virtual float barLoss(uint8_t profile) = 0;
    virtual void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) = 0;
    virtual bool usesFirstDrop(const Settings &view, uint8_t profile) = 0;
    // A learned value is set (the entry of the journal that waits is written first: it was made with the old one)
    virtual void setLearnedValue(const char *name, uint8_t profile, float seconds) = 0;

    // A setting changes: the settings in force, after what the user was setting is validated (nothing of it is lost): the value is built
    // from them
    virtual const Settings &settingsForChange() = 0;
    // The settings built from those are applied and written (the entry of the journal that waits is written first). A CAL weight being set
    // is withdrawn, its estimate was made with the old values.
    virtual void applyRemoteSettings(const Settings &settings, bool boilerSwitched) = 0;

    // The commands of the pump and the valve: checked again on the real state, accepted or refused
    virtual bool startCalibration(PressureCalibrationStep step, uint32_t now, uint8_t level) = 0;
    virtual bool openValve(bool open) = 0;   // closing is always accepted
    virtual void setPressureZero(float ratio) = 0;   // the transducer zero: applied and kept in the EEPROM

  protected:
    ~ConsoleHost() {}
};

class ConsoleCommands {
  public:
    struct Modules {
      SerialConsole &console;
      const Settings &settings;           // in force
      const MachineSnapshot &snapshot;
      TemperatureSensor &temperature;     // p (diagnosis)
      PressureSensor &pressure;           // b, and the zero of c
      PumpDimmer &dimmer;                 // d
      ConsoleHost &host;
    };

    explicit ConsoleCommands(const Modules &modules) : m_(modules) {}

    void handleSettingsLine(const char *line);   // the command s: list, or change one setting
    void handleCalibrationLine(const char *line, uint32_t now);   // the command c: the calibration of the pressure
    void handleValveLine(const char *line);   // the command o: the valve opened / closed by hand
    void answerPressure();               // b, if it was asked
    void answerRequests(uint32_t now);   // p, e, h and d, those that were asked

  private:
    // Something runs, or has just ended (its end is not published yet): nothing may be changed from the console
    bool busy() const { const MachineSnapshot &s = m_.snapshot; return s.steaming || s.cooldown || s.active || s.settlePending; }
    void calibratePressureZero();   // "c zero": the transducer reads 0 bar now

    Modules m_;
};
