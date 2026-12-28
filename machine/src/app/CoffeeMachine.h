/*
  CoffeeMachine: the application. It owns the three sides of the machine and makes them work together, one pass of the loop after
  the other:

      control_  (control/MachineControl.h)   measures, decides and drives: pump, valve, heater, settings in force, journal, data flash
      ui_       (ui/UserInterface.h)         the user's side: the gestures, the settings mode, the draft of the settings, the screen
      console_ + commands_ (console/)        the USB serial line: the phone, the bridge, the journal page

  The three do not know each other. The interface and the console see the control through its snapshot (model/MachineSnapshot.h) and
  its settings in force, read only, and ask through two narrow sets of requests the control answers (model/MachineRequests.h,
  model/ConsoleRequests.h). The control knows neither of them: what it tells by itself goes out through model/MachineEvents.h, which
  events_ (console/ConsoleEvents.h) makes lines of the console. On the ESP32 the board holds the scale itself: a fourth side, link_
  (model/MachineLink.h), takes the place of events_ and gives the weights. There is none on the R4.

  What is left here is what belongs to none of them alone:
    - the ORDER of a pass (update()): which step of which side runs when, and the mechanisms of the Nano R4 that go with it (the
      journal and the screen in alternate passes, the times of the tasks, the trace of where the loop is, no block of the data flash
      while the screen animates);
    - what needs two sides at once (ConsoleHost): a setting changed from the phone is built on what the user was setting (the
      interface validates its draft first), and replaces both the settings in force and that draft.
  It decides nothing about the pump, the valve, the heater or the settings.

  On the ESP32 the control and the interface become two tasks: update() is then the body of each, and this class what starts them.
*/

#pragma once
#include <Arduino.h>

#include "../core/control/MachineControl.h"
#include "../console/SerialConsole.h"
#include "../console/ConsoleCommands.h"
#include "../console/ConsoleEvents.h"
#include "../common/model/MachineLink.h"
#include "../common/model/MachineSnapshot.h"
#include "../common/model/ProfileKeeper.h"
#include "../hw/platform/Perf.h"
#include "../user/ui/UserInterface.h"

class CoffeeMachine : private ConsoleHost {
  public:
    // link: the scale of a board that holds it itself (the ESP32); none on the R4, whose scale comes by the console
    // profiles: those of a board that keeps them in files (the ESP32); none on the R4, whose profiles are compiled in
    explicit CoffeeMachine(MachineLink *link = nullptr, ProfileKeeper *profiles = nullptr) : link_(link), profiles_(profiles) {}

    // Call in setup()
    void begin();

    // Call on every loop pass: cooperative loop, no delay().
    void update();

    // What the machine is, as taken in the last pass (after the control and the boiler, before the screen): see MachineSnapshot.h
    const MachineSnapshot &snapshot() const { return control_.snapshot(); }

  private:
    friend struct CoffeeMachineTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    // The steps of update(), in their order
    void updateConsole();      // the console: its commands, the lines of the phone, the weight of the scale, the battery
    uint32_t updateInputs();   // section 1: the gestures (ui_), the timeout of the settings mode; returns "now"
    void updateControl(uint32_t now);      // section 2: the pressure and its safety, the extraction, the cooldown, the calibration
    bool updateDimmer(uint32_t now, PerfScope &pass);   // the dimmer and its fault; true when this pass counts with the pump on
    void updateStorage(uint32_t now);      // the data flash, when neither the pump nor the screen would notice
    void updateBoiler(uint32_t now);       // section 3: the probe, the standby, the heater
    void updateScreen(uint32_t now);       // section 4: the screen (ui_, fed by the snapshot), the steaming mode that starts

    // A setting changed from the console (ConsoleHost, console/ConsoleCommands.h): the control and the interface, in the right order
    const Settings &settingsForChange() override;   // the draft is validated, then the settings in force are given
    bool applyRemoteSettings(const Settings &settings, bool boilerSwitched) override;   // in force and written, then the draft replaced

    // A gesture made from the console (ConsoleHost): given to the interface, which makes it in section 1 of this very pass
    void gesture(RemoteGesture gesture, int8_t steps) override { ui_.remoteGesture(gesture, steps); }
    bool gestureGoingOn() const override { return ui_.remotePending(); }
    InterfaceState interfaceState() const override { return ui_.state(); }

    void takeFromLink();       // the battery and the weight of the scale the board holds itself, when there is a link
    void tellLink();           // what the machine is, for that link

    void changeProfile(uint32_t now);   // a profile that came by the network takes its place, when nothing uses them

    MachineLink *const link_;  // null: none (before control_, which tells it what it has to tell)
    ProfileKeeper *const profiles_;
    ConsoleEvents events_;     // what the control tells by itself, as lines of the console (before control_, which refers to it)
    MachineControl control_{link_ != nullptr ? static_cast<MachineEvents &>(*link_) : events_};   // everything that measures, decides and drives (before ui_ and commands_, which refer to it)
    SerialConsole console_;    // the commands of the USB serial line (j = the journal, p = the performance trace)
    UserInterface ui_{control_, control_.snapshot()};   // the gestures, the settings mode, the draft of the settings and the screen
    // The answers to the serial commands (after everything it refers to)
    ConsoleCommands commands_{{console_, control_.settings(), control_.snapshot(), control_.learned(), control_, *this}};

    bool oddPass_ = false;     // the passes alternate while a journal is sent: the journal in the even ones, the screen in the odd ones
    bool pumpWasOn_ = false;   // the pump ran at the end of the previous pass (the trace of the passes with the pump on, Perf.h)
};
