// The trace of the regulator of the boiler (console line t, the lines "T ...": console/ConsoleEvents.h): its text, when a line comes, that it never waits, never
// lands in the journal and never changes the regulation, and what it is for: its lines, given to a fresh BoilerControl, find the same power and the
// same unknown power again. The machine runs on a simulated boiler, with water.
#include "MachineRig.h"
#include <cmath>

struct Line { unsigned long ms; int steps, probe, setpoint, applied, asked, flow, flags, d, m; };
enum { RESTART = 1, HEAT = 2, WATER = 4, COOLDOWN = 8, SILENT = 16, FULL = 32 };

static std::vector<Line> linesIn(const std::string &text) {
  std::vector<Line> lines;
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(at, end - at);
    if (line.compare(0, 2, "T ") == 0) {
      Line l; char again[96];
      CHECK(sscanf(line.c_str(), "T %lu %d %d %d %d %d %d %d %d %d", &l.ms, &l.steps, &l.probe, &l.setpoint, &l.applied, &l.asked, &l.flow, &l.flags, &l.d, &l.m) == 10);
      snprintf(again, sizeof again, "T %lu %d %d %d %d %d %d %d %d %d", l.ms, l.steps, l.probe, l.setpoint, l.applied, l.asked, l.flow, l.flags, l.d, l.m);
      CHECK(line == again);   // whole, and nothing else on it
      lines.push_back(l);
    }
    at = end + 1;
  }
  return lines;
}

// ----- The machine on a boiler: element, block, slow mass and probe, as test_heater.cpp -----
struct Boiler {
  double e = 96, b = 96, s = 95, p = 96;
  void run(double dt, bool heating, double flow) {
    const double q = (e - b) * BoilerModel::ELEMENT_TO_BLOCK_W_PER_C, z = 2.4 * (b - s);
    e += dt * (1100.0 * heating - q) / 490.5;
    b += dt * (q - z - 0.62 * (b - 21) - BoilerModel::WATER_J_PER_ML_C * flow * (b - BoilerModel::INLET_C)) / 510.5;
    s += dt * z / 609; p += dt * (b - p) / 18;
  }
};

struct Rig {
  CoffeeMachine m;
  Boiler boiler;
  bool probeLost = false;         // out of range: the machine gives it up until its restart
  std::vector<bool> relay;        // after each pass
  std::vector<float> duty;
  std::vector<int> steps;         // the model steps of each pass, 0 = none
  std::vector<float> d;

  explicit Rig(const char *typed = "") {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    { SettingsStore st; st.load(); SAVE(st, preinfusion, 0); SAVE(st, preinfusionWait, 0); SAVE(st, volume, 30); }
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1; pins[PIN_HEATER_RELAY] = pins[PIN_PUMP_RELAY] = 0;
    encSet(1, 1); probeAt(96); Serial.in = typed; Serial.out.clear(); Serial.room = 1 << 20; t = 1000;
    m.begin();
  }
  void pass(int ms = 10) {
    const float rate = PUMPON ? 2.0f : 0.0f;
    FlowSensor &sensor = flowOf(m);
    sensor.rate = rate * 60; sensor.outRate = 0; sensor.in += rate * ms / 1000.0f;
    boiler.run(ms / 1000.0, HEATERON, rate);
    if (probeLost) rtdRegister = 0; else probeAt(boiler.p);
    t += ms; m.update();
    const BoilerStep *step = heaterOf(m).lastStep();
    relay.push_back(HEATERON); duty.push_back(dutyOf(heaterOf(m))); steps.push_back(step ? step->steps : 0); d.push_back(step ? step->unknownW : 0);
  }
  void run(double seconds) { for (int i = 0; i < seconds * 100; i++) pass(); }
};

// A long life of the boiler: rest, a coffee, a flush, late passes, the steaming mode and its cooldown, the probe silent, the standby, then
// the probe lost for good
static void life(Rig &r) {
  r.run(30);
  pressStart(r.m); CHECK(PUMPON); r.run(60); CHECK(!PUMPON);
  startFlush(r.m); r.run(40);
  r.pass(700); r.run(5); r.pass(2600); r.run(20);
  controlOf(r.m).steamSwitched(true); r.run(30); CHECK(isSteaming(r.m)); controlOf(r.m).steamSwitched(false); r.run(60); CHECK(!isSteaming(r.m));
  fakeProbe.config = 0; fakeProbe.deaf = true; r.run(3); fakeProbe.deaf = false; r.run(20);   // not read for a time
  forceStandby(r.m); r.run(10); wake(r.m); r.run(30);
  r.probeLost = true; r.run(3);
}

