/*
  UserInterface: the user's side of the machine: the gestures, the settings mode, the draft of the settings and the screen.

      gestures (input_) ──> userEvent() ──> draft (editor_), screen
                                       └──> requests (model/MachineRequests.h) ──> the control (control/MachineControl.h)
      snapshot of the control (model/MachineSnapshot.h) ──> screen (feed_, panel_)

  It knows of the machine what the snapshot says and nothing else: no module of the control is seen from here. In section 1 of a pass
  that snapshot is the one of the pass before (nothing has changed since but what the console and the gestures of this very pass did: two
  gestures in the SAME pass are judged on the same snapshot). It never reads the snapshot to know what a request it has just sent did.
  The control decides with its real state; what is filtered here is what the interface has to do itself (the settings mode, the draft,
  the parameter selected).

  The settings here are a DRAFT. They are given to the control when they are validated (validateDraft()), at once whatever the way: an edit
  validated, the settings mode left, a profile chosen, a start, the steaming mode. The loss alone goes the other way: the control corrects
  it, the draft follows the snapshot (followMachine()).

  Not here: starts, stops, flush, warm up, tare, calibration, safeties, loss, journal. They are the control's, which
  never calls this class: the application (app/CoffeeMachine) calls its steps in the order of the pass, and tells it what the snapshot
  cannot say (settingsReplaced()).

  On the ESP32 this is the interface task: the snapshot becomes a copy taken under a mutex, the requests a queue.
*/

#pragma once
#include <Arduino.h>

#include "../display/ScreenController.h"
#include "ParameterEditor.h"
#include "../../common/model/MachineRequests.h"
#include "../../common/model/MachineSnapshot.h"
#include "ParameterPanel.h"
#include "ScreenFeed.h"
#include "UserInput.h"

class UserInterface : private UserInputHost {
  public:
    UserInterface(MachineRequests &requests, const MachineSnapshot &snapshot) : requests_(requests), snapshot_(snapshot) {}

    // In begin() of the machine: the draft from the saved settings and the welcome picture, then (a snapshot was taken) the end of the
    // picture, the buttons and the first screen, lit
    void begin(const Settings &settings, bool dark = false);   // dark: the machine is switched off, no picture
    void showFirstScreen();

    // Section 1 of the pass: the gestures, each handled at once (before the clock of the pass is read: see UserInput::poll()); then the
    // timeout of the settings mode
    void pollInputs() { input_.poll(*this); }
    void remoteGesture(RemoteGesture gesture, int8_t steps) { input_.remote(gesture, steps); }   // the console: made by the next pollInputs()
    bool remotePending() const { return input_.remotePending(); }
    InterfaceState state() const;                // where the user is in the menus, for the answer of the console
    bool showsRest() const;   // no value nor profile being set, no result nor past coffee on the screen
    void checkSettingsTimeout(uint32_t now);
    // The profile chosen during the pause of a utility is validated when the profile screen has closed, by itself or not (or when the pause is over)
    void checkProfileChoice();
    void checkPastCoffeeTimeout(uint32_t now);   // the same for the past coffee on the screen

    // Section 4 of the pass, in this order: what the machine is, its extraction; its status; the drawing of what changed. followMachine() is called
    // again when the steaming mode starts between the first two.
    void showMachine();
    void followMachine();
    void showStatus() { feed_.showStatus(snapshot_); }
    void draw(uint32_t now) { screen_.update(now); }
    uint32_t takeGraphMicros() { return screen_.takeGraphMicros(); }   // see ScreenController
    uint32_t takeRingMicros() { return screen_.takeRingMicros(); }

    // What the snapshot cannot say, told by the application: the settings in force were replaced from the phone. The draft is replaced
    // too, what was going on here is over
    void settingsReplaced(const Settings &settings);
    // Locked in "Descale": the draft is the settings in force again if a turn handled in the pass of the start has left it on another profile
    void keepLockedProfile(const Settings &inForce);
    void profilesReplaced(const Settings &settings);   // the same, with other profiles (the ESP32)

