/*
  PhaseSetpoint: what a phase with a regulated pump (FLOW, PRESSURE, CONSTANT_FLOW or HELD_FLOW in its profile) asks of the pump now: its
  setpoint, with the transition of the phase, and the command given to pump/PumpController.h, which does it.

  The transition goes from a start value to the setpoint of the phase. What makes it move is the time of the phase, or the water: what
  arrived in the cup or what was pumped since the start of the phase (ProfileRamp; GaggiMate has the same three). The start is taken when the phase
  begins: the measure for an adaptive transition, else the last setpoint of the pump (GaggiMate: the same rule). After a pause the
  start is KEPT (begin() is not called again), as the time of the phase goes on where it stopped: taken again, from the last setpoint
  (already on the way) the setpoint would jump ahead, and from the measure (fallen during the pause) it would jump back.

  A ramp that follows the water never goes back within a phase: a cup lifted from the scale or an estimate that is corrected leaves the
  setpoint where it is, until the water has passed that point again.

  The target of a PRESSURE pump may be changed by the user during the phase (turn()): from there the setpoint leaves the transition of the phase,
  or the pressure it held, and goes from where it IS to the new target at a constant speed. Never a jump, whether the ramp of the phase
  was over or not; another turn on the way starts again from the point reached. The time is the one of the phase, so a pause stops it too.

  Pure logic (no Arduino): the phase, its time and the measures are given by the sequencer (test/test_phase_setpoint.cpp).
*/

#pragma once
#include <math.h>   // fabsf
#include <stdint.h>
#include "../../common/model/ShotProfile.h"
#include "../pump/PumpController.h"   // PumpCommand

class PhaseSetpoint {
  public:
    // The pump of this phase is regulated (not a plain level of the dimmer)
    static bool regulated(const ProfilePhase &phase) { return phase.pump.mode != PROFILE_PUMP_LEVEL; }
    static bool holdsPressure(const ProfilePhase &phase) { return phase.pump.mode == PROFILE_PUMP_PRESSURE; }

    // A regulated phase begins (not after a pause). measured: the pressure (bar, 0 if it cannot be trusted) or the flow In - Out
    // (ml/s) now; last: the last setpoint the pump had, of the same kind. water: what a ramp over the water follows, now (see follow()).
    void begin(const ProfilePhase &phase, float measured, float last, float water = 0.0f) {
      start_ = phase.adaptive ? measured : last;
      waterAtStart_ = water;
      waterPart_ = 0.0f;
      turned_ = false;
    }

    // The target of this phase (a PRESSURE pump) is about to be changed, phaseMs after its start: call it BEFORE the change
    void turn(const ProfilePhase &phase, uint32_t phaseMs) {
      start_ = at(phase, phaseMs, 0.0f);
      turnedAtMs_ = phaseMs;
      turned_ = true;
    }

    // The ramp of this phase follows the water, over its own length or, without one, up to the target of the phase of the same kind.
    // With neither, nothing says how much water it lasts: it follows the time (as GaggiMate does).
    static bool followsWater(const ProfilePhase &phase) {
      return phase.rampOver != PROFILE_RAMP_TIME && (phase.transitionSeconds > 0.0f || rampTarget(phase));
    }

    // Such a ramp moves: water is the cup (g or ml) for a PROFILE_RAMP_CUP, the water pumped (ml) for a PROFILE_RAMP_PUMPED. The
    // target of the cup is read on every call: it is the volume of the menu (ExtractionController::targetVolumeReached()).
    void follow(const ProfilePhase &phase, float water) {
      const float length = phase.transitionSeconds > 0.0f ? phase.transitionSeconds : rampTarget(phase)->value - waterAtStart_;
      const float part = length > 0.0f ? (water - waterAtStart_) / length : 1.0f;   // (a target already reached: nothing left to climb)
      if (part > waterPart_) {
        waterPart_ = part;
      }
    }

    // The setpoint phaseMs after the start of the phase (its pauses not counted): bar for a PRESSURE pump, ml/s for a FLOW pump;
    // for a CONSTANT_FLOW or a HELD_FLOW pump the flow it measured (constantFlow, 0 while it is measured): no transition
    float at(const ProfilePhase &phase, uint32_t phaseMs, float constantFlow) const {
      if (phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW || phase.pump.mode == PROFILE_PUMP_HELD_FLOW) {
        return constantFlow;
      }
      const float target = holdsPressure(phase) ? phase.pump.pressureBar : phase.pump.flowMlPerS;
      if (turned_) {
        return glide(target, phaseMs);
      }
      if (phase.transition == PROFILE_TRANSITION_INSTANT) {
        return target;
      }
      const float fraction = followsWater(phase) ? waterPart_ : partOfTime(phase, phaseMs);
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
    // From the setpoint of the last turn to the target, PRESSURE_TURN_BAR_PER_S. The time may be the one of a pass that began
    // before the turn: signed.
    float glide(float target, uint32_t phaseMs) const {
      const int32_t elapsedMs = (int32_t)(phaseMs - turnedAtMs_);
      const float way = elapsedMs > 0 ? elapsedMs * PRESSURE_TURN_BAR_PER_S / 1000.0f : 0.0f;
      if (fabsf(target - start_) <= way) {
        return target;
      }
      return target > start_ ? start_ + way : start_ - way;
    }

    // The target of the phase that ends a ramp over the water without a length of its own, or 0
    static const ProfileTarget *rampTarget(const ProfilePhase &phase) {
      return phase.find(phase.rampOver == PROFILE_RAMP_CUP ? PROFILE_TARGET_VOLUMETRIC : PROFILE_TARGET_PUMPED);
    }

    // The part of a ramp that follows the time. Without a length in seconds it lasts as long as the phase may (as GaggiMate does); in a
    // phase without a duration either, the setpoint is reached at once. A length in ml or g is never read as seconds: followsWater()
    static float partOfTime(const ProfilePhase &phase, uint32_t phaseMs) {
      const float seconds = phase.transitionSeconds > 0.0f ? phase.transitionSeconds : (float)phase.durationSeconds;
      return seconds > 0.0f ? phaseMs / (seconds * 1000.0f) : 1.0f;
    }

    static PumpMode modeOf(const ProfilePhase &phase) {
      switch (phase.pump.mode) {
        case PROFILE_PUMP_PRESSURE:  return PUMP_HOLD_PRESSURE;
        case PROFILE_PUMP_FLOW:      return PUMP_HOLD_FLOW;
        case PROFILE_PUMP_HELD_FLOW: return PUMP_HOLD_MEASURED_FLOW;
        default:                     return PUMP_HOLD_CONSTANT_FLOW;
      }
    }

    float start_ = 0.0f;          // where the transition of the phase starts, or the setpoint at the last turn
    bool turned_ = false;         // the user changed the target of this phase...
    uint32_t turnedAtMs_ = 0;     // ...last at this time of the phase
    float waterAtStart_ = 0.0f;   // the water its ramp follows, when the phase began
    float waterPart_ = 0.0f;      // how far that ramp is (over 1: done); never goes back within the phase
};
