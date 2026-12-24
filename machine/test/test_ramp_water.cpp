// A ramp that follows the water instead of the time (the "target" of a GaggiMate transition, decided by the user 2026-12-24): the
// setpoint of the pump in an extraction run by ExtractionController, the water and the weight given by the test. The formula alone is in
// test_phase_setpoint; what the converter accepts, in web/test_profile_editor.js.

#include <cstdio>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"

static const uint32_t PASS_MS = 10;
static const float BAR = 0.5f;          // the pressure read: under 1 bar the count of the cup stays the simple one, In - Out - loss
static const float LOSS_ML = 5.0f;
static const uint16_t MENU_ML = 36;     // the volume of the menu

static bool near(float a, float b) { return fabsf(a - b) < 0.1f; }

// 2 s of pump at 100 %, then a ramp to 9 bar from the pressure read (BAR)
static ShotProfile profileWithRamp(uint8_t rampOver, float length, uint8_t transition = PROFILE_TRANSITION_LINEAR) {
  ShotProfile p = {};
  p.id = p.label = p.shortName = "Ramp";
  p.phaseCount = 2;

  ProfilePhase &fill = p.phases[0];
  fill.name = "Fill";
  fill.kind = PROFILE_KIND_BREW;
  fill.valve = 1;
  fill.durationSeconds = 2;
  fill.pump.mode = PROFILE_PUMP_LEVEL;
  fill.pump.level = 100;

  ProfilePhase &ramp = p.phases[1];
  ramp.name = "Ramp";
  ramp.kind = PROFILE_KIND_BREW;
  ramp.valve = 1;
  ramp.durationSeconds = 60;
  ramp.pump.mode = PROFILE_PUMP_PRESSURE;
  ramp.pump.pressureBar = 9.0f;
  ramp.transition = transition;
  ramp.adaptive = 1;
  ramp.rampOver = rampOver;
  ramp.transitionSeconds = length;
  return p;
}

static void addTarget(ProfilePhase &phase, uint8_t type, float value) {
  phase.targets[phase.targetCount++] = {type, PROFILE_OP_GTE, value};
}

struct Shot {
  FlowSensor f;
  CupCounter cup;
  ExtractionController e;
  bool scale = false;
  float grams = 0.0f;

  explicit Shot(bool withScale = false) : cup(f), e(4, 16, f, cup), scale(withScale) {
    e.begin();
    t = 1000;
    cup.setLossMl(LOSS_ML);
  }

  void start(const ShotProfile &profile) {
    if (scale) cup.sample(grams, t);
    e.setPressure(BAR, 0.0f, true);
    e.startProfile(t, profile);
  }

  // The time goes by, with this much water going through (and this weight arriving in the cup)
  void run(uint32_t ms, float ml, float weight = 0.0f) {
    const int passes = ms / PASS_MS;
    for (int i = 0; i < passes; i++) {
      t += PASS_MS;
      f.in += ml / passes;
      grams += weight / passes;
      if (scale) cup.sample(grams, t);
      e.setPressure(BAR, 0.0f, true);
      e.update(t, MENU_ML);
    }
  }

  // The fill, until the ramp begins: 10 ml through, so 5 ml in the cup of the sensors
  void fill(float weight = 0.0f) {
    run(1990, 10.0f, weight);
    run(10, 0.0f);
    CHECK(e.phaseIndex() == 1);
  }

  float bar() { return e.pumpSetpoint(t); }
};

// The setpoint of a linear ramp done in part
static float at(float part) { return BAR + (9.0f - BAR) * part; }

