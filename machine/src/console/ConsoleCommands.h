/*
  ConsoleCommands: the answers to the commands of the USB serial line that need the machine (SerialConsole only reads the letters
  and the lines): s (the settings), c (the calibration of the pressure), o (the valve), t (the trace of the boiler), g (the gestures of the user), b, p, e, h and d
  (status lines).

  It sees the machine through the snapshot (model/MachineSnapshot.h, taken at the end of the pass before: the console is the first
  step of a pass, so nothing changed since) and the settings in force (read only). What changes the state of the machine, and what
  only the modules of the control can say (the learned values, the status lines of b, p and d), is asked through
  model/ConsoleRequests.h, which the control answers (the future queue towards it). A request that touches the pump or the valve is
  checked again by the control on its real state and answers accepted / refused: two commands can arrive in the same pass, the
  snapshot may be older than the first. A change of the settings concerns the interface too (its draft): that one is asked of the
  application (ConsoleHost, below).

  The format of the lines is read by the bridge, the journal page and the app: do not change it on one side only.
*/

#pragma once
#include <Arduino.h>

#include "SerialConsole.h"
#include "../common/model/ConsoleRequests.h"
#include "../common/model/MachineSnapshot.h"
#include "../common/model/LearnedValues.h"
#include "../common/model/RemoteGesture.h"
#include "../common/model/Settings.h"

// What the console asks of the application, because it concerns the interface, which the console does not know: a change of the settings (those
// in force are the control's, the draft the user is editing is the interface's), and the gestures of the user (the line g).
class ConsoleHost {
  public:
    // A setting changes: the settings in force, after what the user was setting is validated (nothing of it is lost): the value is built
    // from them
    virtual const Settings &settingsForChange() = 0;
    // The settings built from those are applied and written (the entry of the journal that waits is written first). A CAL weight being set
    // is withdrawn, its estimate was made with the old values. false: they apply, but a block of the data flash could not be written.
    virtual bool applyRemoteSettings(const Settings &settings, bool boilerSwitched) = 0;

    // A gesture, made in section 1 of this pass as if by hand; a turn takes one pass per detent, from this one
    virtual void gesture(RemoteGesture gesture, int8_t steps) = 0;
    virtual bool gestureGoingOn() const = 0;             // not made yet, or detents are left
    virtual InterfaceState interfaceState() const = 0;   // where the user is in the menus, now

  protected:
    ~ConsoleHost() {}
};

class ConsoleCommands {
  public:
    struct Modules {
      SerialConsole &console;
      const Settings &settings;           // in force
      const MachineSnapshot &snapshot;
      const LearnedValues &learned;       // what the machine learned (stop delays, barloss, first drop), published by the control
      ConsoleRequests &control;           // what is asked of the control (model/ConsoleRequests.h)
      ConsoleHost &host;                  // a change of the settings: the application
    };

    explicit ConsoleCommands(const Modules &modules) : m_(modules) {}

    void handleSettingsLine(const char *line);   // the command s: list, or change one setting
    void handleCalibrationLine(const char *line, uint32_t now);   // the command c: the calibration of the pressure
    void handleValveLine(const char *line);   // the command o: the valve opened / closed by hand
    void handleTraceLine(const char *line);   // the command t: the trace of the boiler on / off
    void handleGestureLine(const char *line);   // the command g: the gesture is asked of the interface, or refused at once
    void answerGesture();                // end of the pass: what came of it, once it is made
    void answerPressure();               // b, if it was asked
    void answerRequests(uint32_t now);   // p, e, h and d, those that were asked

  private:
    // Something runs, or has just ended (its end is not published yet): nothing may be changed from the console. A calibration
    // counts: a setting changed then would write the data flash at once, the pump running against the closed valve.
    bool busy() const {
      const MachineSnapshot &s = m_.snapshot;
      return s.descaling || s.steaming || s.cooldown || s.active || s.settlePending || s.calibrating;
    }
    const char *busyAnswer() const;   // the refusal of a line while busy()
    void zeroPressure();   // "c zero": asked of the control, and what came of it is said

    // What the machine is doing, or where the user is in the menus: one word for all of it, to judge a gesture and to answer it
    enum Doing : uint8_t {
      DOING_STANDBY, DOING_STEAMING, DOING_LOCKED, DOING_NO_WATER, DOING_DROPS, DOING_EDIT, DOING_SETTINGS, DOING_PROFILES, DOING_PAST_COFFEE,
      DOING_REST,
      DOING_PAUSED, DOING_EXTRACTION, DOING_WARM, DOING_FLUSH, DOING_COOLDOWN, DOING_CALIBRATION   // something runs, from DOING_PAUSED on
    };
    static const size_t DOING_SIZE = 40;
    const char *offReason() const;   // why nothing is done with the machine off
    Doing doing() const;
    void describe(char (&text)[DOING_SIZE]) const;   // the same in words, with what a gesture may change (a value, a profile)
    void describeProgramme(char (&text)[DOING_SIZE], const char *before) const;
    const char *refusal(RemoteGesture gesture, Doing now) const;   // why the water it asks for does not run
    void sayGesture();
    void answer(const char *head, const char *text = "");

    Modules m_;

    RemoteGesture gesture_ = REMOTE_NONE;   // the gesture that waits for its answer...
    Doing before_ = DOING_REST;             // ...and what it was made on
    char textBefore_[DOING_SIZE] = {};
    uint8_t taresBefore_ = 0;
};
