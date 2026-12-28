// HeaterController alone: the relay of the boiler (pin PIN_HEATER_RELAY). BoilerControl has its own test: checked here are the window, the
// steps given to the model, what it is told of the relay, and the relay off whenever it must be, whatever the model asks.
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/boiler/HeaterController.h"
#include <cstdio>
#include <cmath>
#include "TestSupport.h"
#include "HeaterControllerTestAccess.h"   // dutyOf(), stepDueAt(): the steps of the model

#define HEATER pins[PIN_HEATER_RELAY]
#define SETPOINT 97.0f

// Runs the controller one pass per ms over `windows` windows starting at `start`: returns the ms with the relay on
static int onMs(HeaterController &h, uint32_t start, int windows, bool valid, float temperature, float flow, bool allowed = true, bool ending = false) {
  int on = 0;
  for (uint32_t i = 0; i < (uint32_t)windows * HEATER_WINDOW_MS; i++) {
    t = start + i;
    h.update(t, valid, allowed, temperature, flow, ending);
    on += (HEATER == 1);
  }
  return on;
}
// The probe not read while silentFrom <= t < silentTo, on the simulated boiler (as below) at its setpoint, with `flow` ml/s from `waterFrom` on. The probe gives
// its last value meanwhile, then what the filter of the driver makes of the first reading. twin: the readings go on, but the heat is not
// allowed in the same passes: what a regulation that sees everything asks for after the same cut.
struct Return { float before, after, twinAfter; float highest; bool cut; };
static Return silence(uint32_t silentFrom, uint32_t silentTo, float flow, uint32_t waterFrom, float startAt = SETPOINT) {
  Return r = {0, 0, 0, 0, true};
  for (int twin = 0; twin < 2; twin++) {
    HeaterController h(PIN_HEATER_RELAY); t = 0; h.begin(); h.setSetpoint(SETPOINT);
    double e = startAt, b = startAt, s = startAt, p = startAt, given = startAt; uint32_t readAt = 0; 
    double arriving[4000 / 25] = {};   // the water reaches the block late (BoilerModel.h)
    for (t = 0; t < silentTo + 200000; t += 25) {
      const bool silent = t >= silentFrom && t < silentTo;
      if (t - readAt >= SENSOR_PERIOD_MS && (twin || !silent)) { const double dt = (t - readAt) / 1000.0; readAt = t; given += dt / (2 + dt) * (p - given); }
      const bool old = !twin && t - readAt > PROBE_SILENT_MS;
      const bool off = t > silentFrom + PROBE_SILENT_MS - SENSOR_PERIOD_MS && t < silentTo;
      const float water = t >= waterFrom ? flow : 0;
      h.update(t, true, !(twin && off), (float)given, water, false, false, old);
      if (old && (h.isOn() || h.dutyPercent() != 0)) r.cut = false;
      if (t == silentTo - 25 && !twin) r.before = dutyOf(h);
      if (t == silentTo + SENSOR_PERIOD_MS) { if (twin) r.twinAfter = dutyOf(h); else r.after = dutyOf(h); }
      if (!twin && t > silentTo) r.highest = fmaxf(r.highest, (float)given);
      const int slot = (int)(t / 25 % (4000 / 25)); const double cold = arriving[slot]; arriving[slot] = water;
      const double dt = 0.025, g = BoilerModel::ELEMENT_TO_BLOCK_W_PER_C, q = (e - b) * g, z = 2.4 * (b - s);
      e += dt * (1100.0 * h.isOn() - q) / 490.5;
      b += dt * (q - z - 0.62 * (b - 21) - BoilerModel::WATER_J_PER_ML_C * cold * (b - BoilerModel::INLET_C)) / 510.5;
      s += dt * z / 609; p += dt * (b - p) / 18;
    }
  }
  return r;
}
static HeaterController fresh() { HeaterController h(PIN_HEATER_RELAY); t = 0; h.begin(); h.setSetpoint(SETPOINT); return h; }

