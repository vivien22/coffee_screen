// BoilerCooldown: after the steaming mode the pump works in pulses until the probe is near the brewing setpoint; it also stops after
// COOLDOWN_MAX_ML or COOLDOWN_MAX_MS, without water, without a valid probe, or when stopped.
#include <cstdio>
#include "src/common/config/Config.h"
#include "src/core/boiler/BoilerCooldown.h"
#include "TestSupport.h"

static const float SETPOINT = 98.0f;

struct Rig {
  BoilerCooldown c;
  uint32_t now = 1000;
  float in = 12.0f;          // the volume of the sensor does not start at 0
  float probe = 140.0f;
  bool valid = true;
  float rate = 5.0f;         // ml/s while the pump runs

  void begin() { c.begin(now, in); }
  // one pass of 10 ms: the water follows the pump
  void step() { now += 10; if (c.pumpOn()) in += rate * 0.01f; c.update(now, in, valid, probe, SETPOINT); }
  uint32_t run(uint32_t ms) { const uint32_t s = now; while (now - s < ms && c.active()) step(); return now - s; }
};

// The probe is where it must be: the last step comes (valve closed, pump on) and the cooldown ends after COOLDOWN_RINSE_MS
static void rinseThenDone(Rig &r) {
  CHECK(r.c.active() && r.c.pumpOn() && !r.c.valveOpen());
  r.run(COOLDOWN_RINSE_MS - 300); CHECK(r.c.active() && r.c.pumpOn() && !r.c.valveOpen());
  r.run(400); CHECK(!r.c.active() && r.c.end() == COOLDOWN_DONE && !r.c.pumpOn() && !r.c.valveOpen());
}

