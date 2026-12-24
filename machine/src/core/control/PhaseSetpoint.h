/*
  PhaseSetpoint: what a phase with a regulated pump (FLOW, PRESSURE, CONSTANT_FLOW or HELD_FLOW in its profile) asks of the pump now: its
  setpoint, with the transition of the phase, and the command given to pump/PumpController.h, which does it.

  The transition goes from a start value to the setpoint of the phase in transitionSeconds. The start is taken when the phase
  begins: the measure for an adaptive transition, else the last setpoint of the pump (GaggiMate: the same rule). After a pause the
  start is KEPT (begin() is not called again), as the time of the phase goes on where it stopped: taken again, from the last setpoint
  (already on the way) the setpoint would jump ahead, and from the measure (fallen during the pause) it would jump back.

  Pure logic (no Arduino): the phase, its time and the measures are given by the sequencer (test/test_phase_setpoint.cpp).
*/

#pragma once
#include <stdint.h>
#include "../../common/model/ShotProfile.h"
#include "../pump/PumpController.h"   // PumpCommand

class PhaseSetpoint {
  public:
    // The pump of this phase is regulated (not a plain level of the dimmer)
    static bool regulated(const ProfilePhase &phase) { return phase.pump.mode != PROFILE_PUMP_LEVEL; }
    static bool holdsPressure(const ProfilePhase &phase) { return phase.pump.mode == PROFILE_PUMP_PRESSURE; }

    // A regulated phase begins (not after a pause). measured: the pressure (bar, 0 if it cannot be trusted) or the flow In - Out
    // (ml/s) now; last: the last setpoint the pump had, of the same kind.
    void begin(const ProfilePhase &phase, float measured, float last) {
      start_ = phase.adaptive ? measured : last;
    }

    // The setpoint phaseMs after the start of the phase (its pauses not counted): bar for a PRESSURE pump, ml/s for a FLOW pump;
    // for a CONSTANT_FLOW or a HELD_FLOW pump the flow it measured (constantFlow, 0 while it is measured): no transition
    float at(const ProfilePhase &phase, uint32_t phaseMs, float constantFlow) const {
      if (phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW || phase.pump.mode == PROFILE_PUMP_HELD_FLOW) {
        return constantFlow;
      }
      const float target = holdsPressure(phase) ? phase.pump.pressureBar : phase.pump.flowMlPerS;
      if (phase.transitionSeconds <= 0.0f) {
        return target;
      }
      const float fraction = phaseMs / (phase.transitionSeconds * 1000.0f);
      return start_ + (target - start_) * transitionProgress(phase.transition, fraction);
    }

    // What the pump must do now
    PumpCommand command(const ProfilePhase &phase, uint32_t phaseMs, float constantFlow) const {
      PumpCommand command;
      command.mode = modeOf(phase);
      command.setpoint = at(phase, phaseMs, constantFlow);
      command.pressureLimit = phase.pump.pressureBar;
      command.flowLimit = phase.pump.flowMlPerS;
      command.phaseMs = phaseMs;
      return command;
    }

  private:
    static PumpMode modeOf(const ProfilePhase &phase) {
      switch (phase.pump.mode) {
        case PROFILE_PUMP_PRESSURE:  return PUMP_HOLD_PRESSURE;
        case PROFILE_PUMP_FLOW:      return PUMP_HOLD_FLOW;
        case PROFILE_PUMP_HELD_FLOW: return PUMP_HOLD_MEASURED_FLOW;
        default:                     return PUMP_HOLD_CONSTANT_FLOW;
      }
    }

    float start_ = 0.0f;   // where the transition of the phase starts
};
