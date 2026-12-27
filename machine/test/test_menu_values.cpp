// The settings of the menu on their way to the profile that runs (model/MenuValues.h): each one arrives in its own field, in the unit of
// the profile, and only for a profile that takes it. For every profile of the menu, from Settings to ExtractionController::profile().

#include <cstdio>
#include <cmath>
#include <string.h>
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/common/model/Settings.h"
#include "src/core/control/ExtractionController.h"
#include "src/core/storage/SettingsStore.h"
#include "TestSupport.h"
#include "MenuSettings.h"
#include "ConstantFlowProfile.h"

static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

// Settings whose six values all differ: two of them exchanged would be seen
static Settings different(uint8_t profile) {
  static SettingsStore store;
  Settings s = store.load();
  s.switchProfile(profile);
  s.preinfusion = 12;
  s.preinfusionWait = 7;
  s.flowLimit = 25;   // tenths of ml/s
  s.preinfusionPump = 60;
  s.preinfusionTimeout = 45;
  s.pressureBar = 6;
  return s;
}

// The profile that runs when these settings are started
static ShotProfile started(const Settings &s) {
  FlowSensor f;
  CupCounter c(f);
  ExtractionController e(4, 16, f, c);
  e.begin();
  e.start(t, s.menuValues(), &profileAt((uint8_t)s.profile));
  return e.profile();
}

static const ProfilePhase *preinfusionOf(const ShotProfile &p) {
  for (uint8_t i = 0; i < p.phaseCount; i++) {
    if (p.phases[i].kind == PROFILE_KIND_PREINFUSION && p.phases[i].pumpRuns()) {
      return &p.phases[i];
    }
  }
  return 0;
}
static const ProfilePhase *waitOf(const ShotProfile &p) {
  for (uint8_t i = 0; i < p.phaseCount; i++) {
    if (p.phases[i].kind == PROFILE_KIND_PREINFUSION && !p.phases[i].pumpRuns()) {
      return &p.phases[i];
    }
  }
  return 0;
}

int main() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  t = 1000;
  uint8_t menuProfiles = 0, constantFlows = 0, held = 0;

  // A constant flow keeps its mode, whatever the limit (no profile of the menu has one)
  for (const ProfilePhase &phase : makeMenuProfile(TEST_CONSTANT_FLOW, menu(12, 7, 2.5f)).phases) {
    if (phase.kind == PROFILE_KIND_BREW && phase.pumpRuns()) {
      CHECK(phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW);
      constantFlows++;
    }
  }

  for (uint8_t i = 0; i < profileCount(); i++) {
    const ShotProfile &source = profileAt(i);
    const Settings s = different(i);
    const MenuValues values = s.menuValues();

    // What the settings hand over: nothing for what the profile does not take
    CHECK(values.preinfusionMl == (source.menu ? 12 : 0));
    CHECK(values.waitSeconds == (source.menu ? 7 : 0));
    CHECK(near(values.flowLimitMlPerS, source.takesFlowLimit() ? 2.5f : 0.0f));
    CHECK(near(values.pressureBar, source.takesPressure() ? 6.0f : 0.0f));
    CHECK(values.preinfusionPump == 60 && values.timeoutSeconds == 45);
    if (!source.menu) {
      continue;   // (startProfile(): it runs as its JSON says)
    }
    menuProfiles++;

    // What runs
    const ShotProfile run = started(s);
    const ProfilePhase *pre = preinfusionOf(run), *wait = waitOf(run);
    CHECK(pre && wait && run.phaseCount == source.phaseCount);
    if (pre && wait) {
      CHECK(pre->find(PROFILE_TARGET_PUMPED) && near(pre->find(PROFILE_TARGET_PUMPED)->value, 12.0f));
      CHECK(pre->pump.mode == PROFILE_PUMP_LEVEL && pre->pump.level == 60 && pre->durationSeconds == 45);
      CHECK(wait->durationSeconds == 7);
    }
    for (uint8_t k = 0; k < run.phaseCount; k++) {
      const ProfilePhase &phase = run.phases[k];
      if (phase.kind != PROFILE_KIND_BREW) {
        continue;
      }
      CHECK(source.takesFlowLimit() && phase.pump.mode == PROFILE_PUMP_FLOW && near(phase.pump.flowMlPerS, 2.5f));
      if (source.takesPressure()) {
        CHECK(near(phase.pump.pressureBar, 6.0f));
        held++;
      }
    }

    // 0 = no pre-infusion and no wait; a wait of 0 = no wait; "Auto" = until the puck resists
    Settings other = s;
    other.preinfusion = 0;
    CHECK(!preinfusionOf(started(other)) && !waitOf(started(other)));
    other.preinfusion = PREINFUSION_AUTO;
    other.preinfusionWait = 0;
    const ShotProfile automatic = started(other);
    const ProfilePhase *full = preinfusionOf(automatic);
    CHECK(full && full->targetCount == 1 && full->targets[0].type == PROFILE_TARGET_RESISTANCE && !waitOf(automatic));
  }
  CHECK(menuProfiles >= 3 && constantFlows > 0 && held > 0);   // each case was met

  if (fails == 0) {
    printf("test_menu_values: ALL OK\n");
  }
  return fails;
}
