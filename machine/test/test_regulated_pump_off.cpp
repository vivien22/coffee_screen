// No-flow safety and a regulated pump that the regulation itself stops: a choked puck keeps the pressure over the setpoint
// or the limit of the phase, the regulation sets the level to 0, the SSR is off and the In sensor counts nothing. That is not "no water":
// the shot must not be paused. A tank that is really empty is still found as soon as the pump runs again, and DURATION_MAX still ends a
// shot that stays choked.
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include "src/common/model/Profiles.h"
#include <cstdio>
#include "TestSupport.h"
#define PUMP pins[4]

// A puck that lets almost nothing through: with the pump on the pressure climbs to 10 bar (over the 9 bar of the phases), with the pump
// off it leaks slowly through the puck (~0.05 bar/s). tankEmpty: the pump moves no water and builds no pressure.
struct ChokedPuck {
  float bar = 0.0f;
  bool tankEmpty = false;
  void step(FlowSensor &f, uint8_t level){
    if (level > 0 && !tankEmpty) {
      f.in += 0.002f * level / 100.0f * 10;
      bar += (10.0f - bar) * 0.05f;
    } else {
      bar -= 0.0005f;
      if (bar < 0.0f) bar = 0.0f;
    }
  }
};

// The Adaptive profile with its last phase (flow 2.2 ml/s, 9 bar limit) without a duration: only the target volume or DURATION_MAX end it
static ShotProfile endlessAdaptive(){
  ShotProfile p = PROFILE_ADAPTIVE;
  p.phases[p.phaseCount - 1].durationSeconds = 0;
  return p;
}

static const uint16_t TARGET_ML = 250;   // never reached through this puck

int main(){
  // ---- 1. The choked puck, the tank full: the regulation stops the pump for long stretches, the shot is never paused
  {
    FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000;
    e.startProfile(t, PROFILE_ADAPTIVE);
    ChokedPuck puck;
    uint32_t offSince = 0, longestOff = 0; bool off = false; bool reported = false;
    for (int i = 0; i < 4000 && e.isActive() && !e.paused(); i++) {
      t += 10;
      puck.step(f, e.pumpLevel());
      e.setPressure(puck.bar, 0.0f, true);
      e.update(t, TARGET_ML);
      const bool offNow = e.state() == EXTRACTION_RUNNING && e.pumpLevel() == 0;
      if (offNow && !off) offSince = t;
      off = offNow;
      if (off && t - offSince > longestOff) longestOff = t - offSince;
      if (!reported && e.paused()) {
        reported = true;
        printf("paused at t=%lu phase %u bar %.2f pump level %u, off by the regulation since %lu ms\n", (unsigned long)t,
               (unsigned)e.phaseIndex(), puck.bar, (unsigned)e.pumpLevel(), (unsigned long)(t - offSince));
      }
    }
    CHECK(longestOff > NO_FLOW_TIMEOUT_MS);   // (the case is really there: the pump off by the regulation longer than the safety's time)
    CHECK(!e.paused() && !e.hasNoWaterError());
  }

  // ---- 2. The same, then the tank runs empty while the pump is off: found NO_FLOW_TIMEOUT_MS after the pump runs again
  {
    FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000;
    const ShotProfile p = endlessAdaptive();
    e.startProfile(t, p);
    ChokedPuck puck;
    uint32_t offSince = 0; bool off = false;
    for (int i = 0; i < 12000 && e.isActive() && !e.paused(); i++) {   // choked until the pump has been off long enough
      t += 10;
      puck.step(f, e.pumpLevel());
      e.setPressure(puck.bar, 0.0f, true);
      e.update(t, TARGET_ML);
      const bool offNow = e.state() == EXTRACTION_RUNNING && e.pumpLevel() == 0;
      if (offNow && !off) offSince = t;
      off = offNow;
      if (off && t - offSince > NO_FLOW_TIMEOUT_MS + 1000) break;
    }
    CHECK(off && e.isActive() && !e.paused());
    puck.tankEmpty = true;   // the pressure leaks away, the pump comes back on, and pumps nothing
    uint32_t onAt = 0;
    for (int i = 0; i < 60000 && e.isActive() && !e.paused(); i++) {
      t += 10;
      puck.step(f, e.pumpLevel());
      e.setPressure(puck.bar, 0.0f, true);
      e.update(t, TARGET_ML);
      if (onAt == 0 && e.pumpLevel() > 0) onAt = t;
    }
    CHECK(onAt > 0 && e.paused() && e.hasNoWaterError() && PUMP == 0 && e.state() == EXTRACTION_RUNNING);
    const uint32_t found = t - onAt;
    CHECK(found >= NO_FLOW_TIMEOUT_MS - 100 && found <= NO_FLOW_TIMEOUT_MS + 100);
    printf("empty tank found %lu ms after the pump came back on\n", (unsigned long)found);
  }

  // ---- 3. A shot that stays choked: DURATION_MAX ends it (not "no water")
  {
    FlowSensor f; CupCounter c(f); ExtractionController e(4, 16, f, c); e.begin(); t = 1000;
    const ShotProfile p = endlessAdaptive();
    e.startProfile(t, p);
    ChokedPuck puck;
    bool everPaused = false;
    for (int i = 0; i < (int)((DURATION_MAX + 10) * 100) && e.isActive(); i++) {
      t += 10;
      puck.step(f, e.pumpLevel());
      e.setPressure(puck.bar, 0.0f, true);
      e.update(t, TARGET_ML);
      everPaused = everPaused || e.paused();
      if (e.paused()) break;
    }
    CHECK(!everPaused && !e.isActive() && e.endReason() == END_MAX_TIME && e.state() == EXTRACTION_ERROR && PUMP == 0);
    CHECK(t - 1000 >= DURATION_MAX * 1000UL && t - 1000 <= (DURATION_MAX + 2) * 1000UL);
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
