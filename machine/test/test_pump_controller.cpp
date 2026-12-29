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

// The volumes of measures() were counted in the pass that gives them to the pump, unless a test sets their time
static const uint32_t COUNTED_NOW = 0xFFFFFFFFUL;
struct Pump : PumpController {
  using PumpController::PumpController;
  static PumpMeasures timed(PumpMeasures m, uint32_t now) { if (m.volumeAt == COUNTED_NOW) m.volumeAt = now; return m; }
  void beginRegulation(bool valveOpen, const PumpCommand &c, const PumpMeasures &m, uint32_t now) { PumpController::beginRegulation(valveOpen, c, timed(m, now), now); }
  void step(const PumpCommand &c, const PumpMeasures &m, uint32_t now) { PumpController::step(c, timed(m, now), now); }
};

static PumpMeasures measures(float bar, bool valid = true, float inMl = 0.0f, float netMl = 0.0f) {
  PumpMeasures m = { bar, 0.0f, valid, inMl, netMl, 0.0f, COUNTED_NOW };
  return m;
}

int main() {
  stubDigitalHook = record;

  // ---- the order: valve then pump at the start, pump then valve at the stop; a pause leaves the valve
  {
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
    p.begin();
    p.beginRegulation(true, c, measures(1.0f), 0);
    for (uint32_t now = 50; now <= 500; now += 50) p.step(c, measures(1.0f), now);
    CHECK(p.level() == FLOW_LIMIT_START_LEVEL);
    // A level is held PUMP_LEVEL_HOLD_MS, except 0, which is given at once
    Pump q(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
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
    Pump p(PUMP, VALVE);
    p.begin();
    p.beginRegulation(true, command(PUMP_HOLD_CONSTANT_FLOW, 0.0f, 0.0f, 1.5f), measures(0.0f), 0);
    for (uint32_t now = 50; now <= 6000; now += 50) {
      p.step(command(PUMP_HOLD_CONSTANT_FLOW, 0.0f, 0.0f, 1.5f, now), measures(0.0f, true, 0.0f, now * rate), now);
    }
    CHECK(fabsf(p.constantFlow() - (slow ? FLOW_LIMIT_MIN_TENTHS / 10.0f : 1.5f)) < 0.001f);
  }

  // ---- the flow held from the phase before ("flow": -1): what the measure gives, for a hold of 5 s at this pressure and these flows
  {
    struct { float bar; bool valid; float net; bool pause; float flow; bool ofPuck; const char *what; } CASES[] = {
      {9.0f, true, 1.3f, false, 1.3f, true, "the flow of the puck"},
      {8.6f, true, 1.3f, false, 1.3f, true, "just over the margin"},
      {8.4f, true, 1.3f, false, HELD_FLOW_DEFAULT_ML_PER_S, false, "the pressure not held"},
      {9.0f, true, 0.1f, false, HELD_FLOW_MIN_ML_PER_S, true, "a choked puck: the lowest flow"},
      {9.0f, true, 0.7f, false, HELD_FLOW_MIN_ML_PER_S, true, "a puck that has not opened yet: the lowest flow too"},
      {9.0f, true, 4.4f, false, 4.4f, true, "no upper limit when the pressure was held"},
      {9.0f, false, 1.3f, false, HELD_FLOW_DEFAULT_ML_PER_S, false, "a pressure that cannot be trusted"},
      {9.0f, true, 1.3f, true, HELD_FLOW_DEFAULT_ML_PER_S, false, "a pause during the hold"},
    };
    for (const auto &c : CASES) {
      const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f), last = command(PUMP_HOLD_MEASURED_FLOW, 0.0f, 9.0f);
      PumpMeasures m = measures(c.bar, c.valid);
      m.netMlPerS = c.net;
      Pump p(PUMP, VALVE);
      p.begin();
      p.newExtraction();
      p.newPhase();
      p.run(true, 100);
      p.beginRegulation(true, hold, m, 0);
      uint32_t now = 0;
      while (now < 5000) {
        now += 50;
        if (c.pause && now == 1000) {
          p.stopPump();
          p.beginRegulation(true, hold, m, now);   // (after a pause: no newPhase())
        }
        p.step(hold, m, now);
      }
      p.run(true, 100);   // the hold ends with the pump at full power
      const uint8_t told = p.measuredFlowCount();
      p.newPhase();
      p.beginRegulation(true, last, m, now);
      printf("%s: %.2f ml/s from %u %%\n", c.what, p.constantFlow(), p.level());
      CHECK(fabsf(p.constantFlow() - c.flow) < 0.01f && p.previousHold().held() == c.ofPuck);
      CHECK(p.level() == (c.ofPuck ? HELD_FLOW_START_LEVEL : PUMP_LEVEL_FULL));   // the default flow starts as a FLOW pump does
      CHECK(p.measuredFlowCount() == (uint8_t)(told + 1));

      // Which water is compared with it: 3 ml/s of the pump, of which `net` goes through the puck; three windows of the limit
      const uint8_t before = p.level();
      for (uint32_t ms = 50; ms <= 3000; ms += 50) {
        PumpMeasures w = measures(c.bar, true, ms * 0.003f, ms * c.flow / 1000.0f);   // In - Out just as asked
        p.step(last, w, now + ms);
      }
      if (c.ofPuck) CHECK(p.level() == before);                                     // nothing to correct, whatever In is
      else CHECK(p.level() < before);                                               // In (3) is over 2.2, although In - Out is not
      CHECK(p.lastFlowSetpoint() == p.constantFlow());

      // A pause in this phase keeps the flow; the next phase does not
      const float held = p.constantFlow();
      p.stopPump();
      p.beginRegulation(true, last, measures(0.0f), now + 60000);
      CHECK(p.constantFlow() == held && p.previousHold().held() == c.ofPuck && p.measuredFlowCount() == (uint8_t)(told + 1));
      p.newPhase();
      CHECK(p.constantFlow() == 0.0f && !p.previousHold().held());
    }

    // The pressure limit is the lower of the two: the level of the flow does not climb behind it, not even with the pump at 0, and the pump
    // is not over it when the limit lets go. Without a pressure there is no limit: it climbs. The same for the default flow, a FLOW pump
    for (bool ofPuck : {true, false}) {
      for (float bar : {9.3f, 14.0f, 0.0f}) {   // 0: a pressure that cannot be trusted
        Pump p(PUMP, VALVE);
        p.begin();
        p.newPhase();
        const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f), last = command(PUMP_HOLD_MEASURED_FLOW, 0.0f, 9.0f);
        PumpMeasures m = measures(ofPuck ? 9.0f : 7.0f);
        m.netMlPerS = 1.5f;
        p.beginRegulation(true, hold, m, 0);
        for (uint32_t now = 50; now <= 5000; now += 50) p.step(hold, m, now);
        p.run(true, 70);
        p.newPhase();
        p.beginRegulation(true, last, m, 5000);
        CHECK(p.previousHold().held() == ofPuck && p.level() == 70);
        uint32_t now = 5000;
        while (now < 9000) p.step(last, measures(bar, bar > 0.0f), now += 50);   // no water at all: far under the flow held
        if (bar == 14.0f) CHECK(p.level() == 0);
        const bool climbs = bar == 0.0f;
        while (now < 9900) p.step(last, measures(2.0f), now += 50);              // the limit lets go, before the next window of the flow
        printf("%s, %.1f bar: %u %% once free\n", ofPuck ? "held flow" : "default flow", bar, p.level());
        // The held flow of the puck also comes down with the pressure (HELD_FLOW_PERCENT_PER_BAR), here all at once: from 70 %, not from higher
        const float down = ofPuck ? fmaxf(70.0f - HELD_FLOW_PERCENT_PER_BAR * (bar - 2.0f), (float)FLOW_LIMIT_MIN_LEVEL) : 70.0f;
        const uint8_t freed = p.level();
        CHECK(climbs ? freed > 90 : fabsf(freed - down) <= (ofPuck ? 1.0f : 0.0f));   // 1: the rise of 0.3 bar before the limit held
        while (now < 13000) p.step(last, measures(2.0f), now += 50);
        CHECK(climbs ? p.level() > 85 : p.level() > freed + 15);                  // free again: it climbs
      }
    }

    // The end of the hold counts, not its beginning: the pressure that falls, the puck that opens
    Pump p(PUMP, VALVE);
    p.begin();
    p.newPhase();
    const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f);
    p.beginRegulation(true, hold, measures(9.0f), 0);
    for (uint32_t now = 50; now <= 10000; now += 50) {
      PumpMeasures m = measures(now < 5000 ? 9.0f : 7.0f);
      m.netMlPerS = now < 5000 ? 0.5f : 1.5f;
      p.step(hold, m, now);
    }
    p.newPhase();
    CHECK(fabsf(p.previousHold().flowMlPerS() - 1.5f) < 0.02f && !p.previousHold().held());
  }

  // ---- the held flow follows the pressure (HELD_FLOW_PERCENT_PER_BAR), with the pump running only; a lost pressure gives no jump
  {
    const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f), last = command(PUMP_HOLD_MEASURED_FLOW, 0.0f);
    PumpMeasures m = measures(9.0f);
    m.netMlPerS = 1.0f;
    Pump p(PUMP, VALVE);
    p.begin();
    p.newPhase();
    p.beginRegulation(true, hold, m, 0);
    for (uint32_t now = 50; now <= 5000; now += 50) p.step(hold, m, now);
    p.run(true, 70);
    p.newPhase();
    p.beginRegulation(true, last, m, 5000);
    uint32_t now = 5000;
    auto at = [&](float bar, bool valid) {   // half a second at this pressure, In - Out just as asked
      for (int i = 0; i < 10; i++) {
        now += 50;
        p.step(last, measures(bar, valid, 0.0f, (now - 5000) * p.constantFlow() / 1000.0f), now);
      }
      return (int)p.level();
    };
    CHECK(at(9.0f, true) == 70);
    CHECK(at(7.0f, true) == 64);    // 2 bar less, 6 % less
    CHECK(at(0.0f, false) == 64);   // lost: nothing moves
    CHECK(at(4.0f, true) == 64);    // back: the new reference, no jump
    CHECK(at(5.0f, true) == 67);
  }

  // ---- coffee #8 of 2026-12-29, ground far too fine, from 18 s, a row per 0.5 s: nothing went through the puck and more water left through the
  //      OPV than entered, so In - Out went down. On the machine the pump followed the pressure down, 63 to 51 %, until the no-flow safety
  //      paused it. The measures are the recorded ones: this says what the pump answers to them, not what the pressure would have done
  {
    static const struct { int in, out, bar; } COFFEE_8[] = {   // hundredths of ml and of bar
      {5345, 737, 899}, {5384, 779, 892}, {5423, 821, 887}, {5463, 867, 869}, {5502, 909, 859}, {5533, 949, 835},
      {5572, 991, 813}, {5603, 1030, 795}, {5634, 1072, 773}, {5665, 1111, 752}, {5680, 1154, 733}, {5711, 1193, 715},
      {5726, 1232, 692}, {5741, 1274, 669}, {5756, 1314, 648}, {5756, 1356, 627}, {5771, 1395, 607}, {5786, 1434, 587},
      {5786, 1463, 566}, {5786, 1493, 553}, {5786, 1522, 533}, {5786, 1551, 517}
    };
    const int rows = sizeof(COFFEE_8) / sizeof(COFFEE_8[0]);
    const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f), last = command(PUMP_HOLD_MEASURED_FLOW, 0.0f, 9.0f);
    Pump p(PUMP, VALVE);
    p.begin();
    p.newPhase();
    const PumpMeasures start = measures(COFFEE_8[0].bar / 100.0f, true, COFFEE_8[0].in / 100.0f, (COFFEE_8[0].in - COFFEE_8[0].out) / 100.0f);
    p.beginRegulation(true, hold, start, 0);
    for (uint32_t now = 50; now <= 5000; now += 50) p.step(hold, start, now);
    p.run(true, 63);
    p.newPhase();
    p.beginRegulation(true, last, start, 5000);
    CHECK(p.previousHold().held() && p.constantFlow() == HELD_FLOW_MIN_ML_PER_S);

    uint32_t now = 5000;
    int lowest = 100;
    for (int i = 1; i < rows; i++) {
      for (int k = 1; k <= 10; k++) {   // the pressure moves between two rows, the volumes are counted on the row
        const float bar = COFFEE_8[i - 1].bar + (COFFEE_8[i].bar - COFFEE_8[i - 1].bar) * k / 10.0f;
        const auto &counted = COFFEE_8[k < 10 ? i - 1 : i];
        p.step(last, measures(bar / 100.0f, true, counted.in / 100.0f, (counted.in - counted.out) / 100.0f), now += 50);
        lowest = p.level() < lowest ? p.level() : lowest;
      }
    }
    printf("coffee #8, nothing through the puck: %d %% at the lowest, %u %% at the end\n", lowest, p.level());
    CHECK(lowest >= 62 && p.level() >= 74);
  }

  // ---- and nothing else does: the same levels at every step whether the pressure moves or not (no pressure limit here)
  {
    enum Case { HELD_RUNNING, HELD_AFTER_PAUSE, DEFAULT_FLOW, FLOW_MODE, CONSTANT };
    const char *NAMES[] = {"held flow", "held flow after a pause", "2.2 default", "flow mode (soak)", "constant flow"};
    for (int k = HELD_RUNNING; k <= CONSTANT; k++) {
      const PumpMode mode = k == FLOW_MODE ? PUMP_HOLD_FLOW : k == CONSTANT ? PUMP_HOLD_CONSTANT_FLOW : PUMP_HOLD_MEASURED_FLOW;
      const PumpCommand hold = command(PUMP_HOLD_PRESSURE, 9.0f);
      Pump moving(PUMP, VALVE), still(PUMP, VALVE);
      int differences = 0;
      for (Pump *p : {&moving, &still}) {
        PumpMeasures m = measures(k == DEFAULT_FLOW ? 6.0f : 9.0f);
        m.netMlPerS = 1.0f;
        p->begin();
        p->newPhase();
        p->beginRegulation(true, hold, m, 0);
        for (uint32_t now = 50; now <= 5000; now += 50) p->step(hold, m, now);
        p->run(true, 70);
        p->newPhase();
        p->beginRegulation(true, command(mode, 2.0f), m, 5000);
        if (k == HELD_AFTER_PAUSE) {
          p->stopPump();
          p->beginRegulation(true, command(mode, 2.0f), measures(0.0f), 5000);
        }
      }
      for (uint32_t now = 5050; now <= 40000; now += 50) {
        const float ml = (now - 5000) * 0.0015f, bar = fmaxf(0.5f, 9.0f - (now - 5000) / 2000.0f) + (now % 3000 < 1500 ? 0.4f : 0.0f);
        const PumpCommand c = command(mode, 2.0f, 0.0f, 0.0f, now - 5000);
        moving.step(c, measures(bar, true, ml, ml), now);
        still.step(c, measures(5.0f, true, ml, ml), now);
        if (moving.level() != still.level()) differences++;
      }
      printf("%s: %d steps differ with a moving pressure\n", NAMES[k], differences);
      CHECK(k == HELD_RUNNING ? differences > 100 : differences == 0);
    }
  }

  // The flow sensor counts its volumes every 250 ms or a little more, on its own clock: it drifts against the steps of the pump. A
  // steady flow just as asked must read as that flow in every window of the limit, so the level never moves (with the time of the
  // step, a window held 3 or 5 counts now and then, and the level moved by 2 to 3 %).
  {
    Pump p(PUMP, VALVE);
    p.begin(); p.newExtraction(); p.newPhase();
    const PumpCommand flow = command(PUMP_HOLD_FLOW, 2.0f);
    uint32_t countedAt = 0;
    p.beginRegulation(true, flow, measures(5.0f), 0);
    const uint8_t start = p.level();
    int moved = 0;
    for (uint32_t now = 50; now <= 120000; now += 50) {
      while (now - countedAt >= 251) countedAt += 251;                           // a sensor clock of 251 ms, not on the 50 ms grid
      PumpMeasures m = measures(5.0f, true, countedAt * 0.002f, 0.0f);            // 2 ml/s, as counted then
      m.volumeAt = countedAt;
      p.step(flow, m, now);
      if (p.level() != start) moved++;
    }
    printf("steady flow, counts every 251 ms: level %u %%, moved in %d steps\n", p.level(), moved);
    CHECK(start > 0 && moved == 0);
  }

  printf(fails ? "%d FAILURES\n" : "ALL OK (pump controller)\n", fails);
  return fails != 0;
}
