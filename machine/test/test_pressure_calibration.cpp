// PressureCalibration: the steps of the calibration (OPV, sweep, step response) on a simulated pump, puck and OPV, and the fit of the model
// of a step response. Made up numbers (no transducer yet): the point is that each step ends with the right line, stops before the 12 bar
// safety and stops on a fault.

#include <math.h>
#include <string.h>
#include <string>
#include <vector>
#include "TestSupport.h"
#include "src/Config.h"
#include "src/coffee/PressureCalibration.h"
#include "src/coffee/PressureControl.h"

// The pump gives K x drive x (1 - p / P_MAX) ml/s (nothing under PUMP_START_LEVEL: driveOfPumpLevel), the water leaves through the
// grouphead (valve open: p / r, r = 0 for nothing in it: the pressure stays near 0) and through the OPV above its pressure.
struct Rig {
  float p = 0.0f, inMl = 0.0f;
  float r = 4.5f;          // bar per ml/s of the puck; 0 = nothing in the grouphead
  float opv = 9.5f;        // bar
  float c = 0.8f;          // ml per bar
  bool water = true;
  uint8_t applied = 0;
  std::vector<uint8_t> delay = std::vector<uint8_t>(4, 0);   // the level reaches the pump 4 steps (20 ms) late

  void step(uint8_t level, bool valveOpen, float dt) {
    delay.push_back(level);
    applied = delay.front();
    delay.erase(delay.begin());
    const float pump = water ? 12.0f * driveOfPumpLevel(applied) / 100.0f * (1.0f - p / 15.0f) : 0.0f;
    float out = p > opv ? (p - opv) * 20.0f : 0.0f;
    if (valveOpen) out += r > 0.0f ? p / r : p * 50.0f;
    p += (pump - out) / c * dt;
    if (p < 0.0f) p = 0.0f;
    inMl += pump * dt;
  }
};

// Runs a step to its end (or maxMs), returns every line it said
static std::vector<std::string> run(PressureCalibration &cal, Rig &rig, uint32_t &now, uint32_t maxMs, bool valid = true) {
  std::vector<std::string> lines;
  const uint32_t end = now + maxMs;
  while (cal.active() && now < end) {
    now += 5;
    rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
    cal.update(now, rig.p, valid, rig.inMl);
    if (const char *line = cal.takeLine()) lines.push_back(line);
  }
  if (const char *line = cal.takeLine()) lines.push_back(line);
  return lines;
}

static bool has(const std::vector<std::string> &lines, const char *text) {
  for (const std::string &l : lines) if (l.find(text) != std::string::npos) return true;
  return false;
}

static void print(const std::vector<std::string> &lines) {
  for (const std::string &l : lines) printf("  %s\n", l.c_str());
}

