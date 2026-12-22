// PressureCalibration: the steps of the calibration (OPV, filter) on a simulated pump, puck and OPV. Made up numbers (no transducer yet): the point is that each step ends with the right line, stops before the 12 bar
// safety and stops on a fault.

#include <math.h>
#include <string.h>
#include <string>
#include <vector>
#include "TestSupport.h"
#include "src/common/config/Config.h"
#include "src/core/pump/PressureCalibration.h"
#include "src/core/pump/PressureControl.h"

// The pump gives K x drive x (1 - p / P_MAX) ml/s (nothing under PUMP_START_LEVEL: driveOfPumpLevel), the water leaves through the
// grouphead (valve open: p / r, r = 0 for nothing in it: the pressure stays near 0) and through the OPV above its pressure.
struct Rig {
  float p = 0.0f, inMl = 0.0f, outMl = 0.0f;   // outMl: what went back through the OPV
  float r = 4.5f;          // bar per ml/s of the puck; 0 = nothing in the grouphead
  float opv = 9.5f;        // bar
  float c = 0.8f;          // ml per bar
  float leak = 0.0f;       // ml/s per bar that the OPV lets back over 1 bar, before it opens
  bool water = true;
  uint8_t applied = 0;
  std::vector<uint8_t> delay = std::vector<uint8_t>(4, 0);   // the level reaches the pump 4 steps (20 ms) late

  void step(uint8_t level, bool valveOpen, float dt) {
    delay.push_back(level);
    applied = delay.front();
    delay.erase(delay.begin());
    const float pump = water ? 12.0f * driveOfPumpLevel(applied) / 100.0f * (1.0f - p / 15.0f) : 0.0f;
    float out = p > opv ? (p - opv) * 20.0f : 0.0f;
    if (p > 1.0f) out += p * leak;
    if (valveOpen) out += r > 0.0f ? p / r : p * 50.0f;
    outMl += (p > opv ? (p - opv) * 20.0f : 0.0f) * dt;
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
  while (const char *line = cal.takeLine()) lines.push_back(line);   // (c filter says two lines)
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

  // ---- c flow: valve closed, the water of In and of Out over the same time once the pressure has settled, and their ratio
  {
    PressureCalibration cal; Rig rig; rig.opv = 6.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_FLOW, now, rig.inMl, 0);
    CHECK(cal.pumpLevel() == PRESSURE_CAL_FLOW_LEVEL && !cal.valveOpen());
    std::vector<std::string> lines;
    float inAtSettle = 0.0f, outAtSettle = 0.0f;
    while (cal.active() && now < PRESSURE_CAL_FLOW_MS + 1000) {
      now += 5;
      rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
      if (now == PRESSURE_CAL_FLOW_SETTLE_MS) { inAtSettle = rig.inMl; outAtSettle = rig.outMl; }
      cal.update(now, rig.p, true, rig.inMl, rig.p, now / 20, rig.outMl);
      if (now < PRESSURE_CAL_FLOW_MS) CHECK(cal.active());   // not before its time
      if (const char *line = cal.takeLine()) lines.push_back(line);
    }
    print(lines);
    CHECK(!cal.active() && cal.pumpLevel() == 0 && now == PRESSURE_CAL_FLOW_MS);
    CHECK(has(lines, "CAL FLOW: valve closed, pump at 60 % for 30 s, counted after 5 s") && has(lines, "CAL FLOW 60 %: 25.0 s"));
    char expected[48], in[12], out[12];
    formatFixed(in, sizeof(in), rig.inMl - inAtSettle, 2); formatFixed(out, sizeof(out), rig.outMl - outAtSettle, 2);
    snprintf(expected, sizeof(expected), "| In %s ml", in); CHECK(has(lines, expected));       // what came in the first 5 s is not in it
    snprintf(expected, sizeof(expected), "| Out %s ml", out); CHECK(has(lines, expected));
    CHECK(has(lines, "Out / In 100.0 %") && inAtSettle > 1.0f);

    // a level that goes over the limit: stopped before the overpressure safety
    PressureCalibration high; Rig closed; closed.opv = 14.0f; now = 0;
    high.start(PRESSURE_CAL_FLOW, now, closed.inMl, 100);
    lines.clear();
    while (high.active() && now < PRESSURE_CAL_FLOW_MS + 1000) {
      now += 5;
      closed.step(high.pumpLevel(), high.valveOpen(), 0.005f);
      high.update(now, closed.p, true, closed.inMl, closed.p, now / 20, closed.outMl);
      if (const char *line = high.takeLine()) lines.push_back(line);
    }
    CHECK(!high.active() && now < PRESSURE_CAL_FLOW_MS && closed.p < PRESSURE_MAX_BAR && has(lines, "CAL FLOW over 11.5 bar"));
  }

