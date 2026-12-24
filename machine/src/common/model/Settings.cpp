// Settings.cpp: the defaults of the values each profile keeps for itself.

#include "Settings.h"
#include "../config/Config.h"
#include "ShotProfile.h"

// Its JSON says the volume, the pre-infusion, the wait, the timeout and the pressure it holds (0: none); the temperature, the flow limit and the loss are those of the
// machine, and the pump level 0 means "the level of the profile".
ProfileValues profileDefaults(uint8_t slot) {
  const ShotProfile &profile = profileOfSlot(slot);
  const ProfileJsonValues json = profileJsonValues(profile);
  return {DEFAULT_TEMPERATURE, (int16_t)json.volume, (int16_t)json.preinfusion, (int16_t)json.wait, DEFAULT_FLOW_LIMIT_TENTHS,
          (int16_t)(profile.heldPressureBar() + 0.5f), 0, (int16_t)json.timeout, DEFAULT_LOSS_ML};
}

bool usesFirstDrop(const Settings &view, uint8_t profile) {
  if (profileStyle(profile) != PROFILE_STYLE_VOLUME) {
    return false;
  }
  const ShotProfile &source = profileAt(profile);
  return source.menu ? makeMenuProfile(source, view.preinfusion, view.preinfusionWait, 0.0f).countsFirstDrop()
                     : source.countsFirstDrop();
}
