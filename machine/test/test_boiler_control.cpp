// BoilerControl against the Python it was ported from (tools/mpc/control.py): the traces of test/reference (tools/mpc/export_firmware.py)
// are played step by step, the power must be the same. Tolerance 0.001 of the full power: the relay window of 1000 ms has steps of 0.001,
// a smaller difference never reaches the relay. float against double gives 0.00005 and the rounding of the traces nothing (the Python
// was given the rounded values), so a wrong gain, sign or delay of one step does not pass.
// With DELAYED (test_boiler_control_delay.cpp): a boiler whose heat has a dead time, which the nominal one does not have.
#ifdef DELAYED
#include "reference/BoilerModelDelayed.h"
#endif
#include "src/core/boiler/BoilerControl.cpp"
#include <cstdio>
#include <cmath>
#include "TestSupport.h"
#include "BoilerControlTestAccess.h"   // unknownW(), shareW(), waterMl(): what the observer has learned

static const float TOLERANCE = 0.001f;

// Returns the number of steps played. late: the flow arrives one step later (to check that the comparison sees it)
static int play(const char *name, float &worst, bool late = false) {
  char path[80], line[160];
  snprintf(path, sizeof path, "test/reference/%s.csv", name);
  FILE *f = fopen(path, "r");
  if (!f) { printf("%s missing\n", path); return 0; }
  BoilerControl c;
  int steps = 0;
  float before = 0.0f;
  worst = 0.0f;
  while (fgets(line, sizeof line, f)) {
    float setpoint, probe, flow, applied, duty; int water, cooldown;
    if (line[0] == '#' || sscanf(line, "%f,%f,%f,%f,%d,%d,%f", &setpoint, &probe, &flow, &applied, &water, &cooldown, &duty) != 7) continue;
    c.setSetpoint(setpoint);
    const float got = c.step(probe, late ? before : flow, applied, water != 0, cooldown != 0);
    before = flow;
    worst = fmaxf(worst, fabsf(got - duty));
    steps++;
  }
  fclose(f);
  printf("%s: %d steps, worst difference %.6f\n", name, steps, worst);
  return steps;
}

int main() {
  float worst;
#ifdef DELAYED
  CHECK(BoilerModel::HEAT_DELAY_STEPS > 0);
  CHECK(play("delayed_coffee", worst) > 900 && worst < TOLERANCE);
#else
  CHECK(play("cold_start", worst) > 1000 && worst < TOLERANCE);
  CHECK(play("blank_shot", worst) > 900 && worst < TOLERANCE);
  CHECK(play("steam", worst) > 2000 && worst < TOLERANCE);       // setpoint changes, steam drawn, 100 s of cooldown without heat
  CHECK(play("coffee", worst) > 900 && worst < TOLERANCE);
  CHECK(play("coffee", worst, true) > 900 && worst > TOLERANCE);

  // The limits: far under the setpoint full power, far over it nothing
  { BoilerControl c; c.setSetpoint(95); CHECK(c.step(20, 0, 0, true) == 1.0f); }
  { BoilerControl c; c.setSetpoint(95); CHECK(c.step(140, 0, 0, true) == 0.0f); }
  // At the setpoint, at rest: the losses (46 W at 95 C) and the element to warm up, and more for water, unless it is ending
  { BoilerControl a, b, e; a.setSetpoint(95); b.setSetpoint(95); e.setSetpoint(95);
    const float rest = a.step(95, 0, 0, true), water = b.step(95, 2, 0, true), ending = e.step(95, 2, 0, false);
    CHECK(rest > 0.03f && rest < 0.2f && water > rest + 0.1f && fabsf(ending - rest) < 0.001f); }
  // A value that is not a number gives no heat and is forgotten
  { BoilerControl c; c.setSetpoint(95); c.step(95, 0, 0, true); CHECK(c.step(NAN, 0, 0, true) == 0.0f);
    const float after = c.step(95, 0, 0, true); CHECK(after > 0.03f && after < 0.2f); }
  // A water that takes more heat than the model says (35 s at 5 ml/s, the probe falls by 14 C): what is learned goes to the water and d keeps
  // nothing of it. The same water in a cooldown: d takes it. The next water starts afresh
  { BoilerControl a, b; a.setSetpoint(95); b.setSetpoint(95);
    for (int i = 0; i < 140; i++) { const float probe = 95 - 14 * i / 140.0f; a.step(probe, 5, 1, true); b.step(probe, 5, 1, true, true); }
    printf("after a cold water: d %.0f W and %.1f W per ml/s, d %.0f W in a cooldown\n", unknownW(a), shareW(a), unknownW(b));
    CHECK(unknownW(a) == 0 && shareW(a) < -10 && unknownW(b) < -100 && shareW(b) == 0);
    for (int i = 0; i < 100; i++) a.step(85, 0, 0, true);
    a.step(85, 5, 0, true); CHECK(shareW(a) == 0 && waterMl(a) < 2); }
  // restart(): as new
  { BoilerControl c, n; c.setSetpoint(95); n.setSetpoint(95); for (int i = 0; i < 50; i++) c.step(80, 3, 1, true);
    c.restart(); bool same = true; for (int i = 0; i < 50; i++) same &= c.step(90, i % 2, 0, true) == n.step(90, i % 2, 0, true); CHECK(same); }
#endif
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