int main() {
  // ---- not started: nothing to do
  { BoilerCooldown c; CHECK(!c.active() && !c.pumpOn() && !c.update(0, 0, true, 140, SETPOINT)); }

  // ---- far above the setpoint: a pulse, a rest, a pulse...
  { Rig r; r.begin(); CHECK(r.c.active() && r.c.pumpOn());
    r.run(COOLDOWN_FIRST_PULSE_MS - 100); CHECK(r.c.pumpOn());              // the first pulse is the long one
    r.run(200); CHECK(r.c.active() && !r.c.pumpOn());                       // it is over: the rest
    r.run(COOLDOWN_REST_MS - 200); CHECK(!r.c.pumpOn());
    r.run(200); CHECK(r.c.active() && r.c.pumpOn());                        // the second pulse
    CHECK(r.c.waterMl() > 49.0f && r.c.waterMl() < 51.5f);                  // the first pulse: 10 s at 5 ml/s
    r.run(COOLDOWN_PULSE_MS - 400); CHECK(r.c.pumpOn());                    // the next ones are the short ones
    r.run(600); CHECK(!r.c.pumpOn()); }

  // ---- the probe lags: with 50 ml in the last seconds the probe still has 50 x COOLDOWN_LAG_DEG_PER_ML degrees to fall, the end counts on it
  { const float target = SETPOINT + COOLDOWN_DONE_MARGIN;
    Rig r; r.begin(); r.run(COOLDOWN_FIRST_PULSE_MS + 500);                  // the first pulse is over, its water is not seen by the probe yet
    CHECK(r.c.recentMl() > 49.0f && r.c.recentMl() < 51.5f);
    const float pending = r.c.recentMl() * COOLDOWN_LAG_DEG_PER_ML;           // about 3.5 degrees
    r.probe = target + pending + 0.5f; r.run(300);
    CHECK(r.c.active() && r.c.anticipatedC() > target);                       // a little too hot even when the lag is counted: it goes on
    r.probe = target + pending - 0.5f; r.run(50);                             // the rest of the fall is on its way: no more pulses, the last step
    rinseThenDone(r); }

  // ---- the water that went in long ago is seen by the probe: it does not count any more (a pump that gives a trickle, no stop by the lag)
  { Rig r; r.rate = 0.3f; r.begin(); r.run(COOLDOWN_LAG_MS + 3000);
    CHECK(r.c.active() && r.c.recentMl() < 0.3f * (COOLDOWN_LAG_MS / 1000.0f) * 0.5f + 1.0f);   // only the pulses of the last 16 s are counted
    r.probe = SETPOINT + COOLDOWN_DONE_MARGIN + 0.5f; r.run(300);
    CHECK(r.c.active());                                                      // half a degree too high, and almost nothing pending: still going
    r.probe = SETPOINT + COOLDOWN_DONE_MARGIN - 0.5f; r.run(50);
    rinseThenDone(r); }

  // ---- done during a pulse too (the probe was faster than the rest)
  { Rig r; r.begin(); r.run(1000); r.probe = SETPOINT; r.run(50);
    rinseThenDone(r); }

  // ---- the last step: the valve is open until then and closed during it, the water of the pump is counted (it goes out through the Out sensor)
  { Rig r; r.begin(); CHECK(r.c.valveOpen()); r.run(COOLDOWN_FIRST_PULSE_MS + 500); CHECK(r.c.valveOpen() && !r.c.pumpOn());   // in the rest
    const float before = r.c.waterMl(); r.probe = SETPOINT; r.run(50);
    CHECK(!r.c.valveOpen() && r.c.pumpOn());                                                                                   // the last step starts at once
    r.run(COOLDOWN_RINSE_MS - 100); CHECK(r.c.waterMl() - before > COOLDOWN_RINSE_MS / 1000.0f * r.rate - 3.0f);
    r.run(200); CHECK(r.c.end() == COOLDOWN_DONE); }

  // ---- no water in the last step: the tank is empty, same error as in a pulse
  { Rig r; r.probe = SETPOINT; r.begin(); r.step(); CHECK(r.c.active() && !r.c.valveOpen());
    r.rate = 0.0f; r.run(COOLDOWN_NO_FLOW_MS + 100);
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_NO_WATER && !r.c.pumpOn()); }

  // ---- stopped during the last step: everything off
  { Rig r; r.probe = SETPOINT; r.begin(); r.run(2000); r.c.stop();
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_STOPPED && !r.c.pumpOn() && !r.c.valveOpen()); }


  // ---- already cool: over at the first pass, the water counted is 0
  { Rig r; r.probe = SETPOINT; r.begin(); r.step();
    CHECK(r.c.active() && r.c.waterMl() < 0.1f);                              // (the last step still comes: the Out circuit may be hot as well)
    r.valid = false; rinseThenDone(r); }

  // ---- the steam wand left open: the probe stays hot, at most COOLDOWN_MAX_ML
  { Rig r; r.rate = 8.0f; r.begin(); r.run(COOLDOWN_MAX_MS);   // (a pump at 5 ml/s only gives about 260 ml in COOLDOWN_MAX_MS with the pulses)
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_MAX_VOLUME && r.c.waterMl() >= COOLDOWN_MAX_ML && r.c.waterMl() < COOLDOWN_MAX_ML + 1.0f); }

  // ---- a slow pump (1 ml/s): the time limit comes first
  { Rig r; r.rate = 1.0f; r.begin(); r.run(COOLDOWN_MAX_MS + 1000);
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_MAX_TIME && r.c.waterMl() < COOLDOWN_MAX_ML); }

  // ---- no water (the tank is empty: no pulse counted): the pump stops
  { Rig r; r.rate = 0.0f; r.begin(); r.run(COOLDOWN_NO_FLOW_MS - 100); CHECK(r.c.active());
    r.run(200); CHECK(!r.c.active() && r.c.end() == COOLDOWN_NO_WATER && !r.c.pumpOn()); }

  // ---- the tank runs dry on the way: the first pulse has water, the second none: it stops in that pulse, after COOLDOWN_NO_FLOW_MS
  { Rig r; r.begin(); r.run(COOLDOWN_FIRST_PULSE_MS + COOLDOWN_REST_MS + 100); CHECK(r.c.active() && r.c.pumpOn());
    r.rate = 0.0f; r.run(COOLDOWN_NO_FLOW_MS - 300); CHECK(r.c.active());
    r.run(400); CHECK(!r.c.active() && r.c.end() == COOLDOWN_NO_WATER && !r.c.pumpOn()); }

  // ---- the rests have no water, of course: no error there
  { Rig r; r.begin(); r.run(COOLDOWN_FIRST_PULSE_MS + COOLDOWN_REST_MS - 100); CHECK(r.c.active() && !r.c.pumpOn()); }

  // ---- the probe fails (not valid): nobody knows when to stop
  { Rig r; r.begin(); r.run(500); r.valid = false; r.step();
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_NO_PROBE && !r.c.pumpOn()); }

  // ---- stopped from outside; a stop after the end changes nothing; it can begin again
  { Rig r; r.begin(); r.run(500); r.c.stop();
    CHECK(!r.c.active() && r.c.end() == COOLDOWN_STOPPED && !r.c.pumpOn());
    r.c.stop(); CHECK(r.c.end() == COOLDOWN_STOPPED);
    r.begin(); CHECK(r.c.active() && r.c.pumpOn()); r.probe = SETPOINT; r.step(); r.run(COOLDOWN_RINSE_MS + 100); CHECK(r.c.end() == COOLDOWN_DONE);
    r.c.stop(); CHECK(r.c.end() == COOLDOWN_DONE); }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