int main() {
  // ---- begin(): the relay is off
  { HeaterController h(PIN_HEATER_RELAY); HEATER = 1; h.begin(); CHECK(HEATER == 0 && !h.isOn()); }

  // ---- invalid temperature: the relay stays off, whatever the flow and the setpoint
  { HeaterController h = fresh(); CHECK(onMs(h, 0, 3, false, 20, 5) == 0 && !h.isOn() && h.dutyPercent() == 0); }

  // ---- no heat allowed (standby, boiler off, cooldown): the same, cold or not, also in the steaming mode
  { HeaterController h = fresh(); h.setFullPowerBelow(STEAM_FULL_POWER_BELOW); CHECK(onMs(h, 0, 3, true, 20, 5, false) == 0 && h.dutyPercent() == 0);
    CHECK(onMs(h, 3000, 1, true, 20, 0) >= HEATER_WINDOW_MS - 2); }   // allowed again: at once

  // ---- far below the setpoint: full power, all the window
  { HeaterController h = fresh(); CHECK(onMs(h, 0, 3, true, 60, 0) >= 3 * HEATER_WINDOW_MS - 2 && h.dutyPercent() == 100); }

  // ---- full power drops at once when the probe becomes invalid or the heat is not allowed, and comes back with them
  { HeaterController h = fresh(); onMs(h, 0, 1, true, 60, 0); CHECK(h.isOn());
    t += 1; h.update(t, false, true, 60, 0); CHECK(!h.isOn() && HEATER == 0);
    t += 1; h.update(t, true, true, 60, 0); CHECK(h.isOn());
    t += 1; h.update(t, true, false, 60, 0); CHECK(!h.isOn() && HEATER == 0);
    t += 1; h.update(t, true, true, 60, 0); CHECK(h.isOn()); }

  // ---- the probe far over the setpoint: off even when the model wants heat for a lot of water; back under the limit
  { HeaterController h = fresh(); const float over = SETPOINT + HEATER_OVERHEAT_C;
    for (int i = 0; i < 60; i++) onMs(h, i * 1000, 1, true, over - 0.5f, 6);   // (a probe that does not move with the water: the model heats)
    CHECK(h.isOn() || h.dutyPercent() > 0);
    CHECK(onMs(h, 60000, 5, true, over + 0.5f, 6) == 0 && h.dutyPercent() == 0);
    CHECK(onMs(h, 65000, 1, true, over - 0.5f, 6) > 0);
    CHECK(onMs(h, 66000, 2, true, NAN, 6) == 0); }                             // not a number: no heat

  // ---- the steaming mode: full power more than STEAM_FULL_POWER_BELOW under the setpoint, the model above; not over the setpoint
  { HeaterController h = fresh(); h.setSetpoint(140); h.setFullPowerBelow(STEAM_FULL_POWER_BELOW);
    CHECK(onMs(h, 0, 2, true, 140 - STEAM_FULL_POWER_BELOW - 0.5f, 0) >= 2 * HEATER_WINDOW_MS - 2);
    CHECK(onMs(h, 2000, 2, true, 140 - STEAM_FULL_POWER_BELOW + 0.5f, 0) < HEATER_WINDOW_MS);
    CHECK(onMs(h, 4000, 2, false, 120, 0) == 0);
    h.setFullPowerBelow(0); CHECK(onMs(h, 6000, 1, true, 138.5f, 0) < HEATER_WINDOW_MS / 2 + 100); }

  // ---- the window: the relay is on for the part asked, also across the wrap of millis() (49.7 days after the start)
  for (uint32_t start : {0UL, 0xFFFFFFFFUL - 1500UL}) {
    HeaterController h(PIN_HEATER_RELAY); t = start; h.begin(); h.setSetpoint(SETPOINT);
    const int rest = onMs(h, start, 4, true, SETPOINT, 0) / 4;               // the losses (47 W of 1100) and the element that warms up
    CHECK(rest > 20 && rest < 200);
    const int water = onMs(h, start + 4000, 1, true, SETPOINT, 2);           // 2 ml/s ask for hundreds of W more, at once
    CHECK(water > rest + 300);
    HeaterController e(PIN_HEATER_RELAY); t = start; e.begin(); e.setSetpoint(SETPOINT); onMs(e, start, 4, true, SETPOINT, 0);
    CHECK(onMs(e, start + 4000, 1, true, SETPOINT, 2, true, true) < rest + 50);   // the same water, about to stop: nothing for it
  }

  // ---- the model is told of the relay, and goes on while the heat is not allowed. Two machines at 80 C (full power), one kept off: the
  // one that heated expects a warmer boiler and asks for less once at the setpoint
  { HeaterController a = fresh(), b = fresh(); onMs(a, 0, 20, true, 80, 0); const int hot = onMs(a, 20000, 1, true, 95, 0);
    onMs(b, 0, 20, true, 80, 0, false); const int cold = onMs(b, 20000, 1, true, 95, 0);
    CHECK(cold > hot + 100); }

  // ---- a late pass: the steps it missed are made (the same as passes on time, the measures being the same); blocked longer than
  // HEATER_MAX_LATE_MS, the model starts again from the probe, as new
  { HeaterController a = fresh(), b = fresh();
    for (t = 0; t <= 6000; t += 250) a.update(t, true, false, 96.8f, 0.5f);
    for (t = 0; t <= 5000; t += 250) b.update(t, true, false, 96.8f, 0.5f);
    t = 6000; b.update(t, true, false, 96.8f, 0.5f);
    CHECK(fabsf(dutyOf(a) - dutyOf(b)) < 1e-6f && dutyOf(a) > 0.05f && dutyOf(a) < 0.95f);
    HeaterController n = fresh(); t = 10000; n.update(t, true, false, 96.8f, 0.5f); b.update(t, true, false, 96.8f, 0.5f);
    CHECK(dutyOf(b) == dutyOf(n) && dutyOf(a) != dutyOf(n)); }
  // irregular passes do not slow the model down: 10 s in passes of 70 ms = 40 steps and the first one
  { HeaterController h = fresh(); uint32_t last = 0; int steps = 0;
    for (t = 0; t <= 10010; t += 70) { h.update(t, true, true, 93, 0); if (stepDueAt(h) != last) { steps += last ? (stepDueAt(h) - last) / SENSOR_PERIOD_MS : 1; last = stepDueAt(h); } }
    CHECK(steps == 41); }

  // ---- the probe not read (SafetyRules::probeSilentHeaterOff()): the relay off in the same pass, whatever asks for heat, on again in the first pass
  // with a reading; also from the very first pass
  for (int steam = 0; steam < 2; steam++) {
    HeaterController h = fresh(); if (steam) h.setFullPowerBelow(STEAM_FULL_POWER_BELOW);
    onMs(h, 0, 1, true, 60, 0); CHECK(h.isOn());
    t += 1; h.update(t, true, true, 60, 0, false, false, true); CHECK(!h.isOn() && HEATER == 0 && h.dutyPercent() == 0);
    t += 1; h.update(t, true, true, 60, 0, false, false, false); CHECK(h.isOn() && h.dutyPercent() == 100);
    HeaterController n = fresh(); if (steam) n.setFullPowerBelow(STEAM_FULL_POWER_BELOW);
    for (t = 0; t < 3000; t += 10) { n.update(t, true, true, 60, 0, false, false, true); CHECK(!n.isOn() && dutyOf(n) == 0); }
    HeaterController late = fresh(); t = 3000; late.update(t, true, true, 96.8f, 0); n.update(t, true, true, 96.8f, 0);   // the model starts there, as new
    CHECK(dutyOf(n) == dutyOf(late));
  }

  // ---- the model goes on without the probe: at its return it asks what a regulation that saw everything asks, without a jump, at rest, in the
  // middle of water, and in a long silence
  { struct { uint32_t from, to; float flow; uint32_t waterFrom; float startAt; } cases[] = {
      {100000, 102000, 0, 0, SETPOINT}, {100000, 110000, 0, 0, SETPOINT}, {100000, 160000, 0, 0, SETPOINT},
      {110000, 113000, 2, 100000, SETPOINT}, {110000, 120000, 2, 100000, SETPOINT}, {20000, 25000, 0, 0, 60}};
    for (const auto &c : cases) {
      const Return r = silence(c.from, c.to, c.flow, c.waterFrom, c.startAt);
      printf("silence of %lu s, %.0f ml/s: power %.3f before the return, %.3f after, %.3f with the readings; highest %+.2f C\n", (unsigned long)(c.to - c.from) / 1000,
             c.flow, r.before, r.after, r.twinAfter, r.highest - SETPOINT);
      CHECK(r.cut && fabsf(r.after - r.before) < 0.05f && fabsf(r.after - r.twinAfter) < 0.05f);
    } }

  // ---- the whole of it on a simulated boiler (the one of BoilerModel.h with its slow mass), passes of 15 ms: the cold start, then the
  // relay kept off for 60 s and allowed again. A wrong account of the relay or of the time would show here.
  { HeaterController h = fresh(); double e = 21, b = 21, s = 21, p = 21, filtered = 21; float highest = 0; uint32_t inside = 0;
    for (t = 0; t < 700000; t += 15) {
      const bool allowed = t < 400000 || t >= 460000;
      h.update(t, true, allowed, (float)filtered, 0);
      if (!allowed) CHECK(!h.isOn());
      const double dt = 0.015, g = BoilerModel::ELEMENT_TO_BLOCK_W_PER_C, q = (e - b) * g, z = 2.4 * (b - s);
      e += dt * (1100.0 * h.isOn() - q) / 490.5; b += dt * (q - z - 0.62 * (b - 21)) / 510.5; s += dt * z / 609; p += dt * (b - p) / 18;
      filtered += dt * (p - filtered) / 2;
      highest = fmaxf(highest, (float)filtered);
      if (fabs(filtered - SETPOINT) > 1.0 && t < 400000) inside = t;
      if (t > 560000) CHECK(fabs(filtered - SETPOINT) < 0.5);
    }
    printf("simulated cold start: within 1 C after %lu s, highest %+.1f C\n", (unsigned long)(inside / 1000), highest - SETPOINT);
    CHECK(inside > 100000 && inside < 150000 && highest < SETPOINT + 1.0f); }

  if (fails == 0) printf("test_heater: ALL OK\n");
  return fails ? 1 : 0;
}
