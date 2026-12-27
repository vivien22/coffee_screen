/*
  ParameterEditor: the settings being edited by the user and the parameter selected, without any drawing.

  It holds the working values (not saved yet: the machine saves them), which parameter the encoder sets, the cycle of the double
  push, the limits of each value, and the cup weight entered in CAL (the correction of the loss it gives is computed by the machine,
  volume/LossCalibration, and comes back through setLoss()).

  The user interface owns it (UserInterface::editor_): it is the DRAFT of the settings, given to the control when it is validated
  (MachineControl::settings_, those in force). Every change is made here, by the interface
  or by ui/ParameterPanel, which then tells the screen what changed. ScreenController only reads it, through the narrow view it
  is given (display/DraftView.h, which this class implements), to draw what it holds. It is not in display/, inside the screen: with the tasks
  of the ESP32, the screen must not own what the control reads.

  Pure logic (no Arduino): tested through ScreenController and the machine (test/test_machine.cpp...).
*/

#pragma once
#include <stdint.h>
#include "../../common/model/Settings.h"
#include "../display/DraftView.h"   // ActiveParameter, and the view of the draft the screen reads

class ParameterEditor final : public DraftView {
  public:
    // The saved settings; the volume is selected
    void begin(const Settings &settings);

    // ----- What the screen reads (display/DraftView.h, which works out the rest: style(), timed(), readyVolume()...) -----
    const Settings &settings() const override { return settings_; }   // working values (may not be saved)
    ActiveParameter active() const override { return active_; }
    int16_t calibrationValue() const override { return calibrationValue_; }   // the cup weight entered in CAL

    // Values that come from outside (the phone): they replace the working ones
    void replace(const Settings &settings) { settings_ = settings; }
    void select(ActiveParameter parameter) { active_ = parameter; }
    const char *activeName() const;   // the parameter selected, by its name on the console (RemoteSettings.cpp; "cal" is not in that list)
    bool activeAvailable() const { return available(active_); }
    bool volumeAvailable() const { return available(PARAMETER_VOLUME); }   // not with "Manual"

    // The parameter after the selected one in the cycle of the parameters, skipping CAL when there is none:
    //   volume -> [CAL, only after an extraction] -> pre-infusion -> warm -> limit -> wait -> flush -> temperature -> volume
    ActiveParameter next() const;

    // The parameter reached by turning `steps` notches from `from` in the same cycle (negative: backwards), wrapping
    // around: one notch back from the volume is the temperature. The same list and the same availability rules as next() (CAL
    // only after an extraction, only what the profile chosen uses).
    ActiveParameter moved(ActiveParameter from, int16_t steps) const;

    // The cycle as the ring of the settings mode shows it: how many parameters it has now, and the place of the selected one (from 0,
    // the volume first)
    uint8_t cycleCount() const { return availableBefore(PARAMETER_COUNT); }
    uint8_t cyclePlace() const { return availableBefore(active_); }

    // Where the value of the selected parameter is between its limits, those of adjust(): 0 to SETTINGS_GAUGE_FULL. In the notches of
    // the encoder for the pre-infusion.
    uint16_t gaugePart() const;

    // Adds delta to the selected parameter, kept between VALUE_MIN and its maximum (VOLUME_MAX, PREINFUSION_MAX_ML,
    // PREINFUSION_WAIT_MAX_SECONDS, FLUSH_MAX_SECONDS, BREWING_TEMPERATURE_MAX...). steaming: the temperature is the
    // steaming one. Returns true if the value changed. With the "Manual" profile the volume is not a target: it does not change.
    bool adjust(int16_t delta, bool steaming);

    // The settings of the profile chosen take their defaults, those of a profile never written (and the duration of "Time", kept apart)
    void resetProfile();

    // The profile chosen at rest (ParameterPanel::selectProfile): a coffee, or a utility OVER a coffee, which stays the one of the settings
    void setProfile(int16_t profile) {
      settings_.switchProfile(profile);
      settings_.utility = 0;
    }
    void setUtility(int16_t utility, int16_t coffee) {
      setProfile(coffee);
      settings_.utility = utility;
    }
    void leaveUtility() { settings_.utility = 0; }   // the coffee it was chosen over is back

    // The entry of CAL, the cup weight that calibrates the loss (see Config.h). offerCalibration(): an AUTO extraction that gave
    // estimateMl is over, the CAL parameter joins the cycle, starting at estimateMl (the cup weight is entered there).
    // withdrawCalibration(): it leaves the cycle (new extraction, CAL validated); the selection is not moved here, the interface does it
    // (ParameterPanel::withdrawCalibration(), closeCalibration()). The correction itself is the machine's
    // (MachineControl::cupWeightEntered(), volume/LossCalibration), which gives the new loss to setLoss() through the snapshot.
    void offerCalibration(uint16_t estimateMl);
    void withdrawCalibration() { calibrationAvailable_ = false; }
    void setLoss(float loss) { settings_.loss = loss; }   // the loss corrected by a weighing (CAL or the scale)
    bool calibrationAvailable() const { return calibrationAvailable_; }
    bool calibrationChanged() const { return calibrationValue_ != calibrationStart_; }   // a weight was entered in CAL

  private:
    bool available(ActiveParameter parameter) const;   // the parameter is in the cycle
    uint8_t availableBefore(uint8_t end) const;        // how many of the parameters before "end" are in the cycle

    // The selected parameter: its value, and its limits in notches of the encoder (the value itself, but for the pre-infusion). The one
    // place of the limits: adjust() and gaugePart() read them here. steaming: the temperature is the steaming one.
    struct Limits {
      int16_t min, max;
    };
    const int16_t &value(bool steaming) const;
    Limits limits(bool steaming) const;
    int16_t notchOf(int16_t value) const;
    int16_t valueOf(int16_t notch) const;

    Settings settings_ = {};
    ActiveParameter active_ = PARAMETER_VOLUME;
    bool calibrationAvailable_ = false;
    int16_t calibrationValue_ = 0;   // the cup weight entered (starts at the estimate)
    int16_t calibrationStart_ = 0;   // the estimate of the extraction
};
