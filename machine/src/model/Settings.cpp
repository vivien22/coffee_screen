// Settings.cpp: the defaults of the values each profile keeps for itself.

#include "Settings.h"
#include "../config/Config.h"
#include "ShotProfile.h"

// Its JSON says the volume, the pre-infusion, the wait and the timeout; the temperature, the flow limit and the loss are those of the
// machine, and the pump level 0 means "the level of the profile".
ProfileValues profileDefaults(uint8_t slot) {
  const ProfileJsonValues json = profileJsonValues(profileOfSlot(slot));
  return {DEFAULT_TEMPERATURE, (int16_t)json.volume, (int16_t)json.preinfusion, (int16_t)json.wait, DEFAULT_FLOW_LIMIT_TENTHS, 0,
          (int16_t)json.timeout, DEFAULT_LOSS_ML};
}
