// A flow held under a pressure limit, in every mode that holds a flow: while the limit holds the pump, the level of the flow does not climb
// behind it (PumpController::step(), decided by the user 2026-12-24), so the flow is not long over the one asked for when the puck opens. A
// limit that never acts changes nothing. PumpController against the made up pump, OPV and puck of test_held_flow.

#include <cstdio>
#include <math.h>
#include <vector>
#include "src/common/config/Config.h"
#include "src/core/pump/PumpController.h"
#include "TestSupport.h"

static const uint32_t PASS_MS = 50;

struct Water {
  PumpController pump{4, 16};
  float barPerMlS;              // the resistance of the puck
  float bar = 0, in = 0, out = 0, inMl = 0, netMl = 0;
  uint32_t now = 0, phaseAt = 0;
  std::vector<uint8_t> levels;  // of every pass

  explicit Water(float resistance) : barPerMlS(resistance) { pump.begin(); pump.newExtraction(); }

  PumpMeasures measures() const { return {bar, 0.0f, true, inMl, netMl, in - out, now}; }
  void begin(PumpCommand command) { phaseAt = now; pump.newPhase(); pump.beginRegulation(true, command, measures(), now); }

  void run(PumpCommand command, uint32_t ms, float opensPerS = 0.0f) {
    for (uint32_t end = now + ms; now < end;) {
      for (int i = 0; i < 5; i++) {   // steps of 10 ms: the pressure is fast
        const float drive = pump.level() > 42 ? (pump.level() - 42) / 58.0f : 0.0f;
        in = drive > 0.0f ? fmaxf(0.0f, 5.2f * powf(drive, 0.7f) * (1.0f - bar / (3.0f + 29.0f * drive))) : 0.0f;
        out = fminf(1.5f * bar, 0.53f + 0.156f * bar);
        bar = fmaxf(0.0f, bar + (in - out - bar / barPerMlS) * 0.01f / 0.35f);
        inMl += in * 0.01f;
        netMl += (in - out) * 0.01f;
        barPerMlS *= 1.0f - opensPerS * 0.01f;
      }
      now += PASS_MS;
      command.phaseMs = now - phaseAt;
      if (pump.stepDue(now)) pump.step(command, measures(), now);
      levels.push_back(pump.level());
    }
  }
};

// The phase starts (the default flow of "flow": -1 after a hold with a pause), then the puck tightens for 15 s and opens
struct Mode { const char *name; PumpMode mode; float flow; bool ofPump; };
static float worstOver(const Mode &m, float limitBar, float resistance, float tightens, float opens, std::vector<uint8_t> &levels) {
  Water w(resistance);
  if (m.mode == PUMP_HOLD_MEASURED_FLOW) {
    const PumpCommand hold = {PUMP_HOLD_PRESSURE, 6.0f, 0.0f, 0.0f, 0};
    w.begin(hold);
    w.run(hold, 3000);
    w.pump.stopPump();
    w.pump.beginRegulation(true, hold, w.measures(), w.now);
    w.run(hold, 5000);
  }
  const PumpCommand command = {m.mode, m.flow, limitBar, 0.0f, 0};
  w.begin(command);
  CHECK(m.mode != PUMP_HOLD_MEASURED_FLOW || !w.pump.previousHold().held());
  w.run(command, 8000);
  w.run(command, 15000, -tightens);
  const float asked = m.mode == PUMP_HOLD_FLOW ? m.flow : w.pump.constantFlow();
  CHECK(asked > 0.0f);
  float over = 0.0f;
  for (int i = 0; i < 900; i++) {
    w.run(command, PASS_MS, opens);
    over = fmaxf(over, (m.ofPump ? w.in : w.in - w.out) - asked);
  }
  levels = w.levels;
  return over;
}

int main() {
  const Mode MODES[] = {
    {"a flow of the pump", PUMP_HOLD_FLOW, 2.0f, true},
    {"the default flow of a held one", PUMP_HOLD_MEASURED_FLOW, 0.0f, true},
    {"a constant flow", PUMP_HOLD_CONSTANT_FLOW, 0.0f, false},
  };
  for (const Mode &m : MODES) {
    std::vector<uint8_t> limited, free;
    const float resistance = m.ofPump ? 40.0f : 10.0f;
    const float over = worstOver(m, 6.0f, resistance, m.ofPump ? 0.0f : 0.05f, 0.06f, limited);
    printf("%s, a fine puck that opens under the limit: at most %.2f ml/s over\n", m.name, over);
    CHECK(over < (m.ofPump ? 0.25f : 0.60f));   // 0.71 to 0.79 when the level climbs behind the limit

    // A coarse puck, a limit it never reaches: the levels are those without a limit, pass by pass
    worstOver(m, 11.0f, 2.0f, 0.0f, 0.03f, limited);
    worstOver(m, 0.0f, 2.0f, 0.0f, 0.03f, free);
    CHECK(limited == free);
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
