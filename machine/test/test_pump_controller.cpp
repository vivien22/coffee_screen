// PumpController: the order of the relays, the lock after an overpressure, the grid of the steps of the regulation, the limits (the lower
// of the two levels) and the constant flow with a pause. The pressure and the water are given by the test.

#include <cstdio>
#include <string>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/core/pump/PumpController.h"
#include "TestSupport.h"

static const uint8_t PUMP = 4;
static const uint8_t VALVE = 16;

// The writes to the relays, in order: P / p = pump on / off, V / v = valve open / closed
static std::string writes;
static void record(uint8_t pin, uint8_t level) {
  writes += pin == PUMP ? (level ? 'P' : 'p') : (level ? 'V' : 'v');
}

static PumpCommand command(PumpMode mode, float setpoint, float pressureLimit = 0.0f, float flowLimit = 0.0f, uint32_t phaseMs = 0) {
  PumpCommand c = { mode, setpoint, pressureLimit, flowLimit, phaseMs };
  return c;
}

static PumpMeasures measures(float bar, bool valid = true, float inMl = 0.0f, float netMl = 0.0f) {
  PumpMeasures m = { bar, 0.0f, valid, inMl, netMl };
  return m;
}

int main() {
  stubDigitalHook = record;

  // ---- the order: valve then pump at the start, pump then valve at the stop; a pause leaves the valve
  {
    PumpController p(PUMP, VALVE);
    p.begin();
    CHECK(p.level() == 0 && pins[PUMP] == 0 && pins[VALVE] == 0);
    writes = ""; p.run(true, 60);  CHECK(writes == "VP" && p.level() == 60);
    writes = ""; p.stopPump();     CHECK(writes == "p" && p.level() == 0 && pins[VALVE] == 1);
    p.run(true, 100);
    writes = ""; p.run(true, 0);   CHECK(writes == "pV" && p.level() == 0);
    p.run(true, 100);
    writes = ""; p.off();          CHECK(writes == "pv");
    writes = ""; p.run(false, 100); CHECK(writes == "vP");   // the last step of the cooldown: out through the OPV
    p.off();
    writes = ""; p.beginRegulation(true, command(PUMP_HOLD_PRESSURE, 9.0f), measures(0.0f), 0); CHECK(writes == "VP");
  }

  // ---- the lock: everything off, and nothing starts the pump any more
  {
    PumpController p(PUMP, VALVE);
    p.begin();
    p.run(true, 100);
    CHECK(!p.locked());
    writes = ""; p.lock(); CHECK(writes == "pv" && p.locked() && p.level() == 0);
    writes = "";
    p.run(true, 100);
    CHECK(p.level() == 0 && pins[PUMP] == 0);
    p.beginRegulation(true, command(PUMP_HOLD_FLOW, 5.0f), measures(0.0f), 0);
    p.step(command(PUMP_HOLD_PRESSURE, 9.0f), measures(0.0f, false), 1000);
    CHECK(p.level() == 0 && pins[PUMP] == 0 && writes.find('P') == std::string::npos);
    p.off(); p.begin();
    CHECK(p.locked());
  }

  // ---- the grid: a late step does not shift the next one; late by a period or more, the grid starts again from now
  {
    const uint32_t T = PRESSURE_CONTROL_PERIOD_MS;
    const PumpCommand c = command(PUMP_HOLD_PRESSURE, 6.0f);
    const PumpMeasures m = measures(6.0f);
    PumpController p(PUMP, VALVE);
    p.begin();
    const uint32_t t0 = 0xFFFFFFF0UL;   // millis() wraps on the way
    p.beginRegulation(true, c, m, t0);
    CHECK(!p.stepDue(t0 + T - 1) && p.stepDue(t0 + T));
    p.step(c, m, t0 + T + 20);                              // 20 ms late
    CHECK(!p.stepDue(t0 + 2 * T - 1) && p.stepDue(t0 + 2 * T));
    const uint32_t late = t0 + 4 * T + 7;                   // more than two periods late: one step, no burst
    p.step(c, m, late);
    CHECK(!p.stepDue(late) && !p.stepDue(late + T - 1) && p.stepDue(late + T));
    CHECK(p.lastPressureSetpoint() == 6.0f && p.lastFlowSetpoint() == 0.0f);   // (only the setpoint that was regulated)
  }

  // ---- the setpoints are kept by the steps that ran only
  {
    PumpController p(PUMP, VALVE);
    p.begin();
    p.beginRegulation(true, command(PUMP_HOLD_PRESSURE, 4.0f), measures(0.0f), 0);
    CHECK(p.lastPressureSetpoint() == 0.0f);
    p.step(command(PUMP_HOLD_PRESSURE, 5.0f), measures(0.0f), 50);
    p.newPhase();
    p.beginRegulation(true, command(PUMP_HOLD_FLOW, 2.0f), measures(0.0f), 100);
    CHECK(p.lastPressureSetpoint() == 5.0f && p.lastFlowSetpoint() == 0.0f);
    p.step(command(PUMP_HOLD_FLOW, 2.0f), measures(0.0f), 150);
    CHECK(p.lastFlowSetpoint() == 2.0f);
  }

  // ---- the level goes on between two phases; without a valid pressure: full pump, and no pressure limit
  {
    PumpController p(PUMP, VALVE);
    p.begin();
    p.run(true, 70);
    p.beginRegulation(true, command(PUMP_HOLD_PRESSURE, 9.0f), measures(9.0f), 0);
    CHECK(p.level() >= 69 && p.level() <= 71);
    p.run(true, 70);
    p.beginRegulation(true, command(PUMP_HOLD_FLOW, 3.0f), measures(9.0f), 0);
    CHECK(p.level() == 70);
    p.beginRegulation(true, command(PUMP_HOLD_PRESSURE, 9.0f), measures(0.0f, false), 0);
    CHECK(p.level() == PUMP_LEVEL_FULL);
    p.off();
    p.beginRegulation(true, command(PUMP_HOLD_FLOW, 3.0f, 6.0f), measures(11.0f, false), 0);
    p.step(command(PUMP_HOLD_FLOW, 3.0f, 6.0f), measures(11.0f, false), 300);
    CHECK(p.level() == FLOW_LIMIT_START_LEVEL);
  }

  // ---- the lower of the two levels: far over the pressure limit the pressure wins, under it the flow
  {
    const PumpCommand c = command(PUMP_HOLD_FLOW, 3.0f, 6.0f);
    PumpController p(PUMP, VALVE);
    p.begin();
    p.beginRegulation(true, c, measures(1.0f), 0);
    for (uint32_t now = 50; now <= 500; now += 50) p.step(c, measures(1.0f), now);
    CHECK(p.level() == FLOW_LIMIT_START_LEVEL);
    // A level is held PUMP_LEVEL_HOLD_MS, except 0, which is given at once
    PumpController q(PUMP, VALVE);
    q.begin();
    const PumpCommand limited = command(PUMP_HOLD_PRESSURE, 9.0f, 0.0f, 2.0f);
    q.run(true, 100);
    q.beginRegulation(true, limited, measures(0.0f), 0);    // the pressure asks for the full pump
    uint32_t in = 0;
    uint32_t changes = 0, changedAt = 0;
    for (uint32_t now = 50; now <= 8000; now += 50) {       // 5 ml/s go in, 2 are allowed: the flow limit lowers the level
      const uint8_t before = q.level();
      in = now * 5 / 1000;
      q.step(limited, measures(0.0f, true, (float)in), now);
      if (q.level() != before) {
        CHECK(now - changedAt >= PUMP_LEVEL_HOLD_MS);
        changedAt = now;
        changes++;
      }
    }
    CHECK(changes >= 2 && q.level() == FLOW_LIMIT_MIN_LEVEL);
    p.step(c, measures(40.0f), 550);                        // (an absurd pressure: a drive of 0)
    CHECK(p.level() == 0 && pins[PUMP] == 0);
    p.beginRegulation(true, c, measures(1.0f), 600);
    CHECK(p.level() > 0);
    p.step(c, measures(40.0f), 650);                        // 50 ms after the last level: the stop does not wait
    CHECK(p.level() == 0 && pins[PUMP] == 0);
  }

  // ---- the constant flow: full pump, the measure, then held; a late pause keeps it, a new phase measures again
  {
    const PumpMode mode = PUMP_HOLD_CONSTANT_FLOW;
    PumpController p(PUMP, VALVE);
    p.begin();
    p.newPhase();
    p.beginRegulation(true, command(mode, 0.0f), measures(0.0f), 0);
    uint32_t now = 0;
    const uint32_t end = CONSTANT_FLOW_SETTLE_MS + CONSTANT_FLOW_MEASURE_MS;
    while (now + 50 < end) {
      now += 50;
      p.step(command(mode, 0.0f, 0.0f, 0.0f, now), measures(0.0f, true, 0.0f, now * 0.002f), now);
      CHECK(p.constantFlow() == 0.0f && p.level() == PUMP_LEVEL_FULL);
    }
    now += 50;
    p.step(command(mode, 0.0f, 0.0f, 0.0f, now), measures(0.0f, true, 0.0f, now * 0.002f), now);
    CHECK(fabsf(p.constantFlow() - 2.0f) < 0.01f && p.level() == CONSTANT_FLOW_START_LEVEL);
    CHECK(p.lastFlowSetpoint() == p.constantFlow());

    p.stopPump();                                            // a pause well after the measure: the flow is not measured again
    const uint32_t later = now + NO_FLOW_TIMEOUT_MS + 50;
    p.beginRegulation(true, command(mode, 0.0f, 0.0f, 0.0f, later), measures(0.0f, true, 0.0f, 10.0f), later);
    CHECK(fabsf(p.constantFlow() - 2.0f) < 0.01f && p.level() == FLOW_LIMIT_START_LEVEL);

    p.stopPump();                                            // a pause NO_FLOW_TIMEOUT_MS or less after it: measured without water
    const uint32_t soon = now + NO_FLOW_TIMEOUT_MS;
    p.beginRegulation(true, command(mode, 0.0f, 0.0f, 0.0f, soon), measures(0.0f, true, 0.0f, 10.0f), soon);
    CHECK(p.constantFlow() == 0.0f && p.level() == PUMP_LEVEL_FULL);

    p.newPhase();
    p.beginRegulation(true, command(mode, 0.0f), measures(0.0f), now + 6000);
    CHECK(p.constantFlow() == 0.0f && p.level() == PUMP_LEVEL_FULL);
  }

  // ---- the measured flow: capped by the flow limit, never under the lowest limit of the menu
  for (int slow = 0; slow < 2; slow++) {
    const float rate = slow ? 0.0001f : 0.004f;   // ml/ms
    PumpController p(PUMP, VALVE);
    p.begin();
    p.beginRegulation(true, command(PUMP_HOLD_CONSTANT_FLOW, 0.0f, 0.0f, 1.5f), measures(0.0f), 0);
    for (uint32_t now = 50; now <= 6000; now += 50) {
      p.step(command(PUMP_HOLD_CONSTANT_FLOW, 0.0f, 0.0f, 1.5f, now), measures(0.0f, true, 0.0f, now * rate), now);
    }
    CHECK(fabsf(p.constantFlow() - (slow ? FLOW_LIMIT_MIN_TENTHS / 10.0f : 1.5f)) < 0.001f);
  }

  printf(fails ? "%d FAILURES\n" : "ALL OK (pump controller)\n", fails);
  return fails != 0;
}