// What the PC does with the lines: the largest differences with the machine, from the line `from` on
struct Replay { int asked = 0, d = 0, m = 0; };
static Replay replay(const std::vector<Line> &lines, size_t from = 0, bool started = true) {
  BoilerControl control; Replay worst;
  CHECK(!started || (lines[0].flags & RESTART));
  for (size_t i = 0; i < lines.size(); i++) {
    const Line &l = lines[i];
    if (l.flags & RESTART) control.restart();
    control.setSetpoint(l.setpoint / 100.0f);
    float asked = 0;
    for (int k = 0; k < l.steps; k++) asked = control.step(l.probe / 100.0f, l.flow / 1000.0f, l.applied / 1000.0f, l.flags & WATER, l.flags & COOLDOWN, !(l.flags & SILENT));
    if (i < from) continue;
    worst.asked = max(worst.asked, abs((int)lroundf(asked * 1000) - l.asked));
    worst.d = max(worst.d, abs((int)lroundf(control.unknownW() * 10) - l.d));
    worst.m = max(worst.m, abs((int)lroundf(control.shareW() * 10) - l.m));
  }
  return worst;
}

static void text() {
  char line[SAMPLE_LINE_SIZE];
  BoilerStep s = {812300, 1, 96.934f, 98.0f, 0.4121f, 0.3849f, 1.8404f, false, true, true, false, false, false, -23.06f, 8.74f};
  boilerLine(line, s); CHECK(std::string(line) == "T 812300 1 9693 9800 412 385 1840 6 -231 87");
  s.restarted = s.cooldown = s.probeSilent = s.fullPower = true; s.heatAllowed = s.heatWater = false; s.steps = 3;
  boilerLine(line, s); CHECK(std::string(line) == "T 812300 3 9693 9800 412 385 1840 57 -231 87");
  s = {4294967295UL, 255, 250, 250, 1, 1, 100, true, true, true, true, true, true, -400, -90};
  boilerLine(line, s); CHECK(strlen(line) <= 80);   // what the bridge takes (SampleSplit::LINE_SIZE)
}

static void command() {
  Rig r; r.run(3); CHECK(linesIn(Serial.out).empty());   // off at the start
  const char *lines[][2] = {{"t\n", "TRACE off\n"}, {"t 1\n", "TRACE on\n"}, {"t\n", "TRACE on\n"}, {"t 2\n", "ERR "}, {"t on\n", "ERR "}, {"t 11\n", "ERR "}, {"T 1\n", "TRACE on\n"}, {"t 0\n", "TRACE off\n"}, {"t\n", "TRACE off\n"}};
  for (auto &l : lines) {
    Serial.out.clear(); Serial.in = l[0]; r.pass();
    std::string answer = Serial.out;
    if (answer.compare(0, 2, "T ") == 0) answer.erase(0, answer.find('\n') + 1);
    CHECK(answer.compare(0, strlen(l[1]), l[1]) == 0);
  }
  Serial.out.clear(); r.run(3); CHECK(linesIn(Serial.out).empty());
  // during a coffee too, and gone with the restart
  EEPROM.blockOps = 0; pressStart(r.m); r.run(2); const int blocks = EEPROM.blockOps; Serial.out.clear(); Serial.in = "t 1\n"; r.run(2);
  CHECK(PUMPON && Serial.out.find("TRACE on\n") != std::string::npos && linesIn(Serial.out).size() >= 7 && EEPROM.blockOps == blocks);
  printf("command: ok\n");
}

