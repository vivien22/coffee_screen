/*
  PumpController: HOW the pump is driven, when ExtractionController decides WHAT it must do. It owns the outputs (the SSR of the pump, the
  relay of the 3-way valve: two drivers/DigitalOutput, which write the pins; the level for the dimmer), the lock after an overpressure, and the regulation of the pump (a flow, a pressure
  or a constant flow). It knows nothing of the profiles nor of the state of the extraction.

  The order of the relays: the valve opens BEFORE the pump starts and closes AFTER it stops, the pump never pushes against a valve that
  is about to move.

  The regulation: beginRegulation() at the start of a phase (the level goes on from the one the pump has), then on every pass
  `if (stepDue(now)) step(command, measures, now)`: the command and the measures are only needed when a step runs.
  Tested on the PC: test/test_pump_controller.cpp.
*/

#pragma once

#include <Arduino.h>
#include "FlowLimit.h"
#include "HoldMeasure.h"
#include "PressureControl.h"
#include "../../hw/drivers/DigitalOutput.h"

enum PumpMode : uint8_t {
  PUMP_HOLD_FLOW,            // the setpoint is a flow In (ml/s)
  PUMP_HOLD_PRESSURE,        // the setpoint is a pressure (bar)
  PUMP_HOLD_CONSTANT_FLOW,   // the flow In - Out measured at the start of the phase is held: no setpoint
  PUMP_HOLD_MEASURED_FLOW    // the flow In - Out at the end of the phase before is held, if that phase held its pressure: no setpoint
};

// What the phase in progress asks for
struct PumpCommand {
  PumpMode mode;
  float setpoint;        // ml/s or bar, now (its transition included)
  float pressureLimit;   // bar, 0 = none (not used by PUMP_HOLD_PRESSURE)
  float flowLimit;       // ml/s, 0 = none (not used by PUMP_HOLD_FLOW; PUMP_HOLD_CONSTANT_FLOW: the cap of the measured flow)
  uint32_t phaseMs;      // time in the phase, the pauses not counted
};

struct PumpMeasures {
  float pressureBar;     // filtered
  float pressureRate;    // bar/s
  bool pressureValid;    // false: a pressure is not regulated (full pump, the OPV limits it) and a pressure limit is not applied
  float inMl;            // water that entered the boiler
  float netMl;           // In - Out
  float netMlPerS;       // the flow In - Out now
  uint32_t volumeAgeMs;  // how old inMl and netMl are: the flow sensor counts them every FLOW_UPDATE_MS only
};

class PumpController {
  public:
    PumpController(uint8_t pumpPin, uint8_t valvePin) : pump_(pumpPin), valve_(valvePin) {}

    // The pins are set up, the pump and the valve are off
    void begin();

    // ----- The outputs -----
    // The pump at this level (%) with the valve open or closed. 0, or after lock(): the pump stops, then the valve is set.
    void run(bool valveOpen, uint8_t level);
    // The pump stops, the valve stays as it is
    void stopPump() {
      setPump(0);
      hold_.interrupt();
    }
    // The pump stops, then the valve closes
    void off();
    // off(), and the pump cannot start any more until the reboot (an overpressure)
    void lock();
    bool locked() const { return locked_; }
    // The level of the pump (%), for the dimmer; 0 = off (its SSR too)
    uint8_t level() const { return level_; }

    // ----- The regulation -----
    // A new phase: a constant flow will be measured again, and what the phase that ends has held is kept for this one. Not called after a pause: the flow measured well before it is then held again.
    void newPhase();
    // The regulation starts (a phase, or after a pause): the valve, then the pump, from the level it has
    void beginRegulation(bool valveOpen, const PumpCommand &command, const PumpMeasures &measures, uint32_t now);
    // A step of the regulation is due (every PRESSURE_CONTROL_PERIOD_MS)
    bool stepDue(uint32_t now) const;
    // Runs this step (only when stepDue())
    void step(const PumpCommand &command, const PumpMeasures &measures, uint32_t now);

    // A new extraction: the setpoints of the previous one are forgotten
    void newExtraction();
    // The flow held by PUMP_HOLD_CONSTANT_FLOW or PUMP_HOLD_MEASURED_FLOW (ml/s), 0 = not measured yet in this phase
    float constantFlow() const { return constantFlowMlPerS_; }

    // How many times PUMP_HOLD_MEASURED_FLOW took its flow, and what it was taken from (the console tells it once: MachineControl)
    uint8_t measuredFlowCount() const { return measuredFlowCount_; }
    const HoldMeasure &previousHold() const { return previousHold_; }
    // The last setpoints of the steps that ran, kept from one phase to the next: where a transition that is not adaptive starts
    float lastPressureSetpoint() const { return lastPressureSetpoint_; }   // bar
    float lastFlowSetpoint() const { return lastFlowSetpoint_; }           // ml/s

  private:
    friend struct PumpControllerTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    void setPump(uint8_t level);   // the SSR is on for any level above 0; never after lock()
    void setValve(bool open);
    // The level that holds the pressure limit of the command; full without a limit, or without a pressure that can be trusted
    uint8_t levelOfPressureLimit(const PumpCommand &command, const PumpMeasures &measures, float dtSeconds);
    // A step of a pump that holds a flow (every mode but PUMP_HOLD_PRESSURE): its level, the pressure limit apart. mayClimb: see FlowLimit.
    // volumeAt: the time of the volumes of the measures (see step())
    uint8_t stepFlow(const PumpCommand &command, const PumpMeasures &measures, uint32_t volumeAt, bool mayClimb);
    // PUMP_HOLD_MEASURED_FLOW: the flow it holds, from what the phase before held, and the water that is compared with it
    void takeMeasuredFlow();
    float measuredFlowWaterMl(const PumpMeasures &measures) const { return previousHold_.held() ? measures.netMl : measures.inMl; }
    // A step of PUMP_HOLD_CONSTANT_FLOW: full pump, the measure, then the ceiling. Returns the level of the pump.
    uint8_t stepConstantFlow(const PumpCommand &command, float netMl, uint32_t volumeAt, bool mayClimb);

    DigitalOutput pump_;                // the SSR of the pump, active high
    DigitalOutput valve_;               // the relay of the 3-way valve, active high
    uint8_t level_ = 0;                 // %
    bool locked_ = false;

    FlowLimit flowLimit_;
    PressureControl pressureControl_;
    HoldMeasure hold_;                  // the phase in progress, if it regulates a pressure
    HoldMeasure previousHold_;          // the phase before
    uint8_t measuredFlowCount_ = 0;
    bool followsPressure_ = false;      // the held flow also follows the pressure (HELD_FLOW_PERCENT_PER_BAR), see beginRegulation()
    float lastBar_ = 0.0f;              // the pressure of the last step, the reference of that
    bool lastBarValid_ = false;
    uint32_t controlAt_ = 0;            // when the last step was DUE: the steps are on a fixed grid (step())
    uint32_t lastControlAt_ = 0;        // when it really ran: the time step (dt) of the controllers
    uint32_t levelSentAt_ = 0;          // the last level given to the dimmer by the regulation
    float lastPressureSetpoint_ = 0.0f;
    float lastFlowSetpoint_ = 0.0f;
    float constantFlowMlPerS_ = 0.0f;   // see constantFlow()
    float constantFlowStartMl_ = -1.0f; // In - Out when the measure started (< 0: not started)
    uint32_t constantFlowStartAt_ = 0;
    uint32_t constantFlowSettleFromMs_ = 0;   // time of the phase at which the pump started: the puck settles from there
    uint32_t constantFlowMeasuredAtMs_ = 0;   // time of the phase at which the flow was measured
};
