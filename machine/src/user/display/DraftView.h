/*
  DraftView: what the screen reads of the settings being edited, and nothing more.

  The draft itself (the working values, the parameter selected, the weight entered in CAL) belongs to the user side
  (ui/ParameterEditor), which changes it. The screen only has to DRAW it: it is given this read-only view, declared here so that
  display/ knows nobody above it (ui/ includes display/, never the other way). Whoever owns the draft implements the three
  questions below; everything else the screen asks is worked out here from their answers, so that the editor and the screen cannot
  disagree on what a profile shows.

  No data: a view costs its owner one pointer (the table of the three functions).
*/

#pragma once
#include <stdint.h>
#include "../../common/model/Settings.h"
#include "../../common/model/ShotProfile.h"   // profileStyle()

// Parameter selected on the screen (large digits), adjusted by the encoder.
// A turn in the settings mode moves to the next or the previous one, in the order of this enum (it loops), and a push of the select
// button edits it. AUTO: volume, CAL (only after an extraction), pre-infusion, warm, limit, pressure, wait, flush, temperature; a parameter the
// profile does not use is skipped (MANUAL: warm, flush, temperature).
// The warm up volume too, with the "WARM" tag.
// The pre-infusion volume is shown in the volume field with the "PRE" tag; the wait and flush times
// are shown in the duration field with the "WAIT" / "FLUSH" tag.
enum ActiveParameter {
  PARAMETER_VOLUME,
  PARAMETER_CALIBRATION,        // AUTO mode, after an extraction: the real weight of the cup (g), corrects the loss
  PARAMETER_PREINFUSION,        // pre-infusion volume (ml)
  PARAMETER_WARM,               // water of the warm up of the cup (ml)
  PARAMETER_FLOW_LIMIT,         // AUTO, after the pre-infusion: flow limit of the extraction (ml/s, 0.1 steps), 0 = none
  PARAMETER_PRESSURE,           // "Flat": the pressure its main extraction holds (whole bar), with the tag LIMIT too
  PARAMETER_PREINFUSION_WAIT,   // wait time after the pre-infusion (s)
  PARAMETER_FLUSH,              // flush time (s)
  PARAMETER_TEMPERATURE,
  PARAMETER_COUNT
};

class DraftView {
  public:
    // ----- What the owner of the draft answers -----
    virtual const Settings &settings() const = 0;    // working values (may not be saved)
    virtual ActiveParameter active() const = 0;      // the parameter the encoder sets
    virtual int16_t calibrationValue() const = 0;    // the cup weight being entered in CAL (g)

    // ----- What follows from the working values -----
    // The temperature being set: the steaming one in the steaming mode
    int16_t temperatureSetting(bool steaming) const { return steaming ? settings().steamingTemperature : settings().temperature; }

    ProfileStyle style() const { return profileStyle(settings().chosenProfile()); }
    // No target volume: the "Manual" or "Time" profile, a utility
    bool manualLike() const { return style() != PROFILE_STYLE_VOLUME; }
    // A utility ("Clean"): the main screen has a layout of its own, its steps and its time
    bool utility() const { return style() == PROFILE_STYLE_UTILITY; }
    // The "Time" profile: where the volume is the main parameter of the others, its duration is (shown large, set by the encoder)
    bool timed() const { return style() == PROFILE_STYLE_TIME; }

    // The fields when nothing is going on: the target volume (0 without one) and the target duration (0 without one)
    uint16_t readyVolume() const { return manualLike() ? 0 : settings().volume; }
    // The steps of the programme of a utility, which take the place of the volume; 0: not a utility, a volume is shown
    uint8_t readySteps() const {
      const ShotProfile &profile = profileAt(settings().chosenProfile());
      return profile.utility ? profile.pumpPhasesBefore(profile.phaseCount) : 0;
    }
    // (a utility that pumps volumes: how long it lasts is not known)
    uint16_t readyDuration() const {
      const ShotProfile &profile = profileAt(settings().chosenProfile());
      return profile.utility ? (profile.pumpsVolumes() ? 0 : profile.secondsBefore(profile.phaseCount)) : timed() ? settings().timeSeconds : 0;
    }

  protected:
    // A view is never deleted through this type (the draft lives as long as the machine): no virtual destructor needed
    ~DraftView() = default;
};
