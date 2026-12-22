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
