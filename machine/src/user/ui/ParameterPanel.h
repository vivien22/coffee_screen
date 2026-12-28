/*
  ParameterPanel: the changes of the settings being edited that the screen must follow.

  The settings being edited are a draft (UserInterface::editor_, a ParameterEditor); the screen only reads it, and the control
  gets it when it is validated (the settings in force: MachineControl::settings_). A change the screen shows with an animation (a parameter selected, a
  value turned, a profile chosen) is made in two steps, always in this order: the change in the editor, then the screen told what changed (it fades or rolls its rows from what it shows to what the editor now
  holds). This class does those pairs, so that the interface and the tests of the screen do them the same way.

  It owns nothing but the standby the screen follows (followModes()): references to the editor and the screen of the interface.
  What does not concern the screen (offering CAL, the loss corrected,
  the reading of the settings) is done on the editor directly.

  On the ESP32 it will belong to the interface task, with the screen; the control task has its own copy, the settings in force.
*/

#pragma once
#include <stdint.h>
#include "ParameterEditor.h"
#include "../display/ScreenController.h"
#include "../../common/model/MachineSnapshot.h"

class ParameterPanel {
  public:
    ParameterPanel(ParameterEditor &editor, ScreenController &screen) : editor_(editor), screen_(screen) {}

    // The saved settings, the volume selected; the welcome picture is shown (ScreenController::begin())
    void begin(const Settings &settings, bool dark = false);

    // The parameter after the selected one in the cycle (ParameterEditor::next()), with its fade
    void selectNextParameter();

    // The volume (the main parameter) is selected again, from whichever parameter was being set (the values stay as they are)
    void selectVolume();

    // The first parameter of the cycle: the volume, or the one after it with "Manual", which has none
    void selectFirstParameter();

    // The settings of the profile take their defaults; the parameter selected stays, unless the profile no longer has it (the wait goes
    // with the pre-infusion)
    void resetProfile();

    // Navigation of the settings mode: `steps` notches (negative: back) from the selected parameter, wrapping around
    // (ParameterEditor::moved()). The selection changes at once, the screen draws it when the turns pause (ScreenController::selectionMoved()).
    void moveSelection(int16_t steps);

    // A turn sets the selected parameter (ParameterEditor::adjust(); the steaming temperature in the steaming mode). Returns true if
    // the value changed.
    bool adjustActiveParameter(int16_t delta);

    // A turn at rest: the profile screen (ScreenController::profileTurn()). Returns true when the profile changed (the caller saves).
    bool selectProfile(int16_t delta);

    // Settings changed from the phone while nothing runs: the volume is selected; the caller shows the target of these settings
    void applySettings(const Settings &settings);

    // CAL was validated, it leaves the cycle; weightEntered (a weight was entered and the loss corrected): the volume is selected
    // again, else CAL stays selected (the caller goes on to the next parameter)
    void closeCalibration(bool weightEntered);

    // CAL is withdrawn without being validated (the control no longer offers it, another profile, settings replaced): it leaves the
    // cycle and, if it was selected, the volume is selected again, so that no later validation can send its weight
    void withdrawCalibration();

    // The modes of the machine (control/MachineModes.h, which does not know the screen): what changed in the snapshot since the last call
    // is told to the editor and the screen (steaming mode, cooldown, standby, screen off). At the start of section 4 of the pass, and
    // again when the steaming mode starts there.
    void followModes(const MachineSnapshot &s);

    // The steaming mode: the editor sets the steaming temperature; leaving it (or the end of the cooldown) selects the volume again.
    // See ScreenController::enterSteaming().
    void enterSteaming();
    void leaveSteaming(bool cooldown = false);
    void endCooldown();

  private:
    // The selection of the editor changes to `parameter` and the screen draws it (animate: the rows fade). A navigation that was
    // settling is drawn first, as it always was.
    void select(ActiveParameter parameter, bool animate);

    ParameterEditor &editor_;
    ScreenController &screen_;

    // The standby of the last followModes() (the steaming mode and the cooldown are asked of the screen)
    bool standby_ = false;
    int16_t coffee_ = 0;   // the coffee in use when the profile screen opened: a utility is chosen over that one
    bool screenOff_ = false;
};
