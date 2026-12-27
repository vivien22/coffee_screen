/*
  MachineRequests: what the user interface asks of the control.

      UserInterface (gestures, settings mode, screen) ──> MachineRequests ──> MachineControl (starts, stops, safeties, settings in force)

  The interface sends what the user wants, judged on the snapshot of the pass before; the control decides with its REAL state (a start
  may be refused: the next snapshot says what happened). Nothing comes back from a request, and the interface never reads
  the state of the control again right after one: on the ESP32 these calls become messages in a queue, handled later.

  The order counts: before a start or a flush the interface sends the weight of CAL (cupWeightEntered()), then the settings
  (settingsValidated()), THEN the push. A queue keeps that order.
*/

#pragma once
#include <stdint.h>
#include "Settings.h"

class MachineRequests {
  public:
    virtual void activity(uint32_t at) = 0;   // an action of the user at that time: the standby and the timeouts start again
    virtual void wake() = 0;                  // the first action in standby: it only wakes the machine

    virtual void startPushed() = 0;           // the start / stop button: start, stop, resume, clear an error... as the state says
    virtual void stopAsked() = 0;             // from the console: ends what runs, a paused extraction too. Never starts, resumes nor clears anything
    virtual void selectPushed(bool warm) = 0;   // the select button outside the settings mode: flush (or its stop); warm: the warm up
    virtual void tareAsked() = 0;             // a tare of the scale, at rest
    // The past coffees (model/PastCoffee.h): older = how many further back (negative: towards the most recent, past it: closed); overResult:
    // the first turn was made over the result of the last extraction. Closed too by whatever starts.
    virtual void pastCoffeesTurned(int16_t older, bool overResult) = 0;
    virtual void pastCoffeesClosed() = 0;
    // The encoder turned that many notches while an extraction runs: its pressure, for this extraction only. Ignored when the phase
    // does not allow it (any more): a turn is never kept for a later phase.
    virtual void pressureTurned(int16_t steps) = 0;
    virtual void steamSwitched(bool closed) = 0;   // the steam switch moved

    // What the user set is validated: these settings are in force from now on. Their loss is not taken: it is the control's, which
    // corrects it with the weighings (the draft may still hold the one of before).
    virtual void settingsValidated(const Settings &settings) = 0;
    // The loss of the chosen profile takes its default (the other settings of the profile come with settingsValidated())
    virtual void lossReset() = 0;
    // CAL is over: the weight of the cup of the last extraction; changed: the user entered it (else the estimate was left as it was).
    // Ignored when the control no longer offers CAL or a pump runs: the interface may have sent it on a snapshot that is out of date.
    virtual void cupWeightEntered(uint8_t grams, bool changed) = 0;

  protected:
    ~MachineRequests() {}
};