static void sameRegulation() {
  Rig on("t 1\n"); life(on);
  const std::string said = Serial.out;
  Rig off; life(off);
  CHECK(linesIn(Serial.out).empty());
  CHECK(on.relay == off.relay && on.steps == off.steps && on.duty == off.duty && on.d == off.d);

  // one line per step that was made, in its order
  const std::vector<Line> lines = linesIn(said);
  size_t next = 0;
  for (size_t i = 0; i < on.steps.size(); i++) {
    if (on.steps[i] == 0) continue;
    CHECK(next < lines.size());
    if (next >= lines.size()) return;
    CHECK(lines[next].steps == on.steps[i] && lines[next].asked == lroundf(on.duty[i] * 1000));
    next++;
  }
  CHECK(next == lines.size() && lines.size() > 1000);

  // every state was gone through
  int restarts = 0, seen = 0, late = 0, cutWater = 0, noHeat = 0;
  for (const Line &l : lines) {
    restarts += l.flags & RESTART; seen |= l.flags; late += l.steps > 1;
    cutWater += !(l.flags & WATER); noHeat += !(l.flags & HEAT);
  }
  CHECK(restarts == 2 && (lines[0].flags & RESTART));   // the start, 2.6 s without a pass
  printf("%u lines, %d restarts, flags seen %d, %d late, %d with the water ending, %d without heat\n", (unsigned)lines.size(), restarts, seen, late, cutWater, noHeat);
  CHECK((seen & COOLDOWN) && (seen & FULL) && (seen & SILENT) && late >= 1 && cutWater > 0 && noHeat > 0);

  // The purpose: the same power and the same d, from the lines alone
  const Replay worst = replay(lines);
  printf("replay of %u lines: asked within %d per mille, d within %.1f W, m within %.1f W per ml/s\n", (unsigned)lines.size(), worst.asked, worst.d / 10.0, worst.m / 10.0);
  CHECK(worst.asked <= 3 && worst.d <= 3 && worst.m <= 3);

  // Turned on later, the state the observer had is not in the lines: a replay that starts from the probe joins it after a while
  std::vector<Line> later;
  for (const Line &l : lines) if (l.ms >= lines[0].ms + 100000 && l.ms < lines[0].ms + 135000) later.push_back(l);
  CHECK(!later.empty() && !(later[0].flags & RESTART));
  const Replay at0 = replay(later, 0, false), at30 = replay(later, 120, false);
  printf("started 100 s late: asked off by %d per mille at worst, by %d after 30 s\n", at0.asked, at30.asked);
}

// The reader stalls: no line, no wait, none of a part; the next one says that the model restarted meanwhile
static void neverWaits() {
  Rig r("t 1\n"); r.run(5); Serial.out.clear();
  Serial.room = 0; stubMillisStep = 0;
  r.pass(2600);   // the model starts again
  for (int i = 0; i < 500; i++) { const unsigned long at = t; r.pass(); CHECK(t - at <= 20); }   // (asked once, the stub counts 10 ms: no more)
  CHECK(Serial.out.empty());
  Serial.room = 20; r.run(1); CHECK(Serial.out.empty());   // not enough for a line: nothing of it
  Serial.room = 1 << 20; r.run(2);
  const std::vector<Line> lines = linesIn(Serial.out);
  CHECK(lines.size() >= 7 && Serial.out[0] == 'T' && (lines[0].flags & RESTART));
  for (size_t i = 1; i < lines.size(); i++) CHECK(!(lines[i].flags & RESTART) && lines[i].ms - lines[i - 1].ms <= 300);
  // off and on again: what was lost before is not said
  Serial.room = 0; r.pass(2600); r.run(2); Serial.room = 1 << 20;
  Serial.in = "t 0\n"; r.run(1); Serial.out.clear(); Serial.in = "t 1\n"; r.run(1);
  CHECK(linesIn(Serial.out).size() >= 3 && !(linesIn(Serial.out)[0].flags & RESTART));
  printf("never waits: ok\n");
}

// The journal goes out over many passes: no line of the trace inside it, and the trace goes on after it
static void notInTheJournal() {
  Rig r("t 1\n"); r.run(5); pressStart(r.m); r.run(60);
  Serial.out.clear(); Serial.in = "j"; Serial.room = 20; r.pass();
  for (int i = 0; i < 20000 && consoleOf(r.m).sendingJournal(); i++) r.pass();
  Serial.room = 1 << 20; r.run(2);
  const size_t begin = Serial.out.find("JOURNAL"), end = Serial.out.find("END\n");
  CHECK(begin != std::string::npos && end != std::string::npos && end > begin + 300);
  CHECK(linesIn(Serial.out.substr(begin, end - begin)).empty() && linesIn(Serial.out.substr(end)).size() >= 7);
  printf("not in the journal: ok\n");
}

int main() {
  SPI.hook = answer;
  text(); command(); sameRegulation(); neverWaits(); notInTheJournal();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
