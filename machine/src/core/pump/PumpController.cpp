// PumpController.cpp: see PumpController.h

#include "PumpController.h"
#include "../../common/config/Config.h"

void PumpController::begin() {
  pump_.begin();
  valve_.begin();
  off();
}

// ------------------------------------------------------------
// The outputs

// The relays are active high. The pump SSR is after the dimmer: it is on whenever the pump runs, at any level; the level itself is
// sent to the dimmer by the machine (level()).
void PumpController::setPump(uint8_t level) {
  level_ = locked_ ? 0 : level;
  pump_.set(level_ > 0);
}

void PumpController::setValve(bool open) {
  valve_.set(open);
}

void PumpController::run(bool valveOpen, uint8_t level) {
  if (level > 0 && !locked_) {
    setValve(valveOpen);
    setPump(level);
  } else {
    setPump(0);
    setValve(valveOpen);
  }
}

// Pump first, valve second: the pressure is released to the drip tray once the pump is stopped. Closing the valve before the pump
// would dead-head it.
void PumpController::off() {
  setPump(0);
  setValve(false);
}

void PumpController::lock() {
  off();
  locked_ = true;
}

// ------------------------------------------------------------
// The regulation

void PumpController::newExtraction() {
  lastPressureSetpoint_ = 0.0f;
  lastFlowSetpoint_ = 0.0f;
  hold_ = HoldMeasure();
}

void PumpController::newPhase() {
  constantFlowMlPerS_ = 0.0f;
  constantFlowStartMl_ = -1.0f;
  previousHold_ = hold_;
  hold_ = HoldMeasure();
}

// The flow of PUMP_HOLD_MEASURED_FLOW ("flow": -1 of a profile, decided by the user 2026-12-24). The phase before held its pressure: the
// flow through the puck at its end, whatever it is (no upper limit), but never a flow so low that the extraction would not end. Else
// that flow is only what the pump could give: a fixed flow of the pump (In), as a FLOW pump. This covers the pucks that let everything through.
void PumpController::takeMeasuredFlow() {
  const float measured = previousHold_.flowMlPerS();
  const float held = measured > HELD_FLOW_MIN_ML_PER_S ? measured : HELD_FLOW_MIN_ML_PER_S;
  constantFlowMlPerS_ = previousHold_.held() ? held : HELD_FLOW_DEFAULT_ML_PER_S;
  measuredFlowCount_++;
}

// The level of the pump goes on as it is: no jump between two phases.
void PumpController::beginRegulation(bool valveOpen, const PumpCommand &command, const PumpMeasures &measures, uint32_t now) {
  setValve(valveOpen);

  const bool pressureMode = command.mode == PUMP_HOLD_PRESSURE;
  const uint8_t levelNow = level_;   // the pump of the previous phase (0 at the start of the extraction)
  const float startLevel = levelNow > 0 ? (float)levelNow : -1.0f;
  const float flowStart = command.mode == PUMP_HOLD_FLOW ? command.setpoint : command.flowLimit;
  const uint32_t volumeAt = now - measures.volumeAgeMs;   // the time of the volumes: see step()
  flowLimit_.begin(flowStart > 0.0f ? flowStart : 1.0f, volumeAt, measures.inMl, startLevel);

  if (command.mode == PUMP_HOLD_MEASURED_FLOW) {
    if (constantFlowMlPerS_ == 0.0f) {
      takeMeasuredFlow();   // a new phase; after a pause the flow it had is held again
    }
    // From the level the pump has, but not over the one from which it changes the flow: from 100 % the flow would climb first
    const bool tooHigh = previousHold_.held() && startLevel > HELD_FLOW_START_LEVEL;
    flowLimit_.begin(constantFlowMlPerS_, volumeAt, measuredFlowWaterMl(measures), tooHigh ? (float)HELD_FLOW_START_LEVEL : startLevel);
    // Not after a pause (the pump was off): the pressure climbs back from about 0 and would push the level up
    followsPressure_ = previousHold_.held() && levelNow > 0;
    lastBar_ = measures.pressureBar;
    lastBarValid_ = measures.pressureValid;
  }

  // The pressure: a pump that holds a pressure goes on from the level it has (or, when it was off, from the feedforward of its setpoint).
  // A pressure limit is a ceiling that starts at the level the pump has (open when it was off): under the limit it opens at once (the
  // error is large), at the limit it holds the pressure without a jump.
  if (levelNow > 0) {
    pressureControl_.begin(driveOfPumpLevel(levelNow));
  } else {
    pressureControl_.begin(pressureMode ? PRESSURE_FF_PERCENT_PER_BAR * command.setpoint : 100.0f);
  }
  controlAt_ = now;   // the grid of the steps starts here
  lastControlAt_ = now;
  levelSentAt_ = now;

  if (command.mode == PUMP_HOLD_CONSTANT_FLOW) {
    // After a pause the water stopped NO_FLOW_TIMEOUT_MS or less before: a flow measured since then is too low, and is measured
    // again, as is one not measured yet (the pause is not in the time of the phase, but it would be in the time of the measure)
    if (constantFlowMlPerS_ > 0.0f && (uint32_t)(command.phaseMs - constantFlowMeasuredAtMs_) <= NO_FLOW_TIMEOUT_MS) {
      constantFlowMlPerS_ = 0.0f;
    }
    if (constantFlowMlPerS_ == 0.0f) {
      constantFlowStartMl_ = -1.0f;
      constantFlowSettleFromMs_ = command.phaseMs;
    }
    if (constantFlowMlPerS_ > 0.0f) {
      // After a pause: the flow measured well before it is held again, from the level of the limit (the pump was off)
      flowLimit_.begin(constantFlowMlPerS_, volumeAt, measures.netMl, startLevel);
      setPump(flowLimit_.level());
    } else {
      setPump(PUMP_LEVEL_FULL);   // the flow the pump gives at full power is measured first (stepConstantFlow())
    }
  } else if (!pressureMode) {
    setPump(flowLimit_.level());
  } else {
    setPump(measures.pressureValid ? pumpLevelOfDrive(pressureControl_.drive()) : PUMP_LEVEL_FULL);
  }
}

