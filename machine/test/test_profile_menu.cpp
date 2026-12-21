// The menu of the profiles on a machine that lacks a sensor (built without PRESSURE_SENSOR, see run.sh): a profile that needs it is
// not offered, the others stay in alphabetical order, and what was stored about it keeps its meaning.

#include <cstdio>
#include <string.h>
#include <strings.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "TestSupport.h"

int main() {
  // Every profile offered can be run, in alphabetical order of the names shown
  for (uint8_t i = 0; i < profileCount(); i++) {
    CHECK((profileAt(i).requiredSensors() & PROFILE_SENSOR_PRESSURE) == 0);
    CHECK(i == 0 || strcasecmp(profileAt(i - 1).shortName, profileAt(i).shortName) < 0);
  }

  // "Adaptive" (slot 1) needs the transducer: gone from the menu, a stored choice of it gives the AUTO profile, its name is still known
  for (uint8_t i = 0; i < profileCount(); i++) {
    CHECK(profileAt(i).slot != 1);
  }
  CHECK(strcmp(profileAt(profileIndexOfSlot(1)).id, "current_auto") == 0);
  CHECK(strcmp(profileNameOfSlot(1), "Adaptive") == 0);

  // The others are there (Constant Flow with the Out sensor only)
#ifdef FLOW_OUT_SENSOR
  CHECK(profileCount() == 5 && strcmp(profileAt(2).id, "constant_flow") == 0);
#else
  CHECK(profileCount() == 4);
#endif

  if (fails == 0) {
    printf("test_profile_menu: ALL OK\n");
  }
  return fails;
}
