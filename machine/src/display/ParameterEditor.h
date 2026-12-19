/*
  ParameterEditor: the settings being edited by the user and the parameter selected, without any drawing.

  It holds the working values (not saved yet: the machine saves them), which parameter the encoder sets, the cycle of the double
  push, the limits of each value, and the cup weight entered in CAL with the correction of the loss it gives. ScreenController shows
  what it holds.

  Pure logic (no Arduino): tested through ScreenController and the machine (test/test_machine.cpp...).
*/

#pragma once
#include <stdint.h>
#include "../settings/Settings.h"
#include "../settings/ShotProfile.h"   // profileStyle()

// Parameter selected on the screen (large digits), adjusted by the encoder.
// A push in the settings mode selects the next one, in the order of this enum, then loops back to the volume.
// AUTO mode: volume, CAL (only after an extraction), pre-infusion, warm, limit, wait, flush, temperature. Nothing is set in MANUAL (it only
// lasts one extraction).
// The warm up volume too, with the "WARM" tag.
// The pre-infusion volume is shown in the volume field with the "PRE" tag; the wait and flush times
// are shown in the duration field with the "WAIT" / "FLUSH" tag.
enum ActiveParameter {
  PARAMETER_VOLUME,
  PARAMETER_CALIBRATION,        // AUTO mode, after an extraction: the real weight of the cup (g), corrects the loss
  PARAMETER_PREINFUSION,        // pre-infusion volume (ml)
  PARAMETER_WARM,               // water of the warm up of the cup (ml)
  PARAMETER_FLOW_LIMIT,         // AUTO, after the pre-infusion: flow limit of the extraction (ml/s, 0.1 steps), 0 = none
  PARAMETER_PREINFUSION_WAIT,   // wait time after the pre-infusion (s)
  PARAMETER_FLUSH,              // flush time (s)
  PARAMETER_TEMPERATURE,
  PARAMETER_COUNT
};

class ParameterEditor {
  public:
    // The saved settings; the volume is selected
    void begin(const Settings &settings);

    const Settings &settings() const { return settings_; }   // working values (may not be saved)

    // Values that come from outside (the phone): they replace the working ones
    void replace(const Settings &settings) { settings_ = settings; }
    ActiveParameter active() const { return active_; }
    void select(ActiveParameter parameter) { active_ = parameter; }
    bool volumeAvailable() const { return available(PARAMETER_VOLUME); }   // not with "Manual"

    // The parameter after the selected one in the cycle of the parameters, skipping CAL when there is none:
    //   volume -> [CAL, only after an extraction] -> pre-infusion -> warm -> limit -> wait -> flush -> temperature -> volume
    ActiveParameter next() const;

    // The parameter reached by turning `steps` notches from `from` in the same cycle (negative: backwards), wrapping
    // around: one notch back from the volume is the temperature. The same list and the same availability rules as next() (CAL
    // only after an extraction, only what the profile chosen uses).
    ActiveParameter moved(ActiveParameter from, int16_t steps) const;

    // Adds delta to the selected parameter, kept between VALUE_MIN and its maximum (VOLUME_MAX, PREINFUSION_MAX_ML,
    // PREINFUSION_WAIT_MAX_SECONDS, FLUSH_MAX_SECONDS, TEMPERATURE_MAX...). steaming: the temperature is the
    // steaming one. Returns true if the value changed. With the "Manual" profile the volume is not a target: it does not change.
    bool adjust(int16_t delta, bool steaming);

    // The temperature being set: the steaming one in the steaming mode
    int16_t temperatureSetting(bool steaming) const { return steaming ? settings_.steamingTemperature : settings_.temperature; }

    ProfileStyle style() const { return profileStyle((uint8_t)settings_.profile); }
    // No target volume: the "Manual" or "Time" profile
    bool manualLike() const { return style() != PROFILE_STYLE_VOLUME; }
    // The "Time" profile: where the volume is the main parameter of the others, its duration is (shown large, set by the encoder)
    bool timed() const { return style() == PROFILE_STYLE_TIME; }

    // The fields when nothing is going on: the target volume (0 without one) and the target duration (0 without one)
    uint16_t readyVolume() const { return manualLike() ? 0 : settings_.volume; }
    uint16_t readyDuration() const { return timed() ? settings_.timeSeconds : 0; }
    void setProfile(int16_t profile) { settings_.switchProfile(profile); }   // the profile chosen at rest (ScreenController::selectProfile)

    // Calibration of the loss (see Config.h). offerCalibration(): an AUTO extraction that gave estimateMl is over, the CAL
    // parameter joins the cycle, starting at estimateMl (the cup weight is entered there). withdrawCalibration(): it leaves the cycle
    // (new extraction). applyCalibration(netMl): CAL is validated; netMl is In - Out of the extraction. If a weight was entered the
    // loss moves toward the measured one by CALIBRATION_GAIN (kept between 0 and LOSS_MAX_ML) and true is returned (the caller
    // selects the volume again); otherwise nothing is corrected. CAL leaves the cycle either way.
    void offerCalibration(uint16_t estimateMl);
    void withdrawCalibration() { calibrationAvailable_ = false; }
    bool applyCalibration(float netMl, float *loss = nullptr);   // loss: the one corrected, the setting if nullptr
    // The cup was weighed by the scale (weightG): the loss moves toward the measured one (netMl - weightG) by SCALE_CALIBRATION_GAIN,
    // only if they differ by SCALE_CALIBRATION_MIN_ML at least. True when the loss changed. CAL is not offered for this extraction.
    bool calibrateByWeight(float netMl, float weightG, float *loss = nullptr);
    bool calibrationAvailable() const { return calibrationAvailable_; }
    bool calibrationChanged() const { return calibrationValue_ != calibrationStart_; }   // a weight was entered in CAL
    int16_t calibrationValue() const { return calibrationValue_; }

  private:
    bool available(ActiveParameter parameter) const;   // the parameter is in the cycle

    Settings settings_ = {};
    ActiveParameter active_ = PARAMETER_VOLUME;
    bool calibrationAvailable_ = false;
    int16_t calibrationValue_ = 0;   // the cup weight entered (starts at the estimate)
    int16_t calibrationStart_ = 0;   // the estimate of the extraction
};