bool PumpController::stepDue(uint32_t now) const {
  return (uint32_t)(now - controlAt_) >= PRESSURE_CONTROL_PERIOD_MS;
}

// The steps are on a fixed grid, one every PRESSURE_CONTROL_PERIOD_MS from the start of the regulation (asked by the user 2026-12-09):
// the next one is due one period after this one was DUE, not after the pass that ran it, so a long pass of the loop delays one step
// and never shifts the ones after it. A step late by a whole period or more (a pass longer than the period) is not caught up with a
// burst of steps: the grid starts again from now. The controllers get the real time since the last step (dt).
void PumpController::step(const PumpCommand &command, const PumpMeasures &measures, uint32_t now) {
  controlAt_ += PRESSURE_CONTROL_PERIOD_MS;   // this step was due then
  if (stepDue(now)) {
    controlAt_ = now;   // a period or more behind: back on a grid from now
  }
  const float dt = (uint32_t)(now - lastControlAt_) / 1000.0f;
  lastControlAt_ = now;

  // A flow is measured between two counts of the flow sensor (every FLOW_UPDATE_MS), so its clock is the time of the volumes, not the
  // time of this step: a window of the flow limit then always holds a whole number of counts. With the time of the step it held 3, 4
  // or 5 of them, and the flow read was up to 25 % off for a window.
  const uint32_t volumeAt = now - measures.volumeAgeMs;
  uint8_t level;
  if (command.mode != PUMP_HOLD_PRESSURE) {
    // The lower of the level that holds the pressure limit and the one that holds the flow. While the first is the lower, the second does not
    // climb behind it: when the puck opens, the flow would stay over the one asked for a long time.
    const uint8_t pressureLevel = levelOfPressureLimit(command, measures, dt);
    const uint8_t flowLevel = stepFlow(command, measures, volumeAt, pressureLevel >= flowLimit_.level());
    level = flowLevel < pressureLevel ? flowLevel : pressureLevel;
  } else {
    lastPressureSetpoint_ = command.setpoint;
    hold_.step(command.setpoint, measures.pressureValid ? measures.pressureBar : 0.0f, measures.netMlPerS, dt);
    if (!measures.pressureValid) {
      level = PUMP_LEVEL_FULL;   // no transducer: full power, the OPV limits the pressure
    } else {
      level = pumpLevelOfDrive(pressureControl_.step(command.setpoint, measures.pressureBar, measures.pressureRate, dt));
    }
    // The flow limit: the lower of the two levels
    if (command.flowLimit > 0.0f) {
      const uint8_t flowLevel = flowLimit_.tick(volumeAt, measures.inMl);
      level = flowLevel < level ? flowLevel : level;
    }
  }
  // A new level at most every PUMP_LEVEL_HOLD_MS (the dimmer reads each write back: a level that changes on every write is never
  // confirmed), at once to stop the pump
  if (level != level_ && ((uint32_t)(now - levelSentAt_) >= PUMP_LEVEL_HOLD_MS || level == 0)) {
    levelSentAt_ = now;
    setPump(level);
  }
}

