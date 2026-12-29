// "Adaptive" to its end against a made up puck and OPV: the flow through the puck (In - Out) at the end of the hold at 9 bar is held in
// the last phase ("flow": -1, decided by the user 2026-12-24). The cases of the measure itself are in test_pump_controller.

#include <cstdio>
#include <math.h>
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/control/ExtractionController.h"
#include "TestSupport.h"

static const uint8_t ADAPTIVE = 0;      // its place in the menu
static const uint8_t HOLD = 3, LAST = 4;
static const uint16_t FAR_ML = 500;     // a target out of reach
static const uint32_t PASS_MS = 10;

struct Coffee {
  FlowSensor f;
  CupCounter cup;
  ExtractionController e;
  ShotProfile profile;

  float barPerMlS;        // the resistance of the puck
  float erosionPerS = 0;  // the part of it lost each second in the last phase
  float opv = 1;          // how much more the OPV lets back
  bool water = true;
  float bar = 0, in = 0, out = 0;   // now: bar, ml/s
  float windowIn = 0, windowOut = 0;
  uint32_t windowMs = 0;

  explicit Coffee(float resistance) : cup(f), e(4, 16, f, cup), profile(profileAt(ADAPTIVE)), barPerMlS(resistance) { e.begin(); }

  void start() { t = 0; e.setPressure(0.0f, 0.0f, true); e.startProfile(0, profile); }

  // The pump of docs/calibration (5.2 ml/s against nothing, less against the pressure), an OPV that lets water back from the first bar
  void flow() {
    const float seconds = PASS_MS / 1000.0f;
    const float drive = water && e.pumpLevel() > 42 ? (e.pumpLevel() - 42) / 58.0f : 0.0f;
    in = drive > 0.0f ? fmaxf(0.0f, 5.2f * powf(drive, 0.7f) * (1.0f - bar / (3.0f + 29.0f * drive))) : 0.0f;
    out = opv * fminf(1.5f * bar, 0.53f + 0.156f * bar);
    bar = fmaxf(0.0f, bar + (in - out - bar / barPerMlS) * seconds / 0.35f);
    if (e.phaseIndex() == LAST) barPerMlS *= 1.0f - erosionPerS * seconds;

    // The sensors: volumes and rates every FLOW_UPDATE_MS
    windowIn += in * seconds;
    windowOut += out * seconds;
    windowMs += PASS_MS;
    if (windowMs >= FLOW_UPDATE_MS) {
      f.in += windowIn;
      f.out += windowOut;
      f.rate = windowIn * 60000.0f / windowMs;
      f.outRate = windowOut * 60000.0f / windowMs;
      windowIn = windowOut = 0.0f;
      windowMs = 0;
    }
  }

  void pass() {
    t += PASS_MS;
    flow();
    e.setPressure(bar, 0.0f, true);
    e.update(t, FAR_ML);
  }
  void run(uint32_t ms) { for (uint32_t end = t + ms; t < end;) pass(); }
  void runToPhase(uint8_t phase) { while (e.isActive() && !e.paused() && e.phaseIndex() < phase) pass(); }
  void runToPause() { for (int i = 0; i < 3000 && !e.paused(); i++) pass(); }
};

