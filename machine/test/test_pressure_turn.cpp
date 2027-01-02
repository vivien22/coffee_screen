// The pressure changed by the encoder while an extraction runs (ProfilePhase::adjustable, asked by the user 2026-12-26: "Flat" only): what
// ExtractionController makes of the notches. The formula of the setpoint alone is in test_phase_setpoint, the gesture and the screen in test_machine.

#include <cstdio>
#include <cmath>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "MenuSettings.h"
#include "TestSupport.h"

static bool near(float a, float b) { return fabsf(a - b) < 0.02f; }

static const ShotProfile &flat() { return profileOfSlot(6); }

struct Shot {
  FlowSensor f;
  CupCounter cup;
  ExtractionController e;
  float bar = 0.0f;
  float largestStep = 0.0f;   // of the setpoint, from one pass of 10 ms to the next

  Shot() : cup(f), e(4, 16, f, cup) {
    e.begin();
    e.setPressure(0.0f, 0.0f, true);
    t = 1000;
  }

  // The pressure follows its setpoint, 2 ml/s go in
  void run(uint32_t ms, float mlPerS = 2.0f) {
    for (uint32_t i = 0; i < ms / 10; i++) {
      const float before = e.pressureSetpoint(t);
      const uint8_t phase = e.phaseIndex();
      t += 10;
      f.in += mlPerS / 100;
      e.setPressure(bar, 0.0f, true);
      e.update(t, 99);
      if (e.phaseIndex() == phase) largestStep = fmaxf(largestStep, fabsf(e.pressureSetpoint(t) - before));
      if (e.pressureSetpoint(t) > 0) bar = e.pressureSetpoint(t);
    }
  }
  void turn(int16_t steps) { e.turnPressure(steps, t); }
  float setpoint() { return e.pressureSetpoint(t); }
};

int main() {
  // ---- "Flat" held at its 6 bar: 0.5 bar per notch, without a jump, between the limits
  {
    Shot s;
    s.e.start(t, menu(0, 0, 0.0f), &flat());
    CHECK(s.e.pressureAdjustable() && s.e.pressureTurns() == 0);
    s.run(4000);
    CHECK(near(s.setpoint(), 6));
    s.largestStep = 0;
    s.turn(1);
    CHECK(near(s.setpoint(), 6) && s.e.pressureTargetBar() == 6.5f && s.e.pressureTurns() == 1);
    s.run(100);
    CHECK(near(s.setpoint(), 6.2f));
    s.run(200);
    CHECK(s.setpoint() == 6.5f);
    s.turn(-3); s.run(1000);
    CHECK(s.setpoint() == 5.0f);

    // at a limit: it stays there, and the turn counts all the same (the screen shows the setpoint)
    s.turn(50); s.run(3000);
    CHECK(s.setpoint() == PRESSURE_TARGET_MAX_BAR);
    const uint8_t turns = s.e.pressureTurns();
    s.turn(1); s.run(500);
    CHECK(s.setpoint() == PRESSURE_TARGET_MAX_BAR && s.e.pressureTurns() == turns + 1);
    s.turn(-100); s.run(6000);
    CHECK(s.setpoint() == PRESSURE_TARGET_MIN_BAR && s.e.isActive());
    CHECK(s.largestStep < PRESSURE_TURN_BAR_PER_S * 0.01f + 0.001f);

    for (int i = 0; i < 600; i++) { s.turn(1); CHECK(s.e.pressureTurns() != 0); }   // (0 says that there was none)

    // for this extraction only
    s.e.stop(EXTRACTION_FINISHED);
    CHECK(!s.e.pressureAdjustable());
    s.turn(-4);
    s.run(1000, 0);
    s.bar = 0;
    s.e.start(t, menu(0, 0, 0.0f), &flat());
    CHECK(s.e.pressureTargetBar() == 6.0f && s.e.pressureTurns() == 0);
    s.run(4000);
    CHECK(s.setpoint() == 6.0f && flat().phases[2].pump.pressureBar == 6.0f);
  }

  // ---- during the ramp of the start (6 bar in 3 s): on from the point reached, to the new target
  {
    Shot s;
    s.e.start(t, menu(0, 0, 0.0f), &flat());
    s.run(1000);
    CHECK(near(s.setpoint(), 2));
    s.turn(-6);   // 3 bar
    s.run(200);
    CHECK(near(s.setpoint(), 2.4f));
    s.run(1000);
    CHECK(s.setpoint() == 3.0f && s.largestStep < PRESSURE_TURN_BAR_PER_S * 0.01f + 0.001f);
  }

  // ---- in the pre-infusion and its wait, a turn is lost: it is not kept for the phase that holds the pressure
  {
    Shot s;
    s.e.start(t, menu(10, 5, 0.0f), &flat());
    s.run(1000);
    CHECK(s.e.state() == EXTRACTION_PREINFUSION && !s.e.pressureAdjustable());
    s.turn(2);
    s.run(6000);
    CHECK(s.e.state() == EXTRACTION_PREINFUSION_WAIT);
    s.turn(2);
    s.run(9000);
    CHECK(s.e.state() == EXTRACTION_RUNNING && s.e.pressureAdjustable() && s.setpoint() == 6.0f && s.e.pressureTurns() == 0);
  }

  // ---- paused for lack of water: nothing. After it the setpoint is where it was
  {
    Shot s;
    s.e.start(t, menu(0, 0, 0.0f), &flat());
    s.run(4000);
    s.turn(2); s.run(1000);
    s.run(NO_FLOW_TIMEOUT_MS + 1500, 0.0f);
    CHECK(s.e.paused() && !s.e.pressureAdjustable());
    s.turn(-4);
    s.run(2000, 0.0f);
    s.e.resume(t);
    CHECK(s.e.pressureAdjustable() && s.setpoint() == 7.0f);
    s.run(1000);
    CHECK(s.setpoint() == 7.0f);
  }

  // ---- without a pressure to trust the pump is at full power whatever the setpoint: a turn does nothing. The one made before is held again after it
  {
    Shot s;
    s.e.start(t, menu(0, 0, 0.0f), &flat());
    s.run(4000);
    s.turn(-4); s.run(2000);
    CHECK(s.e.pressureAdjustable() && s.setpoint() == 4.0f && s.e.pressureTurns() == 1);
    s.e.setPressure(0.0f, 0.0f, false);
    CHECK(!s.e.pressureAdjustable());
    s.turn(6);
    CHECK(s.e.pressureTargetBar() == 4.0f && s.e.pressureTurns() == 1);
    s.run(1000);
    CHECK(s.e.pressureAdjustable() && s.setpoint() == 4.0f && s.e.isActive());
  }

  // ---- a flow limit makes it hold a flow, "Adaptive" says nothing: a turn does nothing in any phase
  {
    Shot s;
    s.e.start(t, menu(0, 0, 2.5f), &flat());
    s.run(3000);
    s.turn(2);
    CHECK(s.e.isActive() && !s.e.pressureAdjustable() && s.e.pumpSetpoint(t) == 2.5f && s.e.pressureTurns() == 0);
  }
  {
    Shot s;
    s.e.startProfile(t, profileOfSlot(1));
    int held = 0;
    for (int i = 0; i < 300 && s.e.isActive(); i++) {
      if (s.e.phaseIndex() < 2) s.bar = 4.0f;   // (the filling and the soak end on a pressure)
      s.run(100);
      s.turn(2);
      CHECK(!s.e.pressureAdjustable() && s.e.pressureTurns() == 0 && s.setpoint() <= 9.0f);
      held += s.setpoint() == 9.0f;
    }
    CHECK(held > 5);
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
