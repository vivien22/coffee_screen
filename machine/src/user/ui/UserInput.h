/*
  UserInput: the gestures of the user turned into events.

      encoder (turns, pushes, hold), select button, start button, steam switch ──> UserEvent ──> UserInputHost (UserInterface)

      console line g (remote()) ───────────────────────────────┘

  The gestures of the console (common/model/RemoteGesture.h) go through the same functions as those of the hand, after the drivers: the
  rules are the same, and no driver believes that something is held (no hold arc, no long push that follows).

  It owns the input drivers and the state of the gestures: what the push of the select button that is going on may still do, the
  double push window, and the settings mode (in it, navigation or edit) with its timeout. It decides what a gesture MEANS; what the
  meaning does to the machine (start a flush, enter the settings mode, tare...) is the host's work, done at once when the event is
  given (userEvent()), in the order of the gestures in the pass.

  The host answers the few questions a gesture depends on (standby, profile screen, something running, a flush running). The host
  changes the settings mode through enterSettingsMode() / endSettingsMode() / setEditing(): its conditions (nothing running, not in
  the steaming mode...) and what comes with it (the volume selected, the settings validated) are not matters of the gestures.

  On the ESP32 this becomes the interface task: the events go into a queue for the control task.
*/

#pragma once
#include <Arduino.h>

#include "../../hw/drivers/CJMCU111.h"
#include "../../hw/drivers/PushButton.h"
#include "../../hw/drivers/SteamSwitch.h"
#include "../../common/model/RemoteGesture.h"

enum UserEventType : uint8_t {
  USER_ENCODER_HOLD,       // every pass, after the encoder: how long it has been held (value, ms; 0 = not held): the arc of the hold
  USER_ACTIVITY,           // an action that does nothing more (a long push on the profile screen; a release in the settings mode left meanwhile)
  USER_WAKE,               // the first action in standby: it only wakes the machine
  USER_BUTTON,             // a push of the select or start button: the usual screen comes back (profile screen left)
  USER_PROFILE_CHOSEN,     // short push of the encoder on the profile screen: the profile shown is kept
  USER_SETTINGS_TOGGLE,    // push of the encoder (long; short too in the settings mode): into or out of the settings mode
  USER_SETTINGS_LEAVE,     // double push of the select button in the settings mode: out of it at once
  USER_TARE,               // short push of the encoder elsewhere: a tare of the scale (at rest)
  USER_NAVIGATE,           // a turn in the settings mode, navigation: value = steps to the next / previous parameter
  USER_PARAMETER_STEP,     // a turn anywhere else (edit, profile choice, the temperature...): value = the change
  USER_SELECT_SHORT,       // push of the select button: flush (or its stop); in the settings mode, at the release: edit / validate
  USER_SETTINGS_RESET,     // the select button held SETTINGS_RESET_HOLD_MS in the navigation: the profile takes its defaults
  USER_SELECT_WARM,        // double or long push of the select button over a flush: it becomes a warm up
  USER_START,              // push of the start / stop button
  USER_STOP,               // the console only: ends what runs, never starts anything (the button is a toggle)
  USER_STEAM_ON,           // the steam switch closed: the steaming mode is asked
  USER_STEAM_OFF           // the steam switch opened
};

struct UserEvent {
  UserEventType type;
  int32_t value;   // steps or change of a turn, ms of the hold; 0 otherwise
  uint32_t at;     // millis() when the gesture was read: the time of the activity
};

// What the gestures ask (UserInterface implements it: it answers with the snapshot of the last pass)
class UserInputHost {
  public:
    virtual bool inStandby() const = 0;          // the first action only wakes the machine
    virtual bool profileScreen() const = 0;      // the encoder pushes mean something else there
    virtual bool extractionActive() const = 0;   // an extraction, a flush or a warm up runs
    virtual bool flushRunning() const = 0;       // a flush runs (a second or long push of the select button turns it into a warm up)
    virtual void userEvent(const UserEvent &event) = 0;   // what the gesture does, done at once
  protected:
    ~UserInputHost() {}
};

class UserInput {
  public:
    UserInput();

    void begin();   // a button held or a switch closed at power-up does nothing

    // Every pass, in this order: the gesture of the console, the encoder (then its hold), the select button, the start button, the steam switch. Before the
    // clock of the pass is read: a gesture may start an extraction, whose start time must not be later than "now".
    void poll(UserInputHost &host);

    // A gesture of the console: made by the next poll(), as if by hand. steps: the detents of REMOTE_TURN (negative: to the left), made one
    // per pass, because two gestures of the same pass are judged on the same snapshot: the second detent must see what the first one did.
    void remote(RemoteGesture gesture, int8_t steps) { remote_ = gesture; remoteSteps_ = steps; }
    bool remotePending() const { return remote_ != REMOTE_NONE; }   // not made yet, or some detents are left

    // The settings mode (no flush, no warm up in it): a turn navigates, the select button edits (editing())
    bool settingsMode() const { return settingsMode_; }
    bool editing() const { return settingsEditing_; }   // the parameter shown is being edited (the ring is its gauge, a turn changes it)
    void enterSettingsMode() { settingsMode_ = true; settingsEditing_ = false; selectHold_ = SELECT_NOTHING; }   // in navigation
    void endSettingsMode() { settingsMode_ = false; settingsEditing_ = false; }
    void setEditing(bool editing) { settingsEditing_ = editing; }
    // The hold that puts the profile back to its defaults, as a part of SETTINGS_GAUGE_FULL: 0 = nothing to show
    uint16_t resetPart() const { return resetPart_; }
    // SETTINGS_MODE_TIMEOUT_MS without any action: the mode is to be left
    bool settingsTimedOut(uint32_t now, uint32_t lastActivityAt) const;

  private:
    void pollEncoder(UserInputHost &host);        // the turns of the encoder and its pushes, then its hold
    void encoderMoved(UserInputHost &host, byte leftSteps, byte rightSteps, PushEvent pushEvent);   // what they mean, whoever made them
    void startPushed(UserInputHost &host, uint32_t now);
    void selectPushed(UserInputHost &host, UserEventType event);
    void pollRemote(UserInputHost &host);         // the gesture of the console
    void pollSelectButton(UserInputHost &host);   // flush, warm up, edit / validate in the settings mode (see the .cpp)
    void pollResetHold(UserInputHost &host);
    void pollStartButton(UserInputHost &host);
    void pollSteamSwitch(UserInputHost &host);
    static void send(UserInputHost &host, UserEventType type, uint32_t at, int32_t value = 0);

    CJMCU111 encoder_;
    PushButton selectButton_;
    PushButton startButton_;
    SteamSwitch steamSwitch_;
    // What the push of the select button that is going on may still do (at LONG_PUSH_MS or at its release)
    enum SelectHold : uint8_t { SELECT_NOTHING, SELECT_FLUSH, SELECT_SETTINGS };
    SelectHold selectHold_ = SELECT_NOTHING;
    uint32_t selectPushedAt_ = 0;       // (of SELECT_SETTINGS)
    uint16_t resetPart_ = 0;
    bool selectClicked_ = false;        // a push that a second one may follow (flush, settings mode) was released at selectReleasedAt_
    uint32_t selectReleasedAt_ = 0;
    RemoteGesture remote_ = REMOTE_NONE;   // the gesture of the console that is to be made...
    int8_t remoteSteps_ = 0;               // ...and the detents left of a turn
    bool settingsMode_ = false;         // settings mode: a turn navigates, the select button edits (see settingsEditing_)
    bool settingsEditing_ = false;      // settings mode: the parameter shown is being edited
};
