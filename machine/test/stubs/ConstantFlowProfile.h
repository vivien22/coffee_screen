// A profile with a "constant-flow" pump, for the tests alone. It was "Const Flow" of the menu, removed on 2026-12-27: the pump mode is kept for a
// profile to come, so its tests are too. As tools/profile_to_header.py wrote it from its JSON.
#pragma once
#include "src/common/model/ShotProfile.h"

static const ShotProfile TEST_CONSTANT_FLOW = {
  "constant_flow", "Constant Flow", "Const Flow", 1, 0, 0, 4, 3, {
    { "Pre-infusion", PROFILE_KIND_PREINFUSION, 1, 30, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 100, 0.0f, 0.0f }, 1, { { PROFILE_TARGET_PUMPED, PROFILE_OP_GTE, 10.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { "Attente (trempage)", PROFILE_KIND_PREINFUSION, 1, 5, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { "Extraction a debit constant", PROFILE_KIND_BREW, 1, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_CONSTANT_FLOW, 0, 0.0f, 0.0f }, 1, { { PROFILE_TARGET_VOLUMETRIC, PROFILE_OP_GTE, 40.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } },
    { 0, PROFILE_KIND_BREW, 0, 0, PROFILE_TRANSITION_INSTANT, 0, PROFILE_RAMP_TIME, 0, 0.0f, { PROFILE_PUMP_LEVEL, 0, 0.0f, 0.0f }, 0, { { 0, 0, 0.0f }, { 0, 0, 0.0f }, { 0, 0, 0.0f } } }
  }
};
