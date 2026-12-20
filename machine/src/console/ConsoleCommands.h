/*
  ConsoleCommands: the answers to the commands of the USB serial line that need the machine (SerialConsole only reads the letters
  and the lines): s (the settings), c (the calibration of the pressure), b, p, e, h and d (status lines).

  It reads the modules it is given. What changes the state of the machine goes through ConsoleHost, a narrow set of requests that
  CoffeeMachine answers. The format of the lines is read by the bridge and the journal page: do not change it on one side only.
*/

#pragma once
#include <Arduino.h>

#include "SerialConsole.h"
#include "../drivers/FlowSensor.h"
#include "../drivers/PumpDimmer.h"
#include "../drivers/PressureSensor.h"
#include "../drivers/TemperatureSensor.h"
#include "../settings/ParameterEditor.h"
#include "../settings/Settings.h"
#include "../pump/PressureCalibration.h"
#include "../coffee/ExtractionController.h"
#include "../volume/CupCounter.h"
#include "../coffee/ExtractionJournal.h"

// What the commands ask of the machine
class ConsoleHost {
  public:
    virtual bool flashQuiet() const = 0;   // nothing runs: a long answer may be written
    virtual bool busy() const = 0;         // something runs or has just ended: nothing may be changed
    virtual bool inStandby() const = 0;
    virtual void noteActivity(uint32_t now) = 0;
    virtual bool stopCalibration(const char *why) = 0;   // true if one was running (stopped)

    // The values the machine learned
    virtual float flowStopDelay(uint8_t profile) = 0;
    virtual float barLoss(uint8_t profile) = 0;
    virtual void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) = 0;
    virtual bool usesFirstDrop(const Settings &view, uint8_t profile) = 0;
    virtual void setLearnedValue(const char *name, uint8_t profile, float seconds) = 0;

    // A setting changed: apply and write it
    virtual void applyRemoteSettings(const Settings &settings, bool boilerSwitched) = 0;

  protected:
    ~ConsoleHost() {}
};

class ConsoleCommands {
  public:
    struct Modules {
      SerialConsole &console;
      const ParameterEditor &editor;
      SettingsStore &store;
      ExtractionJournal &journal;
      TemperatureSensor &temperature;
      ExtractionController &extraction;
      CupCounter &cup;
      PressureSensor &pressure;
      PumpDimmer &dimmer;
      FlowSensor &flow;
      PressureCalibration &calibration;
      ConsoleHost &host;
    };

    explicit ConsoleCommands(const Modules &modules) : m_(modules) {}

    void handleSettingsLine(const char *line);   // the command s: list, or change one setting
    void handleCalibrationLine(const char *line, uint32_t now);   // the command c: the calibration of the pressure
    void answerPressure();               // b, if it was asked
    void answerRequests(uint32_t now);   // p, e, h and d, those that were asked

  private:
    void calibratePressureZero();   // "c zero": the transducer reads 0 bar now

    Modules m_;
};
