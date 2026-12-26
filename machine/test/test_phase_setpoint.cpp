// PhaseSetpoint: the setpoint of a regulated pump with the transition of its phase, and the command given to the pump
// (the extraction that uses it: test_profile_run, test_constant_flow, test_regulated_pump_off)
#include "src/core/control/PhaseSetpoint.h"
#include <cmath>
#include <cstdio>
#include "TestSupport.h"

static bool near(float a, float b) { return fabsf(a - b) < 0.001f; }

static ProfilePhase phaseOf(uint8_t mode, float pressureBar, float flowMlPerS, uint8_t transition, float seconds, uint8_t adaptive) {
  ProfilePhase phase = {};
  phase.pump.mode = mode;
  phase.pump.pressureBar = pressureBar;
  phase.pump.flowMlPerS = flowMlPerS;
  phase.transition = transition;
  phase.transitionSeconds = seconds;
  phase.adaptive = adaptive;
  return phase;
}

int main() {
  // which pumps are regulated
  { ProfilePhase level = phaseOf(PROFILE_PUMP_LEVEL, 0, 0, PROFILE_TRANSITION_INSTANT, 0, 0);
    ProfilePhase pressure = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_INSTANT, 0, 0);
    ProfilePhase flow = phaseOf(PROFILE_PUMP_FLOW, 0, 2, PROFILE_TRANSITION_INSTANT, 0, 0);
    CHECK(!PhaseSetpoint::regulated(level) && PhaseSetpoint::regulated(pressure) && PhaseSetpoint::regulated(flow));
    CHECK(PhaseSetpoint::holdsPressure(pressure) && !PhaseSetpoint::holdsPressure(flow)); }

  // no transition: the setpoint of the phase at once, whatever the start
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_LINEAR, 0, 0);
    PhaseSetpoint s; s.begin(phase, 2, 4);
    CHECK(near(s.at(phase, 0, 0), 9) && near(s.at(phase, 5000, 0), 9)); }

  // a linear transition of 4 s, not adaptive: from the LAST setpoint of the pump (4 bar) to 9 bar, then it stays
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_LINEAR, 4, 0);
    PhaseSetpoint s; s.begin(phase, 2, 4);
    CHECK(near(s.at(phase, 0, 0), 4) && near(s.at(phase, 2000, 0), 6.5f) && near(s.at(phase, 4000, 0), 9) && near(s.at(phase, 9000, 0), 9)); }

  // the same, adaptive: from the MEASURE (2 bar)
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_LINEAR, 4, 1);
    PhaseSetpoint s; s.begin(phase, 2, 4);
    CHECK(near(s.at(phase, 0, 0), 2) && near(s.at(phase, 2000, 0), 5.5f) && near(s.at(phase, 4000, 0), 9)); }

  // an eased transition follows the curve of the profile; a transition down works the same way
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_FLOW, 0, 4, PROFILE_TRANSITION_EASE_IN, 2, 0);
    PhaseSetpoint s; s.begin(phase, 0, 0);
    CHECK(near(s.at(phase, 1000, 0), 1) && near(s.at(phase, 2000, 0), 4)); }   // half of the time: a quarter of the way
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 6, 0, PROFILE_TRANSITION_LINEAR, 2, 0);
    PhaseSetpoint s; s.begin(phase, 0, 9);
    CHECK(near(s.at(phase, 1000, 0), 7.5f) && near(s.at(phase, 2000, 0), 6)); }

  // after a pause begin() is not called again: the transition goes on from the start it had, with the time of the phase
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_LINEAR, 4, 1);
    PhaseSetpoint s; s.begin(phase, 1, 0);
    const float before = s.at(phase, 1000, 0);
    CHECK(near(before, 3) && near(s.at(phase, 1000, 0), before) && near(s.at(phase, 2000, 0), 5)); }

  // over the water: the part of its length that came since begin(), eased as the time would be, never back, never over 1
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_EASE_OUT, 10, 0);
    phase.rampOver = PROFILE_RAMP_CUP;
    PhaseSetpoint s; s.begin(phase, 0, 1, 20);
    CHECK(near(s.at(phase, 60000, 0), 1));                  // the time does nothing
    s.follow(phase, 25); CHECK(near(s.at(phase, 0, 0), 7));  // half of the water: three quarters of the way
    s.follow(phase, 21); CHECK(near(s.at(phase, 0, 0), 7));
    s.follow(phase, 40); CHECK(near(s.at(phase, 0, 0), 9)); }

  // without a length: up to the target of the phase, even one that changes on the way (the volume of the menu); at the target or past it: done
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 0, PROFILE_TRANSITION_LINEAR, 0, 0);
    phase.rampOver = PROFILE_RAMP_CUP;
    CHECK(!PhaseSetpoint::followsWater(phase));
    phase.targetCount = 1;
    phase.targets[0] = {PROFILE_TARGET_VOLUMETRIC, PROFILE_OP_GTE, 40};
    CHECK(PhaseSetpoint::followsWater(phase));
    PhaseSetpoint s; s.begin(phase, 0, 1, 20);
    s.follow(phase, 25); CHECK(near(s.at(phase, 0, 0), 3));
    phase.targets[0].value = 60;
    s.follow(phase, 25); CHECK(near(s.at(phase, 0, 0), 3));  // a longer way to go: it waits
    s.follow(phase, 40); CHECK(near(s.at(phase, 0, 0), 5));
    phase.targets[0].value = 20;
    s.follow(phase, 40); CHECK(near(s.at(phase, 0, 0), 9)); }

  // the target changed by the user (turn(), then the new target): from where the setpoint is, 2 bar/s, never a jump
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 6, 0, PROFILE_TRANSITION_LINEAR, 3, 1);
    PhaseSetpoint s; s.begin(phase, 0, 0);
    // held: up by half a bar in 250 ms, down again on the way
    CHECK(near(s.at(phase, 5000, 0), 6));
    s.turn(phase, 5000); phase.pump.pressureBar = 6.5f;
    CHECK(near(s.at(phase, 5000, 0), 6) && near(s.at(phase, 5100, 0), 6.2f) && near(s.at(phase, 5250, 0), 6.5f) && near(s.at(phase, 60000, 0), 6.5f));
    CHECK(near(s.at(phase, 4990, 0), 6));                   // the time of a pass that began before the turn
    s.turn(phase, 5100); phase.pump.pressureBar = 6;
    CHECK(near(s.at(phase, 5100, 0), 6.2f) && near(s.at(phase, 5150, 0), 6.1f) && near(s.at(phase, 5200, 0), 6));
    // during the ramp: on from the point reached (2 bar after 1 s), not from its start
    phase.pump.pressureBar = 6;
    s.begin(phase, 0, 0);                                   // (another phase: the turn is forgotten)
    CHECK(near(s.at(phase, 1000, 0), 2));
    s.turn(phase, 1000); phase.pump.pressureBar = 7;
    CHECK(near(s.at(phase, 1000, 0), 2) && near(s.at(phase, 2000, 0), 4) && near(s.at(phase, 3500, 0), 7));
    s.turn(phase, 1500); phase.pump.pressureBar = 1;        // under the point reached: straight back down
    CHECK(near(s.at(phase, 1500, 0), 3) && near(s.at(phase, 2000, 0), 2) && near(s.at(phase, 9000, 0), 1)); }

  // a constant flow has no setpoint of its own: the flow the pump measured (0 while it measures)
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_CONSTANT_FLOW, 9, 3, PROFILE_TRANSITION_LINEAR, 4, 0);
    PhaseSetpoint s; s.begin(phase, 5, 5);
    CHECK(near(s.at(phase, 1000, 0), 0) && near(s.at(phase, 1000, 1.7f), 1.7f)); }

  // the command: the mode of the pump, its setpoint now, the limits of the profile, the time in the phase
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_PRESSURE, 9, 3, PROFILE_TRANSITION_LINEAR, 4, 0);
    PhaseSetpoint s; s.begin(phase, 0, 1);
    const PumpCommand c = s.command(phase, 2000, 0);
    CHECK(c.mode == PUMP_HOLD_PRESSURE && near(c.setpoint, 5) && near(c.pressureLimit, 9) && near(c.flowLimit, 3) && c.phaseMs == 2000); }
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_FLOW, 9, 3, PROFILE_TRANSITION_INSTANT, 0, 0);
    PhaseSetpoint s; s.begin(phase, 0, 0);
    CHECK(s.command(phase, 10, 0).mode == PUMP_HOLD_FLOW && near(s.command(phase, 10, 0).setpoint, 3)); }
  { ProfilePhase phase = phaseOf(PROFILE_PUMP_CONSTANT_FLOW, 9, 3, PROFILE_TRANSITION_INSTANT, 0, 0);
    PhaseSetpoint s; s.begin(phase, 0, 0);
    CHECK(s.command(phase, 10, 2).mode == PUMP_HOLD_CONSTANT_FLOW && near(s.command(phase, 10, 2).setpoint, 2)); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
