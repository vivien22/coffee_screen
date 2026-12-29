// The rule of the scale on the ring (control/VerdictRule.h): real coffees of the machine, the limits to the unit, and what has no verdict.
//
//   test_verdict <file>      writes there coffees made at random and the verdict of each one: web/test_verdict.js then compares the rule of the journal page
//                            on them and on the real ones (test/run.sh does both)
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "src/core/control/VerdictRule.h"
#include "TestSupport.h"

typedef std::vector<uint8_t> Points;

struct Coffee {
  JournalEntry line = {};
  Points pressures, setpoints, pumps;

  Coffee() { line.reason = END_TARGET; }
  Verdict verdict() const { return verdictOf(line, pressures.data(), setpoints.data(), pumps.data(), (uint16_t)pressures.size()); }
  void add(int points, uint8_t pressure, uint8_t setpoint, uint8_t pump) {
    for (int i = 0; i < points; i++) { pressures.push_back(pressure); setpoints.push_back(setpoint); pumps.push_back(pump); }
  }
};

static const char *text(const Verdict &v) {
  static char said[40];
  static const char *const SPEEDS[] = {"none", "slow", "normal", "fast"};
  if (v.speed == Verdict::NONE) return "none";
  snprintf(said, sizeof said, "%s%s %u", SPEEDS[v.speed], v.lowPressure ? " low" : "", v.rateHundredths);
  return said;
}
static bool is(const Coffee &c, const char *wanted) {
  const std::string said = text(c.verdict());
  if (said != wanted) printf("  %s, not %s\n", said.c_str(), wanted);
  return said == wanted;
}

static Points series(const std::string &curve, const char *name) {
  Points values;
  const size_t at = curve.find(std::string("| ") + name + " ");
  if (at == std::string::npos) return values;
  const char *p = curve.c_str() + at + strlen(name) + 3;
  for (char *end; *p >= '0' && *p <= '9'; p = *end == ',' ? end + 1 : end) values.push_back((uint8_t)strtol(p, &end, 10));
  return values;
}

static Coffee real(int number) {
  std::string line, curve;
  FILE *f = fopen("test/reference/verdict_journal.txt", "r");
  CHECK(f != nullptr);
  static char buffer[4096];
  const std::string start = "#" + std::to_string(number) + " ";
  while (f && fgets(buffer, sizeof buffer, f)) {
    if (!strncmp(buffer, start.c_str(), start.size())) line = buffer;
    if (!strncmp(buffer, "CURVE ", 6) && !strncmp(buffer + 6, start.c_str(), start.size())) curve = buffer;
  }
  if (f) fclose(f);
  Coffee c;
  int seconds = 0, cup = 0, tenth = 0;
  CHECK(sscanf(strchr(line.c_str(), '|') + 1, "%d s", &seconds) == 1 && sscanf(strstr(line.c_str(), "cup ") + 4, "%d.%d", &cup, &tenth) == 2);
  c.line.reason = line.find(" TARGET ") != std::string::npos ? END_TARGET : END_USER;
  c.line.duration = (uint8_t)seconds;
  c.line.cupTenths = (uint16_t)(cup * 10 + tenth);
  c.pressures = series(curve, "pressure"); c.setpoints = series(curve, "setpoint"); c.pumps = series(curve, "pump");
  CHECK(c.pressures.size() > 50 && c.setpoints.size() == c.pressures.size() && c.pumps.size() == c.pressures.size());
  return c;
}

// 20 s from the first bar to the stop, the pump at that level, the pressure at that value
static Coffee simple(uint16_t cupTenths, uint8_t bar, uint8_t setpoint = 90, uint8_t pump = 100) {
  Coffee c;
  c.add(1, 0, setpoint, pump);
  c.add(41, bar, setpoint, pump);
  c.line.duration = 21;
  c.line.cupTenths = cupTenths;
  return c;
}

static uint8_t around(uint8_t limit) { return (uint8_t)(limit - 2 + rand() % 5); }

