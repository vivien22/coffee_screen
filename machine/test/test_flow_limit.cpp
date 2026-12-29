// FlowLimit (test, Nano R4): the pump runs through the dimmer, its level (0 to 100 %) is corrected once per window from the flow In
// MEASURED by the sensor, never from the pressure. The simulated pump pumps nothing below a dead level, then a flow that grows with the
// level; its strength changes while the test runs (the puck gives way). The checks are on the flow it delivers.
#include <cstdio>
#include <cmath>
#include "src/common/config/Config.h"
#include "src/core/pump/FlowLimit.h"
#include "TestSupport.h"

struct Plant {
  float fullFlow;          // ml/s at 100 %
  float deadLevel = 40;    // % under which the pump does not pump (measured 2026-12-08: nothing up to 40 %)
  float in = 0.0f;
  uint32_t now = 0;
  uint8_t minLevelSeen = 255, maxLevelSeen = 0;
  float flowAt(uint8_t level) const {
    const float f = (level - deadLevel) / (100.0f - deadLevel);
    return f <= 0.0f ? 0.0f : fullFlow * f;
  }
};

// Runs the limiter for seconds of simulated time (a pass every 5 ms). Returns the flow In over the last averageSeconds (ml/s).
static float run(FlowLimit &limiter, Plant &p, float seconds, float averageSeconds) {
  const uint32_t end = p.now + (uint32_t)(seconds * 1000.0f);
  const uint32_t averageFrom = end - (uint32_t)(averageSeconds * 1000.0f);
  float inAtAverage = -1.0f;
  for (; p.now < end; p.now += 5) {
    if (p.now >= averageFrom && inAtAverage < 0.0f) {
      inAtAverage = p.in;
    }
    const uint8_t level = limiter.tick(p.now, p.in);
    if (level < p.minLevelSeen) p.minLevelSeen = level;
    if (level > p.maxLevelSeen) p.maxLevelSeen = level;
    p.in += p.flowAt(level) * 0.005f;
  }
  return (p.in - inAtAverage) / averageSeconds;
}

static Plant plant(float fullFlow) {
  Plant p;
  p.fullFlow = fullFlow;
  return p;
}