int main() {
  // ---- a fine grind whose puck gives way: In - Out stays what it was at the end of the hold, the pressure and In fall
  {
    Coffee c(8.0f);
    c.erosionPerS = 0.03f;
    c.start();
    c.runToPhase(LAST);
    const float flowOfHold = c.in - c.out, barOfHold = c.bar, inOfHold = c.in, held = c.e.pumpSetpoint(t);
    CHECK(c.e.previousHold().held() && c.e.heldFlowCount() == 1);
    CHECK(fabsf(held - flowOfHold) < 0.08f && held > HELD_FLOW_MIN_ML_PER_S);

    float lowest = 99, highest = 0;
    c.run(5000);
    for (int s = 0; s < 40; s++) {
      c.run(1000);
      lowest = fminf(lowest, c.in - c.out);
      highest = fmaxf(highest, c.in - c.out);
    }
    printf("fine grind: held %.2f ml/s, then In - Out %.2f to %.2f; %.1f -> %.1f bar, In %.2f -> %.2f\n", held, lowest, highest, barOfHold, c.bar,
           inOfHold, c.in);
    CHECK(c.e.isActive() && c.e.pumpSetpoint(t) == held);
    CHECK(lowest > held - 0.15f && highest < held + 0.25f);   // 0.25: the user's choice 2026-12-24 (0.199 with the floor at 45 %, 0.2004 at 42 %)
    CHECK(c.bar < barOfHold - 3.0f && c.in < inOfHold - 0.4f);

    // ---- a pause here (the tank empty): the same flow is held after it, and taken only once
    c.water = false;
    c.runToPause();
    CHECK(c.e.paused());
    c.water = true;
    t += 20000;
    c.e.resume(t);
    CHECK(c.e.pumpSetpoint(t) == held && c.e.heldFlowCount() == 1);
    c.run(10000);
    CHECK(c.e.pumpSetpoint(t) == held && fabsf(c.in - c.out - held) < 0.2f);
  }

  // ---- a puck measured before it opens (0.45 ml/s at 9 bar, as the coffee #9 of 2026-12-29): the 9 bar stay until it lets the lowest flow through, then this flow is held
  {
    Coffee c(20.0f);
    c.erosionPerS = 0.06f;
    c.start();
    c.runToPhase(LAST);
    CHECK(c.e.previousHold().held() && c.in - c.out < 0.6f && c.e.pumpSetpoint(t) == HELD_FLOW_MIN_ML_PER_S);
    c.run(5000);
    CHECK(c.bar > 8.0f && c.bar < 9.8f && c.in - c.out < 0.9f * HELD_FLOW_MIN_ML_PER_S);
    c.run(25000);
    printf("puck that opens: In - Out %.2f at %.1f bar\n", c.in - c.out, c.bar);
    CHECK(c.bar < 6.0f && fabsf(c.in - c.out - HELD_FLOW_MIN_ML_PER_S) < 0.25f);
  }

  // ---- a choked puck: the lowest flow, and the pressure limit of the phase holds
  {
    Coffee c(100.0f);
    c.start();
    c.runToPhase(LAST);
    CHECK(c.e.previousHold().held() && c.e.pumpSetpoint(t) == HELD_FLOW_MIN_ML_PER_S);
    for (int i = 0; i < 3000; i++) {
      c.pass();
      CHECK(c.bar < 9.8f && !c.e.paused());
    }
    // settled: the level stays put (no hunting of the pressure term)
    int low = 100, high = 0;
    float barLow = 99, barHigh = 0;
    for (int i = 0; i < 1500; i++) {
      c.pass();
      low = c.e.pumpLevel() < low ? c.e.pumpLevel() : low;
      high = c.e.pumpLevel() > high ? c.e.pumpLevel() : high;
      barLow = fminf(barLow, c.bar);
      barHigh = fmaxf(barHigh, c.bar);
    }
    printf("choked puck: level %d to %d %%, %.2f to %.2f bar, In - Out %.2f\n", low, high, barLow, barHigh, c.in - c.out);
    CHECK(high - low <= 2 && barHigh - barLow < 0.5f);
  }

  // ---- a puck that tightens for 15 s, or is choked, then opens: the pressure limit held the pump meanwhile, and the level of the flow did
  //      not climb behind it. Else the flow goes 0.37 and 0.49 ml/s over the one held
  {
    struct { float resistance, tightensPerS, opensPerS, most; } PUCKS[] = {{12.0f, 0.02f, 0.03f, 0.28f}, {40.0f, 0.0f, 0.05f, 0.38f}};
    for (const auto &puck : PUCKS) {
      Coffee c(puck.resistance);
      c.start();
      c.runToPhase(LAST);
      const float held = c.e.pumpSetpoint(t);
      CHECK(c.e.previousHold().held());
      c.erosionPerS = -puck.tightensPerS;
      c.run(15000);
      CHECK(c.bar > 8.7f && c.in - c.out < held - 0.05f);   // at the limit of the pressure, under the flow held
      c.erosionPerS = puck.opensPerS;
      float over = 0;
      for (int i = 0; i < 4500; i++) {
        c.pass();
        over = fmaxf(over, c.in - c.out - held);
      }
      printf("the puck opens after the limit: held %.2f ml/s, at most %.2f over it, %.1f bar\n", held, over, c.bar);
      CHECK(over < puck.most && c.bar < 6.0f && !c.e.paused());
    }
  }

  // ---- a puck that opens fast: the level follows the pressure down (HELD_FLOW_PERCENT_PER_BAR), the flow hardly goes over the one held
  {
    Coffee c(12.0f);
    c.start();
    c.runToPhase(LAST);
    const float held = c.e.pumpSetpoint(t);
    c.erosionPerS = 0.15f;
    float over = 0;
    for (int i = 0; i < 1200; i++) {
      c.pass();
      if (i == 600) c.erosionPerS = 0.0f;   // open: 2.5 times less resistance after 6 s
      over = fmaxf(over, c.in - c.out - held);
    }
    printf("the puck opens fast: held %.2f ml/s, at most %.2f over it, %.1f bar\n", held, over, c.bar);
    CHECK(over < 0.30f);   // 0.22 with the term, 0.45 without
  }

  // ---- nothing goes through the puck and the OPV lets a little more back than at the end of the hold (coffee #8 of 2026-12-29): In - Out goes
  //      down. The pump climbs back to the pressure limit, it does not follow the pressure down until the no-flow safety pauses it
  for (float opv : {1.1f, 1.3f}) {
    Coffee c(10000.0f);
    c.start();
    c.runToPhase(LAST);
    CHECK(c.e.previousHold().held());
    c.opv = opv;
    float lowest = 99, highest = 0;
    for (int i = 0; i < 4000; i++) {
      c.pass();
      lowest = fminf(lowest, c.bar);
      highest = fmaxf(highest, c.bar);
    }
    printf("nothing through the puck, the OPV gives %.1f times more back: %.1f to %.1f bar, %.1f at the end\n", opv, lowest, highest, c.bar);
    CHECK(!c.e.paused() && fabsf(c.bar - 9.0f) < 0.3f && lowest > 6.0f && highest < 10.0f);
  }

  // ---- a coarse grind: the pump cannot hold 9 bar, 2.2 ml/s of the PUMP are held, as before
  {
    Coffee c(1.5f);
    c.start();
    c.runToPhase(LAST);
    CHECK(!c.e.previousHold().held() && c.e.pumpSetpoint(t) == HELD_FLOW_DEFAULT_ML_PER_S);
    c.run(30000);
    printf("coarse grind: In %.2f, In - Out %.2f\n", c.in, c.in - c.out);
    CHECK(fabsf(c.in - HELD_FLOW_DEFAULT_ML_PER_S) < 0.1f && c.out > 0.4f);
  }

  // ---- a pause during the hold: what it measured is not the puck, the default flow
  {
    Coffee c(12.0f);
    c.profile.phases[HOLD].durationSeconds = 20;   // (in 5 s the lack of water is not even seen before its end)
    c.start();
    c.runToPhase(HOLD);
    c.water = false;
    c.runToPause();
    CHECK(c.e.paused() && c.e.phaseIndex() == HOLD);
    c.water = true;
    c.e.resume(t);
    c.runToPhase(LAST);
    CHECK(c.bar > 8.5f && c.e.previousHold().interrupted() && c.e.pumpSetpoint(t) == HELD_FLOW_DEFAULT_ML_PER_S);
  }

  // ---- the next extraction measures its own
  {
    Coffee c(12.0f);
    c.start();
    c.runToPhase(LAST);
    const float first = c.e.pumpSetpoint(t);
    c.e.stop(EXTRACTION_IDLE);
    c.barPerMlS = 7.0f;
    c.bar = 0;
    c.e.startProfile(t, c.profile);
    CHECK(!c.e.previousHold().held());
    c.runToPhase(LAST);
    CHECK(c.e.pumpSetpoint(t) > first + 0.2f && c.e.heldFlowCount() == 2);
  }

  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
