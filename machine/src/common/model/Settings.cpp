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

void Settings::resetProfile() {
  apply(profileDefaults(slot()));
  if (profileStyle((uint8_t)profile) == PROFILE_STYLE_TIME) {
    timeSeconds = profileTimeSeconds();   // its main setting, kept apart
  }
}

// (not in the class: kept out of the frames of its callers, which hold a whole profile)
MenuValues Settings::menuValues() const {
  return MenuValues((uint16_t)usedPreinfusion(), (uint16_t)usedWait(), usedFlowLimit() / 10.0f, (uint8_t)preinfusionPump,
                    (uint16_t)preinfusionTimeout, (float)usedPressure());
}

// (the menu adds no need of a pressure: the copy is made only for a profile that has one)
bool Settings::needsPressure() const {
  const ShotProfile &source = profileAt(chosenProfile());
  return source.needsPressure() && (!source.menu || makeMenuProfile(source, menuValues()).needsPressure());
}

bool usesFirstDrop(const Settings &view) {
  if (profileStyle((uint8_t)view.profile) != PROFILE_STYLE_VOLUME) {
    return false;
  }
  const MenuValues values = view.menuValues();
  const ShotProfile &source = profileAt((uint8_t)view.profile);
  return source.menu ? makeMenuProfile(source, values).countsFirstDrop() : source.countsFirstDrop();
}