int main() {
  // ---- the numbers of the lines
  {
    char t[16];
    formatFixed(t, sizeof(t), 9.426f, 2); CHECK(strcmp(t, "9.43") == 0);
    formatFixed(t, sizeof(t), 9.46f, 1);  CHECK(strcmp(t, "9.5") == 0);
    formatFixed(t, sizeof(t), -0.04f, 1); CHECK(strcmp(t, "0.0") == 0 || strcmp(t, "-0.0") == 0);
    formatFixed(t, sizeof(t), -1.25f, 2); CHECK(strcmp(t, "-1.25") == 0);
    formatFixed(t, sizeof(t), 3.6f, 0);   CHECK(strcmp(t, "4") == 0);
    formatFixed(t, sizeof(t), 0.05f, 2);  CHECK(strcmp(t, "0.05") == 0);
  }

  // ---- the fit of a step response: a first order with a dead time, known
  {
    const float K = 0.1f, theta = 0.15f, tau = 0.4f, dDrive = 60.0f;
    std::vector<float> times, p;
    for (int i = 0; i < 200; i++) {
      const float t = i * 0.02f;
      times.push_back(t);
      p.push_back(1.0f + (t > theta ? K * dDrive * (1.0f - expf(-(t - theta) / tau)) : 0.0f));
    }
    PressureCalibration::Model m;
    CHECK(PressureCalibration::fitStep(times.data(), p.data(), 200, 1.0f, 1.0f + K * dDrive, dDrive, m));
    printf("fit: gain %.3f dead %.3f tau %.3f -> KP %.1f KI %.1f\n", m.gain, m.deadTime, m.timeConstant, m.kp, m.ki);
    CHECK(fabsf(m.gain - K) < 0.005f && fabsf(m.deadTime - theta) < 0.03f && fabsf(m.timeConstant - tau) < 0.04f);
    CHECK(m.kp > 0.0f && m.ki > 0.0f);
    // too small a change: no model
    CHECK(!PressureCalibration::fitStep(times.data(), p.data(), 200, 1.0f, 1.2f, dDrive, m));
  }

  // ---- OPV: the valve closed, the pump at 100 %: the plateau is the pressure of the OPV
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
    CHECK(cal.active() && cal.pumpLevel() == PUMP_LEVEL_FULL && !cal.valveOpen());
    const std::vector<std::string> lines = run(cal, rig, now, 30000);
    print(lines);
    CHECK(!cal.active() && cal.pumpLevel() == 0);
    CHECK(has(lines, "CAL OPV 9.") && has(lines, "ml/s back through it"));
  }
  // an OPV over the limit of the calibration: stopped at PRESSURE_CAL_STOP_BAR, never at the safety (PRESSURE_MAX_BAR)
  {
    PressureCalibration cal; Rig rig; rig.opv = 12.5f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
    float peak = 0.0f;
    while (cal.active() && now < 30000) {
      now += 5; rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f); cal.update(now, rig.p, true, rig.inMl);
      peak = rig.p > peak ? rig.p : peak;
    }
    const char *line = cal.takeLine();
    CHECK(line && strstr(line, "over 11.5 bar"));
    CHECK(peak < PRESSURE_MAX_BAR);
  }

  // ---- the sweep, nothing in the grouphead: the flow of each level, where the pump starts
  {
    PressureCalibration cal; Rig rig; rig.r = 0.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_SWEEP, now, rig.inMl);
    CHECK(cal.valveOpen() && cal.pumpLevel() == PRESSURE_CAL_SWEEP_FIRST);
    const std::vector<std::string> lines = run(cal, rig, now, 100000);
    print(lines);
    CHECK(!cal.active());
    CHECK(has(lines, "CAL LEVEL 30 % 0.00 bar 0.00 ml/s") && has(lines, "CAL LEVEL 100 %"));
    char start[64];
    snprintf(start, sizeof(start), "pumps from %u %%", (unsigned)(PUMP_START_LEVEL + PRESSURE_CAL_SWEEP_STEP));
    CHECK(has(lines, start));   // the first level of the sweep over PUMP_START_LEVEL gives water
    CHECK(lines.size() == (size_t)((100 - PRESSURE_CAL_SWEEP_FIRST) / PRESSURE_CAL_SWEEP_STEP + 2));   // the header and each level
  }

  // ---- the step response on a puck: a model and gains
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_STEP, now, rig.inMl);
    CHECK(cal.pumpLevel() == 0 && cal.valveOpen());
    const std::vector<std::string> lines = run(cal, rig, now, 10000);
    print(lines);
    CHECK(!cal.active() && has(lines, "| PI: KP "));
  }
  // nothing in the grouphead: too small a change
  {
    PressureCalibration cal; Rig rig; rig.r = 0.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_STEP, now, rig.inMl, 60);
    const std::vector<std::string> lines = run(cal, rig, now, 10000);
    CHECK(has(lines, "too small a change"));
  }

  // ---- the faults: no water, a pressure that cannot be trusted, a stop asked
  {
    PressureCalibration cal; Rig rig; rig.water = false; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
    const std::vector<std::string> lines = run(cal, rig, now, 10000);
    CHECK(!cal.active() && has(lines, "no water") && now >= PRESSURE_CAL_NO_WATER_MS && now < PRESSURE_CAL_NO_WATER_MS + 100);
  }
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_SWEEP, now, rig.inMl);
    const std::vector<std::string> lines = run(cal, rig, now, 1000, false);
    CHECK(!cal.active() && has(lines, "cannot be trusted"));
  }
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_SWEEP, now, rig.inMl);
    run(cal, rig, now, 500);
    cal.abort("asked");
    const char *line = cal.takeLine();
    CHECK(!cal.active() && cal.pumpLevel() == 0 && line && strcmp(line, "CAL stopped: asked") == 0);
    cal.abort("again");                 // nothing more when nothing runs
    CHECK(cal.takeLine() == nullptr);
  }

  if (fails == 0) {
    printf("test_pressure_calibration: ALL OK\n");
  }
  return fails;
}