  // ---- c flow scale: the same step, the water of the OPV return weighed; the weight gained over the counted time ends the line
  {
    PressureCalibration cal; Rig rig; rig.opv = 6.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_FLOW_SCALE, now, rig.inMl, 0);
    CHECK(cal.pumpLevel() == PRESSURE_CAL_FLOW_LEVEL && !cal.valveOpen());
    std::vector<std::string> lines;
    float gramsAtSettle = 0.0f;
    const float before = 123.4f;   // what the container weighed: no tare is asked
    while (cal.active() && now < PRESSURE_CAL_FLOW_MS + 1000) {
      now += 5;
      rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
      const float grams = before + rig.outMl;   // the water that came back through the OPV
      if (now == PRESSURE_CAL_FLOW_SETTLE_MS) gramsAtSettle = grams;
      cal.update(now, rig.p, true, rig.inMl, rig.p, now / 20, rig.outMl, grams, true);
      if (const char *line = cal.takeLine()) lines.push_back(line);
    }
    print(lines);
    CHECK(!cal.active() && now == PRESSURE_CAL_FLOW_MS && has(lines, "weighed: the OPV return goes into the container on the scale"));
    char expected[48], weight[12];
    formatFixed(weight, sizeof(weight), before + rig.outMl - gramsAtSettle, 1);
    snprintf(expected, sizeof(expected), "bar | scale %s g (", weight); CHECK(has(lines, expected));
    CHECK(has(lines, "Out / In 100.0 %"));

    // the scale stops sending: the pump stops, no result
    PressureCalibration lost; Rig other; other.opv = 6.0f; now = 0;
    lost.start(PRESSURE_CAL_FLOW_SCALE, now, other.inMl, 0);
    lines.clear();
    while (lost.active() && now < PRESSURE_CAL_FLOW_MS + 1000) {
      now += 5;
      other.step(lost.pumpLevel(), lost.valveOpen(), 0.005f);
      lost.update(now, other.p, true, other.inMl, other.p, now / 20, other.outMl, other.outMl, now < 10000);
      if (const char *line = lost.takeLine()) lines.push_back(line);
    }
    CHECK(!lost.active() && lost.pumpLevel() == 0 && now == 10000 && has(lines, "CAL stopped: no weight from the scale") && !has(lines, "| scale"));

