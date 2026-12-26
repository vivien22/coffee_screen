// The "Constant Flow" profile (docs/profiles/constant_flow.json, asked by the user 2026-12-08): the pre-infusion and wait of the menu as
// the AUTO profile, then an extraction whose flow through the puck (In - Out) is measured at its start with the pump at full power and
// is then a ceiling: when the puck erodes and resists less, the pump is lowered instead of letting the flow rise.

#include <cstdio>
#include <string.h>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"
#include "MenuSettings.h"

static const uint8_t CONSTANT_FLOW_INDEX = 3;   // its place in the menu (alphabetical: after Adaptive, Ascaso and Bloom)

// A made up machine: at full power the pump sends 5 ml/s; the puck lets through `puck` ml/s at full power (the pressure follows the
// level), the rest goes back through the OPV (Out). The puck resists less as it erodes: `puck` grows during the extraction.
struct Machine {
  explicit Machine(FlowSensor &sensor) : f(sensor) {}
  FlowSensor &f;
  float puck = 2.0f;
  void step(uint8_t level, float seconds) {
    const float in = 5.0f * level / 100.0f;
    float through = puck * level / 100.0f;
    through = through > in ? in : through;
    f.in += in * seconds;
    f.out += (in - through) * seconds;
  }
};

int main() {
  // ---- the profile: in the list, marked "menu" as the AUTO one, a CONSTANT_FLOW pump in its extraction
  {
    CHECK(profileCount() == 7);
    const ShotProfile &p = profileAt(CONSTANT_FLOW_INDEX);
    CHECK(strcmp(p.id, "constant_flow") == 0 && strcmp(p.shortName, "Const Flow") == 0);
    CHECK(p.menu == 1 && profileAt(1).menu == 1 && profileAt(2).menu == 1 && !p.takesFlowLimit() && profileAt(1).takesFlowLimit());
    CHECK(profileStyle(CONSTANT_FLOW_INDEX) == PROFILE_STYLE_VOLUME && p.requiredSensors() == PROFILE_SENSOR_FLOW_OUT);
    CHECK(p.phaseCount == 3 && p.phases[2].pump.mode == PROFILE_PUMP_CONSTANT_FLOW && p.phases[2].pump.flowMlPerS == 0.0f);

    // The settings of the menu apply to it as to the AUTO profile: pre-infusion, wait; the flow limit caps the measure (its mode stays)
    const ShotProfile m = makeMenuProfile(p, menu(20, 0, 1.5f));
    CHECK(m.phaseCount == 2 && m.phases[0].find(PROFILE_TARGET_PUMPED)->value == 20.0f);
    CHECK(m.phases[1].pump.mode == PROFILE_PUMP_CONSTANT_FLOW && m.phases[1].pump.flowMlPerS == 1.5f);
    CHECK(makeMenuProfile(p, menu(0, 5, 0.0f)).phaseCount == 1);
    // The AUTO profile is unchanged: a flow limit still makes it a FLOW pump
    CHECK(makeAutoProfile(menu(10, 5, 2.0f)).phases[2].pump.mode == PROFILE_PUMP_FLOW);
  }

  // ---- an extraction: full pump, the measure, then the flow In - Out held while the puck gives way
  {
    FlowSensor f;
    Machine machine(f);
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(10, 2), &profileAt(CONSTANT_FLOW_INDEX));
    CHECK(e.state() == EXTRACTION_PREINFUSION);

    uint32_t now = 0;
    while (e.state() != EXTRACTION_RUNNING && now < 30000) {   // pre-infusion (10 ml) and wait (2 s)
      now += 50;
      t = now;
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
    }
    CHECK(e.state() == EXTRACTION_RUNNING && e.phaseIndex() == 2);
    const uint32_t running = now;
    CHECK(e.pumpLevel() == PUMP_LEVEL_FULL && e.pumpSetpoint(now) == 0.0f);   // measured first

    // The settle and the measure: the pump stays at full power, Out takes what the puck does not
    uint8_t lowest = PUMP_LEVEL_FULL;
    while (now < running + CONSTANT_FLOW_SETTLE_MS + CONSTANT_FLOW_MEASURE_MS - 100) {
      now += 50;
      t = now;
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
      lowest = e.pumpLevel() < lowest ? e.pumpLevel() : lowest;
    }
    CHECK(lowest == PUMP_LEVEL_FULL && e.pumpSetpoint(now) == 0.0f);
    for (int i = 0; i < 4; i++) {
      now += 50;
      t = now;
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
    }
    printf("measured %.2f ml/s\n", e.pumpSetpoint(now));
    CHECK(fabsf(e.pumpSetpoint(now) - 2.0f) < 0.1f);   // what the puck let through at full power, not the 5 ml/s of In

    // The puck gives way: it would let 4 ml/s through at full power after 20 s. The pump is lowered, In - Out stays near 2 ml/s.
    // Straight below the levels that hardly change the flow (less than a window of the limit has passed since the measure)
    CHECK(e.pumpLevel() == CONSTANT_FLOW_START_LEVEL);
    const uint32_t erodeFrom = now;
    float netAt = 0.0f;
    uint32_t netFrom = 0;
    while (now < erodeFrom + 30000) {
      now += 50;
      t = now;
      const float done = (now - erodeFrom) / 20000.0f;
      machine.puck = 2.0f + 2.0f * (done > 1.0f ? 1.0f : done);
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
      if (now >= erodeFrom + 25000 && netFrom == 0) {
        netFrom = now;
        netAt = f.in - f.out;
      }
    }
    const float net = (f.in - f.out - netAt) * 1000.0f / (now - netFrom);
    printf("after the puck gave way: level %u %%, In - Out %.2f ml/s\n", e.pumpLevel(), net);
    CHECK(e.state() == EXTRACTION_RUNNING);
    CHECK(fabsf(net - 2.0f) < 0.25f);
    CHECK(e.pumpLevel() < 65);   // about 50 % gives 2 ml/s through a puck of 4 ml/s

    // The target volume ends it as for the AUTO profile
    f.in += 60.0f;
    now += 50;
    t = now;
    e.update(now, 40);
    CHECK(e.state() == EXTRACTION_FINISHED && e.endReason() == END_TARGET && e.pumpLevel() == 0);
  }

  // ---- the flow limit of the menu caps the measured flow; a slow puck is held at the lowest flow limit at least
  {
    FlowSensor f;
    Machine machine(f);
    machine.puck = 3.0f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(0, 0, 1.5f), &profileAt(CONSTANT_FLOW_INDEX));   // no pre-infusion: the extraction at once
    CHECK(e.state() == EXTRACTION_RUNNING);
    uint32_t now = 0;
    while (now < CONSTANT_FLOW_SETTLE_MS + CONSTANT_FLOW_MEASURE_MS + 200) {
      now += 50;
      t = now;
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
    }
    CHECK(e.pumpSetpoint(now) == 1.5f);
  }
  {
    FlowSensor f;
    Machine machine(f);
    machine.puck = 0.2f;
    CupCounter c(f); ExtractionController e(4, 16, f, c);
    e.begin();
    t = 0;
    e.start(0, menu(0, 0), &profileAt(CONSTANT_FLOW_INDEX));
    uint32_t now = 0;
    while (now < CONSTANT_FLOW_SETTLE_MS + CONSTANT_FLOW_MEASURE_MS + 200) {
      now += 50;
      t = now;
      machine.step(e.pumpLevel(), 0.05f);
      e.update(now, 99);
    }
    CHECK(fabsf(e.pumpSetpoint(now) - FLOW_LIMIT_MIN_TENTHS / 10.0f) < 0.001f);
  }

  if (fails == 0) {
    printf("test_constant_flow: ALL OK\n");
  }
  return fails;
}