    bool animating() const { return screen_.animating(); }   // a block of the data flash written now would be seen: the application waits
    // The only way from the draft to the settings in force. Also asked by the application before a value of the console is built on them.
    void validateDraft() { requests_.settingsValidated(editor_.settings()); }

  private:
    friend struct UserInterfaceTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    // The questions of input_ and its events (UserInputHost)
    bool inStandby() const override { return snapshot_.standby; }
    bool profileScreen() const override { return screen_.profileScreen(); }
    bool extractionActive() const override { return snapshot_.active; }
    bool flushRunning() const override { return snapshot_.state == EXTRACTION_FLUSHING; }
    void userEvent(const UserEvent &event) override;   // what each gesture does

    void noteActivity(uint32_t at);   // an action: for the timeout here, and for the machine
    void handleStartButton();         // the settings mode is left and validated, then the control is told
    void handlePush(PushEvent pushEvent);   // select button. short (flush; settings mode: start / validate the edit), double or long (warm up)
    void keepWhatIsSet();           // before a start, a flush or a warm up: what was being set is validated, the volume is selected
    void toggleSettingsMode();        // long push of the encoder
    void leaveSettingsMode();         // long push of the encoder, timeout, or the machine switched off
    void endSettingsMode();           // the mode ends, for the gestures and on the screen
    void navigateSettings(int16_t steps);   // settings mode, navigation: a turn goes to the next / previous parameter (wraps around)
    void resetProfile();              // settings mode, navigation, select button held: the defaults of the profile
    void toggleEdit();                // settings mode, push of the select button: navigation -> edit of the parameter shown -> validated, navigation
    bool validateParameter();         // the parameter edited is validated (CAL applied, settings saved); false: CAL went back to the volume
    void adjustActiveParameter(int16_t delta);   // a turn anywhere but in the navigation
    bool turnPastCoffees(int16_t delta);         // a turn at rest: true if it is one of the past coffees, not of the profiles
    void showHoldArc(uint32_t now, unsigned long held);   // the progress arc of the encoder held (nothing running)
    void validateCalibration();       // CAL validated: the weight goes to the control, CAL leaves the cycle
    bool calibrationSelected() const;   // CAL is the parameter selected AND still offered: only then may its weight be sent
    void withdrawCalibration();       // CAL withdrawn, not validated: its edit ends, the volume is selected if it was CAL

    // Nothing runs and no error waits: a flush can start, a parameter can be set
    bool atRest() const { return !snapshot_.active && !snapshot_.noWaterError; }
    bool steamingOrCooldown() const { return snapshot_.steaming || snapshot_.cooldown; }

    MachineRequests &requests_;
    const MachineSnapshot &snapshot_;

    UserInput input_;   // the encoder, the buttons and the steam switch, the settings mode: the gestures, as events
    ParameterEditor editor_;   // the draft of the settings, as the user edits them, and the parameter selected
    ScreenController screen_;  // reads editor_
    ParameterPanel panel_{editor_, screen_};   // the changes of editor_ that the screen follows (after editor_ and screen_)
    ScreenFeed feed_{screen_, editor_, input_};   // the screen fed by the snapshot (and what only the screen keeps)

    uint32_t lastActionAt_ = 0;    // the last action of the user: the snapshot does not have those of this pass yet
    bool choiceWaits_ = false;     // a profile was chosen in the draft during the pause of a utility: not validated yet
    bool calOfferSeen_ = false;    // calOffered of the last snapshot followed: CAL enters and leaves the cycle when it changes
    bool turnedBack_ = false;      // the last turn over the past coffees went to the right...
    uint32_t pastTurnedAt_ = 0;    // ...at that time: what follows without a pause is the same gesture (turnPastCoffees())
    uint8_t batteryLinesSeen_ = 0; // scaleBatteryLines of the last snapshot followed: the battery is shown a moment when it changes
};