    // "open": the valve open, the water of the grouphead weighed (the rig then holds no pressure: Out counts nothing)
    PressureCalibration open; Rig group; group.r = 0.0f; now = 0;
    open.start(PRESSURE_CAL_FLOW_OPEN, now, group.inMl, 90);
    CHECK(open.pumpLevel() == 90 && open.valveOpen());
    lines.clear();
    float inAtSettle = 0.0f;
    while (open.active() && now < PRESSURE_CAL_FLOW_MS + 1000) {
      now += 5;
      group.step(open.pumpLevel(), open.valveOpen(), 0.005f);
      if (now == PRESSURE_CAL_FLOW_SETTLE_MS) inAtSettle = group.inMl;
      open.update(now, group.p, true, group.inMl, group.p, now / 20, group.outMl, group.inMl - group.outMl, true);
      CHECK(open.valveOpen());   // open to the end
      if (const char *line = open.takeLine()) lines.push_back(line);
    }
    print(lines);
    CHECK(!open.active() && now == PRESSURE_CAL_FLOW_MS && has(lines, "CAL FLOW: valve OPEN, pump at 90 %") && has(lines, "under the grouphead"));
    formatFixed(weight, sizeof(weight), group.inMl - group.outMl - inAtSettle, 1);
    snprintf(expected, sizeof(expected), "bar | scale %s g (", weight); CHECK(has(lines, expected) && inAtSettle > 1.0f);
  }

  // ---- c filter: valve closed, every window raw and filtered; the noise of both, the lag of the filter, when Out opens
  {
    PressureCalibration cal; Rig rig; rig.opv = 9.5f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_FILTER, now, rig.inMl, 0);
    CHECK(cal.pumpLevel() == PRESSURE_CAL_FILTER_LEVEL && !cal.valveOpen());
    std::vector<std::string> lines;
    uint32_t windows = 0, seed = 12345;
    float raw = 0.0f, filtered = 0.0f;
    while (cal.active() && now < 20000) {
      now += 5;
      rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
      if (now % 20 == 0) {   // a window: the pressure and ±0.05 bar of uniform noise, then a first order lag as the "filter"
        seed = seed * 1103515245u + 12345u;
        const float noise = ((seed >> 16) % 1000) / 1000.0f * 0.1f - 0.05f;
        raw = rig.p + noise;
        filtered += (raw - filtered) * 0.2f;
        windows++;
      }
      cal.update(now, filtered, true, rig.inMl, raw, windows, rig.outMl);
      while (const char *line = cal.takeLine()) lines.push_back(line);
    }
    while (const char *line = cal.takeLine()) lines.push_back(line);
    print(lines);
    CHECK(!cal.active() && cal.pumpLevel() == 0);
    CHECK(lines.size() == 3 + 20);   // the start, the result, the OPV, then 150 raw and 150 filtered values, 16 to a line
    CHECK(has(lines, "windows") && has(lines, "noise raw") && has(lines, "lag "));
    CHECK(has(lines, "CAL FILTER raw 40 ms from 0:") && has(lines, "CAL FILTER filt 40 ms from 144:"));
    CHECK(has(lines, "CAL FILTER OPV: Out over 0.5 ml/s from") && has(lines, "In ") && has(lines, "Out "));
    float noiseRaw = 0, noiseFiltered = 0;
    for (const std::string &l : lines) {
      const size_t at = l.find("noise raw ");
      if (at != std::string::npos) sscanf(l.c_str() + at, "noise raw %f filt %f", &noiseRaw, &noiseFiltered);
    }
    CHECK(noiseRaw > 15.0f && noiseRaw < 45.0f);     // uniform ±0.05 bar: 29 mbar
    CHECK(noiseFiltered < noiseRaw * 0.7f);          // the lag smooths it
  }
  // over the limit of the calibration at once (an OPV above it): stopped, and said so
  {
    PressureCalibration cal; Rig rig; rig.opv = 14.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_FILTER, now, rig.inMl, 100);
    std::vector<std::string> lines;
    uint32_t windows = 0;
    while (cal.active() && now < 20000) {
      now += 5;
      rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
      if (now % 20 == 0) windows++;
      cal.update(now, rig.p, true, rig.inMl, rig.p, windows, rig.outMl);
      while (const char *line = cal.takeLine()) lines.push_back(line);
    }
    while (const char *line = cal.takeLine()) lines.push_back(line);
    CHECK(has(lines, "(at the limit)"));
    CHECK(rig.p < PRESSURE_MAX_BAR);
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

  // ---- c opv <count>: a series, the pump off and the valve OPEN between two until the pressure is gone, closed while it measures, then the mean
  {
    PressureCalibration cal; Rig rig; rig.leak = 0.34f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 3);
    std::vector<std::string> lines;
    int climbs = 0, openWhilePumping = 0, closedWhileResting = 0;
    uint32_t stoppedAt = 0;
    uint8_t before = 0;
    float barAtPlateau[3] = {}, sum = 0.0f;
    while (cal.active() && now < 120000) {
      now += 5;
      const uint8_t level = cal.pumpLevel();
      if (level > 0 && cal.valveOpen()) openWhilePumping++;
      if (level == 0 && !cal.valveOpen()) closedWhileResting++;   // the pressure is let out between two
      if (level > 0 && before == 0) {
        climbs++;
        if (climbs > 1) CHECK(rig.p <= PRESSURE_CAL_OPV_REST_BAR && now - stoppedAt >= PRESSURE_CAL_OPV_REST_MIN_MS);   // a real new climb
      }
      before = level;
      rig.step(level, cal.valveOpen(), 0.005f);
      if (climbs == 2) rig.opv = 9.8f;   // not the same pressure each time
      if (climbs == 3) rig.opv = 9.2f;
      cal.update(now, rig.p, true, rig.inMl);
      if (level > 0 && cal.pumpLevel() == 0) { barAtPlateau[climbs - 1] = rig.p; sum += rig.p; stoppedAt = now; }
      if (const char *line = cal.takeLine()) lines.push_back(line);
    }
    while (const char *line = cal.takeLine()) lines.push_back(line);
    print(lines);
    CHECK(!cal.active() && cal.pumpLevel() == 0 && climbs == 3 && openWhilePumping == 0 && closedWhileResting == 0 && lines.size() == 5);
    CHECK(has(lines, "blind basket is not needed), 3 measurements") && has(lines, "CAL OPV 1/3: ") && has(lines, "CAL OPV 2/3: ") && has(lines, "CAL OPV 3/3: "));
    char expected[96], mean[12], low[12], high[12];
    formatFixed(mean, sizeof(mean), sum / 3, 2); formatFixed(low, sizeof(low), barAtPlateau[2], 2); formatFixed(high, sizeof(high), barAtPlateau[1], 2);
    snprintf(expected, sizeof(expected), "CAL OPV mean %s bar (min %s, max %s), 3 measurements", mean, low, high);
    CHECK(lines.back().find(expected) == 0 && barAtPlateau[1] > barAtPlateau[0] && barAtPlateau[0] > barAtPlateau[2]);
  }
  // one measurement, asked or by default: the line as it is without a series, no mean; more than the maximum: the maximum
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 1);
    const std::vector<std::string> lines = run(cal, rig, now, 30000);
    CHECK(has(lines, "CAL OPV 9.") && !has(lines, "mean") && !has(lines, "1/1") && !has(lines, "measurements"));
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 200);
    const char *line = cal.takeLine();
    char expected[24]; snprintf(expected, sizeof(expected), ", %d measurements", PRESSURE_CAL_OPV_COUNT_MAX);
    CHECK(line && strstr(line, expected));
  }
  // the storage is an option: said on the last line, and only a complete "save" gives a value to store, once
  {
    PressureCalibration cal; Rig rig; rig.leak = 0.34f; uint32_t now = 0; float bar = 0.0f;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
    std::vector<std::string> lines = run(cal, rig, now, 30000);
    CHECK(lines.back() == "CAL OPV not stored (option save)" && !cal.takeOpvToStore(bar));
    rig.p = 0.0f; cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 2);
    lines = run(cal, rig, now, 60000);
    CHECK(has(lines, ", 2 measurements | not stored (option save)") && !cal.takeOpvToStore(bar));
    rig.p = 0.0f; cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl);
    CHECK(cal.pumpLevel() == PUMP_LEVEL_FULL && !cal.valveOpen());
    lines = run(cal, rig, now, 30000);
    CHECK(lines.back() == "CAL OPV to be stored" && cal.takeOpvToStore(bar) && fabsf(bar - rig.p) < 0.01f && !cal.takeOpvToStore(bar));
    rig.p = 0.0f; cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl, 2);
    lines = run(cal, rig, now, 60000);
    print(lines);
    CHECK(has(lines, ", 2 measurements | to be stored") && cal.takeOpvToStore(bar) && bar > 9.0f && bar < 10.0f);
    // not complete: nothing to store
    rig.p = 0.0f; cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl, 3);
    while (cal.pumpLevel() > 0) { now += 5; rig.step(cal.pumpLevel(), false, 0.005f); cal.update(now, rig.p, true, rig.inMl); }
    cal.abort("asked");
    CHECK(strcmp(cal.takeLine(), "CAL stopped: asked") == 0 && strstr(cal.takeLine(), "1 of 3 measurements | not stored") && !cal.takeOpvToStore(bar));
    cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl);
    cal.abort("asked");
    CHECK(cal.takeLine() != nullptr && strcmp(cal.takeLine(), "CAL OPV not stored (no complete measurement)") == 0 && !cal.takeOpvToStore(bar));
  }
  // the tank runs dry on the plateau, at any moment of it: the pressure that falls is not the one of the OPV. The measurement fails (or, cut
  // in the very last moments, is still right), alone and as the last one of a series, and nothing false is stored
  for (int count = 1; count <= 3; count += 2) {
    int failed = 0;
    for (uint32_t cut = 50; cut < PRESSURE_CAL_PLATEAU_MS; cut += 50) {
      PressureCalibration cal; Rig rig; rig.leak = 0.34f; uint32_t now = 0, plateauAt = 0; float stored = 0.0f, plateau = 0.0f;
      cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl, count);
      std::vector<std::string> lines;
      int climbs = 0;
      uint8_t before = 0;
      while (cal.active() && now < 120000) {
        now += 5;
        if (cal.pumpLevel() > 0 && before == 0) climbs++;
        before = cal.pumpLevel();
        rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f);
        cal.update(now, rig.p, true, rig.inMl);
        if (climbs == count && plateauAt == 0 && rig.p > rig.opv) plateauAt = now;
        if (plateauAt && now == plateauAt + cut) { plateau = rig.p; rig.water = false; }
        if (const char *line = cal.takeLine()) lines.push_back(line);
      }
      while (const char *line = cal.takeLine()) lines.push_back(line);
      if (cal.takeOpvToStore(stored)) {
        if (count == 1) CHECK(fabsf(stored - plateau) < 0.35f);
        else CHECK(fabsf(stored - plateau) < 0.15f);   // (the mean of three)
      } else {
        failed++;
        CHECK(has(lines, "CAL stopped: ") && has(lines, "not stored") && !has(lines, "to be stored"));
        CHECK(count == 1 || has(lines, ", 2 of 3 measurements | not stored"));
      }
    }
    CHECK(failed >= 36);   // of 39: only a cut in the last 0.15 s goes unseen
  }
  // the start of the pump overshoots (peak 0.85 bar over the OPV seen on the machine, 2026-12-11): the plateau after it is measured
  {
    PressureCalibration cal; Rig rig; rig.leak = 0.2f; rig.opv = 10.5f; uint32_t now = 0; float bar = 0.0f;
    cal.start(PRESSURE_CAL_OPV_SAVE, now, rig.inMl);
    while (cal.active() && now < 30000) {
      now += 5; rig.step(cal.pumpLevel(), cal.valveOpen(), 0.005f); cal.update(now, rig.p, true, rig.inMl);
      if (rig.p > 10.5f) rig.opv = 9.6f;
    }
    CHECK(cal.takeOpvToStore(bar) && bar > 9.5f && bar < 9.9f);
  }
  // the circuit emptied during the rest fills again, water through In, before the pressure rises (about 8 ml, seen 2026-12-22): the pressure
  // left over at the start is not a plateau
  {
    PressureCalibration cal; float in = 0.0f, bar = 0.0f; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV_SAVE, now, in);
    while (cal.active() && now < 30000) {
      now += 5; in += 0.0175f;
      const float p = now < 3000 ? 2.0f - now * 0.0005f : (now < 4000 ? 0.5f + (now - 3000) * 0.0091f : 9.6f);
      cal.update(now, p, true, in);
    }
    CHECK(cal.takeOpvToStore(bar) && fabsf(bar - 9.6f) < 0.01f);
  }
  // a series that does not reach its end: the reason, then the mean of the complete measurements
  {
    PressureCalibration cal; Rig rig; rig.r = 1.0e6f; uint32_t now = 0;   // (a blind basket, no leak) the pressure does not fall
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 3);
    const std::vector<std::string> lines = run(cal, rig, now, 120000);
    print(lines);
    CHECK(!cal.active() && has(lines, "CAL OPV 1/3: ") && has(lines, "CAL stopped: the pressure does not fall") && has(lines, ", 1 of 3 measurements"));
    CHECK(now >= PRESSURE_CAL_OPV_REST_MAX_MS && now < PRESSURE_CAL_OPV_REST_MAX_MS + PRESSURE_CAL_OPV_MAX_MS);
  }
  {
    PressureCalibration cal; Rig rig; rig.leak = 0.34f; uint32_t now = 0;   // the tank runs empty after the first one
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 5);
    while (cal.pumpLevel() > 0) { now += 5; rig.step(cal.pumpLevel(), false, 0.005f); cal.update(now, rig.p, true, rig.inMl); }
    rig.water = false;
    const std::vector<std::string> lines = run(cal, rig, now, 120000);
    CHECK(!cal.active() && has(lines, "CAL OPV 1/5: ") && has(lines, "no water") && has(lines, ", 1 of 5 measurements"));
  }
  {
    PressureCalibration cal; Rig rig; rig.leak = 0.1f; uint32_t now = 0;   // the OPV sticks: the limit holds for every measurement
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 5);
    while (cal.pumpLevel() > 0) { now += 5; rig.step(cal.pumpLevel(), false, 0.005f); cal.update(now, rig.p, true, rig.inMl); }
    rig.opv = 12.5f;
    const std::vector<std::string> lines = run(cal, rig, now, 120000);
    CHECK(!cal.active() && rig.p < PRESSURE_MAX_BAR && has(lines, "over 11.5 bar") && has(lines, ", 1 of 5 measurements"));
  }
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;   // stopped by hand, in the first one, then in a rest; a fault in a rest
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 5);
    run(cal, rig, now, 500);
    cal.abort("asked");
    CHECK(strcmp(cal.takeLine(), "CAL stopped: asked") == 0 && cal.takeLine() == nullptr);   // nothing complete: no mean
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl, 5);
    while (cal.pumpLevel() > 0) { now += 5; rig.step(cal.pumpLevel(), false, 0.005f); cal.update(now, rig.p, true, rig.inMl); }
    CHECK(cal.active() && cal.valveOpen());   // resting: still a step, the valve open
    cal.update(now + 5, 0.0f, false, rig.inMl);
    CHECK(!cal.active() && strstr(cal.takeLine(), "cannot be trusted") && strstr(cal.takeLine(), "1 of 5 measurements"));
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
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
    const std::vector<std::string> lines = run(cal, rig, now, 1000, false);
    CHECK(!cal.active() && has(lines, "cannot be trusted"));
  }
  {
    PressureCalibration cal; Rig rig; uint32_t now = 0;
    cal.start(PRESSURE_CAL_OPV, now, rig.inMl);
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