int main() {
  // ---- over the cup (flow sensors): 10 ml after the start of the PHASE, whatever the time it takes
  {
    Shot s;
    s.start(profileWithRamp(PROFILE_RAMP_CUP, 10.0f));
    s.fill();
    CHECK(near(s.bar(), at(0.0f)));                 // the 5 ml already in the cup do not count
    s.run(1000, 2.5f);
    CHECK(near(s.bar(), at(0.25f)));
    s.run(2000, 0.0f);                              // no water: the time alone moves nothing
    CHECK(near(s.bar(), at(0.25f)));
    s.run(1000, 5.0f);
    CHECK(near(s.bar(), at(0.75f)));
    s.run(1000, 5.0f);                              // past the end: the setpoint of the phase, not over it
    CHECK(s.e.isActive() && s.bar() == 9.0f);
  }

  // ---- over the weight, with the scale: its grams, not the water of the sensors
  {
    Shot s(true);
    s.start(profileWithRamp(PROFILE_RAMP_CUP, 10.0f));
    s.fill(4.0f);
    CHECK(s.e.weighed() && near(s.bar(), at(0.0f)));
    s.run(2000, 10.0f, 5.0f);
    CHECK(near(s.bar(), at(0.5f)));

    // The cup is lifted: its weight falls, the setpoint stays. It goes on once the cup holds more than before
    s.run(200, 0.0f, -9.0f);
    CHECK(near(s.bar(), at(0.5f)));
    s.run(200, 0.0f, 9.0f);
    s.run(3000, 5.0f, 2.0f);
    CHECK(s.bar() > at(0.65f) && s.bar() < at(1.0f));
  }

  // ---- over the water pumped since the start of the phase: the loss of the cup has nothing to do with it
  {
    Shot s;
    s.start(profileWithRamp(PROFILE_RAMP_PUMPED, 20.0f));
    s.fill();
    CHECK(near(s.bar(), at(0.0f)));
    s.run(1000, 5.0f);
    CHECK(near(s.bar(), at(0.25f)));
    s.f.out += 5.0f;                                // what goes back through the OPV was not pumped in: the setpoint does not go back
    s.run(1000, 0.0f);
    CHECK(near(s.bar(), at(0.25f)));
    s.run(1000, 10.0f);                             // 15 in, 5 out
    CHECK(near(s.bar(), at(0.5f)));
  }

  // ---- no length: up to the volume target of the phase, which is the volume of the MENU (36), not the one of the JSON (90)
  {
    ShotProfile p = profileWithRamp(PROFILE_RAMP_CUP, 0.0f);
    addTarget(p.phases[1], PROFILE_TARGET_VOLUMETRIC, 90.0f);
    Shot s;
    s.start(p);
    s.fill();
    s.run(4000, 15.5f);                             // 5 ml in the cup at the start: 31 to go
    CHECK(near(s.bar(), at(0.5f)));
  }

  // ---- no length: up to the pumped target of the phase
  {
    ShotProfile p = profileWithRamp(PROFILE_RAMP_PUMPED, 0.0f);
    addTarget(p.phases[1], PROFILE_TARGET_PUMPED, 20.0f);
    Shot s;
    s.start(p);
    s.fill();
    s.run(2000, 10.0f);
    CHECK(near(s.bar(), at(0.5f)));
  }

  // ---- nothing says how much water: the ramp follows the time, over the phase (as one over the time without a length)
  for (uint8_t over : {(uint8_t)PROFILE_RAMP_CUP, (uint8_t)PROFILE_RAMP_PUMPED, (uint8_t)PROFILE_RAMP_TIME}) {
    ShotProfile p = profileWithRamp(over, 0.0f);
    p.phases[1].durationSeconds = 20;
    Shot s;
    s.start(p);
    s.fill();
    s.run(5000, 5.0f);
    CHECK(near(s.bar(), at(0.25f)));

    p.phases[1].durationSeconds = 0;                // not even a duration: the setpoint at once
    Shot now;
    now.start(p);
    now.fill();
    CHECK(now.bar() == 9.0f);
  }

  // ---- the easing is the one of the progress, whatever makes it
  {
    Shot s;
    s.start(profileWithRamp(PROFILE_RAMP_CUP, 10.0f, PROFILE_TRANSITION_EASE_IN));
    s.fill();
    s.run(1000, 5.0f);
    CHECK(near(s.bar(), at(0.25f)));                // half of the water: a quarter of the way
  }

  // ---- a pause (no water): the ramp goes on from where it was, the time of the pause does nothing
  {
    Shot s;
    s.start(profileWithRamp(PROFILE_RAMP_PUMPED, 20.0f));
    s.fill();
    s.run(1000, 10.0f);
    CHECK(near(s.bar(), at(0.5f)));
    while (!s.e.paused() && t < 60000) {            // the pump runs dry (the pressure read is under the setpoint: the pump is on)
      s.run(100, 0.0f);
    }
    CHECK(s.e.paused());
    t += 20000;
    CHECK(s.e.resume(t) == 20000 && near(s.bar(), at(0.5f)));
    s.run(1000, 5.0f);
    CHECK(near(s.bar(), at(0.75f)));
  }

  // ---- each phase counts its own water, and a ramp that is not adaptive starts from the last setpoint
  {
    ShotProfile p = profileWithRamp(PROFILE_RAMP_PUMPED, 10.0f);
    addTarget(p.phases[1], PROFILE_TARGET_PUMPED, 10.0f);
    p.phases[2] = p.phases[1];
    p.phases[2].pump.pressureBar = 6.0f;
    p.phases[2].adaptive = 0;
    p.phases[2].targetCount = 0;
    p.phaseCount = 3;
    Shot s;
    s.start(p);
    s.fill();
    s.run(2000, 10.0f);
    s.run(50, 0.5f);
    CHECK(s.e.phaseIndex() == 2 && s.bar() > 8.0f && s.bar() <= 9.0f);
    const float from = s.bar();
    s.run(2000, 5.0f);
    CHECK(fabsf(s.bar() - (from + 6.0f) / 2.0f) < 0.2f);      // (a ramp down)
    s.run(2000, 6.0f);
    CHECK(near(s.bar(), 6.0f));
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