int main(int argc, char **argv) {
  CHECK(is(real(3), "normal 143") && is(real(4), "slow 88") && is(real(5), "fast low 283"));
  CHECK(is(real(255), "normal 126") && is(real(0), "none"));

  // the limits: under 1.0, over 1.9, to the tenth of a gram
  CHECK(is(simple(199, 90), "slow 100") && is(simple(200, 90), "normal 100") && is(simple(380, 90), "normal 190") && is(simple(381, 90), "fast 191"));
  // the pressure: more than 3 bar short, with the pump at its most
  CHECK(is(simple(300, 60), "normal 150") && is(simple(300, 59), "normal low 150") && is(simple(300, 59, 90, 98), "normal 150") && is(simple(180, 59), "slow low 90"));
  CHECK(is(simple(300, 59, 0), "normal 150"));   // nobody asked for a pressure
  { Coffee c = simple(300, 10); CHECK(is(c, "normal 150")); }   // (at 1 bar just, the puck may still fill)

  // no verdict
  CHECK(is(simple(99, 90), "none") && is(simple(100, 90), "slow 50") && is(simple(300, 9), "none"));
  { Coffee c = simple(300, 90); c.line.reason = END_USER; CHECK(is(c, "none")); c.line.reason = END_TIMER; CHECK(is(c, "normal 150")); }
  { const Coffee c = simple(300, 59);
    CHECK(verdictOf(c.line, nullptr, c.setpoints.data(), c.pumps.data(), 42).speed == Verdict::NONE);
    CHECK(verdictOf(c.line, c.pressures.data(), c.setpoints.data(), nullptr, 42).speed == Verdict::NONE);
    CHECK(verdictOf(c.line, c.pressures.data(), c.setpoints.data(), c.pumps.data(), 0).speed == Verdict::NONE);
    const Verdict v = verdictOf(c.line, c.pressures.data(), nullptr, c.pumps.data(), 42);
    CHECK(v.speed == Verdict::NORMAL && !v.lowPressure); }
  // a coffee longer than its curve: its duration is the one of the line
  { Coffee c; c.add(CURVE_SAMPLES, 90, 90, 60); c.line.duration = 110; c.line.cupTenths = 1095; CHECK(is(c, "normal 100")); c.line.cupTenths = 1094; CHECK(is(c, "slow 100")); }

  if (argc > 1) {
    FILE *f = fopen(argv[1], "w");
    CHECK(f != nullptr);
    int kinds[8] = {};
    for (int n = 0; n < 4000 && f; n++) {
      Coffee c;
      c.add(rand() % 8, rand() % 12, rand() % 2 ? 90 : 0, 100);   // it fills
      for (int part = 0; part < 4; part++) {
        const uint8_t asked = rand() % 4 ? 20 + rand() % 75 : around(20), slope = rand() % 3;
        const uint8_t pressure = rand() % 2 ? around(asked > 32 ? asked - 30 : 10) : 8 + rand() % 90, pump = rand() % 3 ? 100 : around(99);
        for (int i = rand() % 14; i > 0; i--) c.add(1, pressure, (uint8_t)(asked + (rand() % 3 ? 0 : i * slope / 4)), pump > 100 ? 100 : pump);
      }
      c.add(rand() % 9, 10, 0, around(5));
      if (c.pressures.empty()) continue;
      c.line.reason = rand() % 12 ? END_TARGET : END_USER;
      c.line.duration = (uint8_t)(c.pressures.size() / 2 + (rand() % 3 == 0 ? rand() % 10 : 0));
      // often just on a limit, for the length the curve seems to have
      const int points = (int)c.pressures.size() - rand() % 6;
      c.line.cupTenths = (uint16_t)max(0, rand() % 3 ? (rand() % 2 ? 5 * points : 19 * points / 2) + rand() % 3 - 1 : 90 + rand() % 500);
      const Verdict v = c.verdict();
      kinds[v.speed + 4 * v.lowPressure]++;
      fprintf(f, "#%d %s  ended in RUN  tgt 50 pre 0 wait 0 | %d s | in 90.0 out 9.0 net 81.0 loss 30.0 cup %d.%d | delay 0.40 | 90 -> 88 C\n", n, c.line.reason == END_TARGET ? "TARGET" : "USER",
              c.line.duration, c.line.cupTenths / 10, c.line.cupTenths % 10);
      std::string zeros, lists[3];
      const Points *const all[] = {&c.pressures, &c.pumps, &c.setpoints};
      for (size_t i = 0; i < c.pressures.size(); i++) {
        zeros += i ? ",0" : "0";
        for (int s = 0; s < 3; s++) lists[s] += (i ? "," : "") + std::to_string((*all[s])[i]);
      }
      fprintf(f, "CURVE #%d 500 ms %d | in %s | out %s | pressure %s | pump %s | setpoint %s\nVERDICT #%d %s\n", n, (int)c.pressures.size(), zeros.c_str(), zeros.c_str(), lists[0].c_str(),
              lists[1].c_str(), lists[2].c_str(), n, text(v));
    }
    if (f) fclose(f);
    for (int speed = Verdict::SLOW; speed <= Verdict::FAST; speed++) CHECK(kinds[speed] > 50 && kinds[speed + 4] > 50);
    CHECK(kinds[Verdict::NONE] > 50);
  }
  if (fails == 0) printf("test_verdict: ALL OK\n");
  return fails ? 1 : 0;
}