// The pressure controller is here a ceiling that climbs to 100 % under the limit.
uint8_t PumpController::levelOfPressureLimit(const PumpCommand &command, const PumpMeasures &measures, float dtSeconds) {
  if (command.pressureLimit <= 0.0f || !measures.pressureValid) {
    return PUMP_LEVEL_FULL;
  }
  return pumpLevelOfDrive(pressureControl_.step(command.pressureLimit, measures.pressureBar, measures.pressureRate, dtSeconds));
}

uint8_t PumpController::stepFlow(const PumpCommand &command, const PumpMeasures &measures, uint32_t volumeAt, bool mayClimb) {
  if (command.mode == PUMP_HOLD_CONSTANT_FLOW) {
    return stepConstantFlow(command, measures.netMl, volumeAt, mayClimb);
  }
  if (command.mode == PUMP_HOLD_MEASURED_FLOW) {
    lastFlowSetpoint_ = constantFlowMlPerS_;
    if (followsPressure_) {
      // By the change since the last step; none from or to a pressure that cannot be trusted
      if (measures.pressureValid && lastBarValid_) {
        flowLimit_.shift(HELD_FLOW_PERCENT_PER_BAR * (measures.pressureBar - lastBar_), mayClimb);
      }
      lastBar_ = measures.pressureBar;
      lastBarValid_ = measures.pressureValid;
    }
    return flowLimit_.tick(volumeAt, measuredFlowWaterMl(measures), mayClimb);
  }
  lastFlowSetpoint_ = command.setpoint;
  flowLimit_.setLimit(command.setpoint);
  return flowLimit_.tick(volumeAt, measures.inMl, mayClimb);
}

// A constant flow (the "Constant Flow" profile, asked by the user 2026-12-08). The flow through the puck is In - Out: the water that
// goes back through the OPV does not go through the coffee. The pump runs at full power while the puck settles (CONSTANT_FLOW_SETTLE_MS),
// then In - Out is averaged over CONSTANT_FLOW_MEASURE_MS: that is the flow the pump can push through this puck. The pump then goes
// straight to CONSTANT_FLOW_START_LEVEL (above it the level hardly changes the flow) and the measured flow is a
// ceiling held by FlowLimit on In - Out: when the puck erodes and resists less, the flow would rise and the level of the pump is lowered
// (the pressure drops, the OPV closes first); under it the level climbs back up to 100 %.
uint8_t PumpController::stepConstantFlow(const PumpCommand &command, float netMl, uint32_t volumeAt, bool mayClimb) {
  if (constantFlowMlPerS_ > 0.0f) {
    return flowLimit_.tick(volumeAt, netMl, mayClimb);
  }

  if ((uint32_t)(command.phaseMs - constantFlowSettleFromMs_) < CONSTANT_FLOW_SETTLE_MS) {
    return PUMP_LEVEL_FULL;
  }
  if (constantFlowStartMl_ < 0.0f) {
    constantFlowStartMl_ = netMl;
    constantFlowStartAt_ = volumeAt;
    return PUMP_LEVEL_FULL;
  }
  const uint32_t measured = (uint32_t)(volumeAt - constantFlowStartAt_);
  if (measured < CONSTANT_FLOW_MEASURE_MS) {
    return PUMP_LEVEL_FULL;
  }

  // The flow to hold: at least the lowest flow limit of the menu (under it the no-flow safety could stop a slow puck), at most the cap
  // of the phase (the LIMIT of the menu), if there is one
  float flow = (netMl - constantFlowStartMl_) * 1000.0f / (float)measured;
  const float lowest = FLOW_LIMIT_MIN_TENTHS / 10.0f;
  flow = flow < lowest ? lowest : flow;
  if (command.flowLimit > 0.0f && flow > command.flowLimit) {
    flow = command.flowLimit;
  }
  constantFlowMlPerS_ = flow;
  constantFlowMeasuredAtMs_ = command.phaseMs;
  lastFlowSetpoint_ = flow;   // a flow phase after it that is not adaptive starts from it
  flowLimit_.begin(flow, volumeAt, netMl, (float)CONSTANT_FLOW_START_LEVEL);
  return flowLimit_.tick(volumeAt, netMl);
}