int main() {
  // 0. the start: FLOW_LIMIT_START_LEVEL before the first measure
  {
    FlowLimit limiter;
    limiter.begin(2.0f, 0, 0.0f);
    CHECK(limiter.level() == FLOW_LIMIT_START_LEVEL);
    CHECK(limiter.tick(500, 1.0f) == FLOW_LIMIT_START_LEVEL);   // no window yet
  }

  // 1. the limit is reached: 2.0 ml/s with a pump of 6 ml/s at full power
  {
    FlowLimit limiter;
    Plant p = plant(6.0f);
    limiter.begin(2.0f, p.now, p.in);
    const float flow = run(limiter, p, 20.0f, 8.0f);
    printf("limit 2.0, pump 6 ml/s: flow %.2f ml/s, level %u %%\n", flow, limiter.level());
    CHECK(fabsf(flow - 2.0f) < 0.2f);
  }

  // 2. the puck gives way: the same level gives more water (6 then 9 ml/s at full power), the limit still holds
  {
    FlowLimit limiter;
    Plant p = plant(6.0f);
    limiter.begin(2.0f, p.now, p.in);
    run(limiter, p, 15.0f, 8.0f);
    const uint8_t before = limiter.level();
    p.fullFlow = 9.0f;
    const float flow = run(limiter, p, 20.0f, 8.0f);
    printf("limit 2.0, pump 6 then 9 ml/s: flow %.2f ml/s, level %u then %u %%\n", flow, before, limiter.level());
    CHECK(fabsf(flow - 2.0f) < 0.2f);
    CHECK(limiter.level() < before);
  }

  // 3. a low limit (0.5 ml/s, the lowest setting) is kept
  {
    FlowLimit limiter;
    Plant p = plant(4.0f);
    limiter.begin(0.5f, p.now, p.in);
    const float flow = run(limiter, p, 25.0f, 8.0f);
    printf("limit 0.5, pump 4 ml/s: flow %.2f ml/s, level %u %%\n", flow, limiter.level());
    CHECK(fabsf(flow - 0.5f) < 0.1f);
  }

  // 4. a limit above what the pump can deliver: the level climbs to 100 % and stays there (the limit is a ceiling)
  {
    FlowLimit limiter;
    Plant p = plant(6.0f);
    limiter.begin(8.0f, p.now, p.in);
    run(limiter, p, 15.0f, 4.0f);
    CHECK(limiter.level() == PUMP_LEVEL_FULL);
  }

  // 5. the level stays between FLOW_LIMIT_MIN_LEVEL and 100 %, whatever happens: a pump far too strong (it would need a level under
  //    the minimum), a pump that gives nothing (the level climbs, it never goes above 100)
  {
    FlowLimit limiter;
    Plant p = plant(60.0f);
    limiter.begin(0.5f, p.now, p.in);
    run(limiter, p, 20.0f, 4.0f);
    CHECK(p.minLevelSeen >= FLOW_LIMIT_MIN_LEVEL && p.maxLevelSeen <= PUMP_LEVEL_FULL);
    CHECK(limiter.level() == FLOW_LIMIT_MIN_LEVEL);
  }
  {
    FlowLimit limiter;
    Plant p = plant(0.0f);
    limiter.begin(2.0f, p.now, p.in);
    run(limiter, p, 20.0f, 4.0f);
    CHECK(p.minLevelSeen >= FLOW_LIMIT_MIN_LEVEL && p.maxLevelSeen <= PUMP_LEVEL_FULL);
    CHECK(limiter.level() == PUMP_LEVEL_FULL);
  }

  // 6. a loop pass that comes late (a block operation of the data flash): the flow of the window is measured over its real length
  {
    FlowLimit limiter;
    limiter.begin(2.0f, 0, 0.0f);
    limiter.tick(2000, 4.0f);   // 4 ml in 2 s: 2 ml/s, the level does not move
    CHECK(fabsf(limiter.measuredFlow() - 2.0f) < 1e-4f);
    CHECK(limiter.level() == FLOW_LIMIT_START_LEVEL);
  }

  // 7. something else holds the pump lower (mayClimb false): a flow under the limit does not make the level climb, a flow over it lowers it
  {
    FlowLimit limiter;
    limiter.begin(2.0f, 0, 0.0f, 80.0f);
    CHECK(limiter.tick(1000, 1.0f, false) == 80);   // 1 ml/s
    CHECK(limiter.tick(2000, 5.0f, false) == 70);   // 4 ml/s
    CHECK(limiter.tick(3000, 6.0f, true) == 75);    // 1 ml/s, free again
  }

  // 8. shift(): moves the level within its limits, the window goes on; mayClimb false: down only
  {
    FlowLimit limiter;
    limiter.begin(2.0f, 0, 0.0f, 80.0f);
    limiter.shift(5.0f, true);
    CHECK(limiter.level() == 85);
    limiter.shift(5.0f, false);
    CHECK(limiter.level() == 85);
    limiter.shift(-5.0f, false);
    CHECK(limiter.level() == 80);
    limiter.shift(50.0f, true);
    CHECK(limiter.level() == PUMP_LEVEL_FULL);
    limiter.shift(-90.0f, true);
    CHECK(limiter.level() == FLOW_LIMIT_MIN_LEVEL);
    for (int i = 0; i < 4; i++) limiter.shift(0.4f, true);      // small steps add up (the level is kept as a float)
    CHECK(limiter.level() == FLOW_LIMIT_MIN_LEVEL + 2);
    CHECK(limiter.tick(1000, 1.0f) == FLOW_LIMIT_MIN_LEVEL + 7);   // the window from begin(): 1 ml/s, 5 % up
  }

  // 9. more water leaves through the OPV than enters (In - Out goes down): a flow of 0, no more, so the level climbs back at the pace of a
  //    dry pump. Never up while something else holds the pump
  {
    FlowLimit limiter;
    limiter.begin(0.5f, 0, 10.0f, 60.0f);
    limiter.tick(1000, 9.4f);
    CHECK(limiter.measuredFlow() == 0.0f);
    limiter.tick(2000, 8.8f);
    CHECK(limiter.level() == 65);                       // 2.5 % per window, whatever goes back
    CHECK(limiter.tick(3000, 8.2f, false) == 65);
    CHECK(limiter.tick(4000, 10.2f) == 58);             // the next window is counted from there: 2 ml/s, 7.5 % down (57.5)
  }

  // 10. a volume that starts again from 0 (a new extraction) is not a flow: begin() takes the new reference
  {
    FlowLimit limiter;
    limiter.begin(2.0f, 0, 0.0f, 80.0f);
    limiter.tick(1000, 100.0f);
    limiter.begin(2.0f, 1500, 0.0f, 80.0f);
    CHECK(limiter.level() == 80);
    CHECK(limiter.tick(2500, 2.0f) == 80);              // 2 ml/s, as asked
  }

  if (fails == 0) printf("test_flow_limit: ALL OK\n");
  return fails ? 1 : 0;
}
