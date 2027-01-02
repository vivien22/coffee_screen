/*
  MachineModes: the modes of the machine outside the brewing.

    - the steaming mode (the steam switch): asked when the switch closes, started once nothing is going on, left when the switch
      opens or after steamTimeoutMinutes without any action;
    - the cooldown of the boiler that follows it (boiler/BoilerCooldown.h): water through the boiler until the probe is near the
      brewing setpoint, the heater off meanwhile;
    - the standby: the heater off after standbyMinutes without any action, the screen off screenOffMinutes later, until the next
      action (wakeUp());
    - the machine switched off by its ON/OFF switch (switchOff(), a board that stays powered): a standby with the screen off at once, that
      nothing ends. The board restarts when the switch comes back (MachineControl::checkMachineSwitch()).

  It keeps the time of the last action (noteActivity()), which the standby, the timeout of the steaming mode and the one of the settings
  mode count from. It tells the boiler whether it may heat (heating()) and which flow of water goes through it (inflowMlPerSec()).

  It does not know the screen: it only changes its state. The snapshot of the pass carries that state (steaming, cooldown,
  standby, screenOff), and ParameterPanel::followModes() makes the screen follow it.

  What stays in MachineControl, through MachineModesHost: the setpoint of the mode (applySetpoint() reads steaming()), and whether
  the tank is empty or the buttons lost (waterRefused()): the steaming mode does not start then, and is left without a cooldown. Nor does it start with a
  utility chosen. Nothing is saved here: a mode changes no setting.
  The settings mode is ended, and what was being set validated, by the interface when it sees the steaming mode start
  (UserInterface::followMachine()).

  On the ESP32 the modes stay in the task of the control: the steaming mode and the standby drive the heater, the cooldown the pump. The
  interface only sends the actions they follow.
*/

#pragma once
#include <Arduino.h>

#include "../boiler/BoilerCooldown.h"
#include "../../hw/drivers/FlowSensor.h"
#include "../../hw/drivers/TemperatureSensor.h"
#include "../pump/PressureCalibration.h"
#include "../../common/model/Settings.h"
#include "ExtractionController.h"

// What the modes ask of the control that owns them
class MachineModesHost {
  public:
    virtual void applySetpoint() = 0;     // the setpoint of the mode (steaming() or not) to the heater

    virtual bool waterRefused() = 0;      // nothing that needs water may start

  protected:
    ~MachineModesHost() {}
};

class MachineModes {
  public:
    struct Modules {
      ExtractionController &extraction;
      FlowSensor &flow;
      TemperatureSensor &temperature;
      const Settings &settings;   // in force (not what is being edited)
      const PressureCalibration &calibration;
      MachineModesHost &host;
    };

    explicit MachineModes(const Modules &modules) : m_(modules) {}

    // An action of the user (or anything that counts as one): the standby and the timeouts start again
    void noteActivity(uint32_t now) {
      lastActivityAt_ = now;
      longIdle_ = false;
    }
    uint32_t lastActivityAt() const { return lastActivityAt_; }

    // Nobody has touched the machine for at least ms (RESTART_IDLE_MS at most). Kept once true, until the next action: the difference of the times, which is signed
    // (updateStandby()), says nothing any more after 24.8 days
    bool idleFor(uint32_t now, uint32_t ms) const { return longIdle_ || (int32_t)(now - lastActivityAt_) >= (int32_t)ms; }

    // Steaming mode. steamSwitched(): a move of the switch (closed asks for the mode, open leaves it); enterSteamingWhenFree(): in
    // section 4 of the pass, the mode asked starts once nothing is going on (true: it has started); checkSteamTimeout(): left, through
    // the cooldown, after steamTimeoutMinutes without any action.
    void steamSwitched(bool closed);
    bool enterSteamingWhenFree(uint32_t now);
    void checkSteamTimeout(uint32_t now);
    bool steaming() const { return steaming_; }

    // Cooldown of the boiler after the steaming mode. updateCooldown(): section 2 of the pass (not in the steaming mode);
    // stopCooldown(): stopped from outside (start button, a safety).
    void updateCooldown(uint32_t now);
    void stopCooldown();
    bool cooldown() const { return cooldown_.active(); }

    // Standby. updateStandby(): section 3 of the pass, before the heater (an extraction counts as activity and wakes the machine);
    // wakeUp(): the end of the standby, the heater works again. screenOff(): it has lasted screenOffMinutes.
    void updateStandby(uint32_t now);
    void wakeUp();
    bool standby() const { return standby_; }
    bool screenOff() const { return screenOff_; }

    // The ON/OFF switch was opened: no steaming mode, no cooldown (it would run the pump), no heat, a dark screen, until the board restarts
    void switchOff(uint32_t now);
    bool switchedOff() const { return switchedOff_; }

    // What the boiler gets (HeaterController::update()): no heat in standby, when the boiler was switched off from the phone or the page,
    // and during the cooldown (it takes heat away: nothing must give some back, not even in its last step). The model of the boiler goes
    // on meanwhile: it is given the water of the cooldown.
    bool heating() const { return !standby_ && m_.settings.boiler && !cooldown_.active(); }
    float inflowMlPerSec() const;

  private:
    friend struct MachineModesTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    void enterSteaming();
    void leaveSteaming(uint32_t now);   // back to the brewing through the cooldown of the boiler (the switch opened, or the mode timed out)

    Modules m_;

    BoilerCooldown cooldown_;          // the cooldown of the boiler after the steaming mode
    bool steamAsked_ = false;          // the switch was closed and the steaming mode has not started yet
    bool steaming_ = false;            // steaming mode (see enterSteaming)
    bool standby_ = false;             // the heater is off after standbyMinutes without activity
    bool screenOff_ = false;           // the standby has lasted screenOffMinutes: the screen is to be off
    bool switchedOff_ = false;         // the machine is off: a standby that nothing ends
    uint32_t standbySince_ = 0;        // when it began: the screen goes off screenOffMinutes later
    uint32_t lastActivityAt_ = 0;
    bool longIdle_ = false;            // for RESTART_IDLE_MS, at some pass since the last action
};
