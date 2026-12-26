// The count from 1 bar (volume/FlowVolume.h, PUCK_FULL_* in Config.h): without the scale, once the pressure says the puck is full, the
// cup is the water counted since then less the small loss of that count; without it, the water since the start less the loss.
// Simulated: 5 ml/s of In while the pump runs, the pressure jumps to 9 bar once `fullAt` ml went in.
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/control/ExtractionController.h"
#include <cstdio>
#include <cmath>
#include "TestSupport.h"
#include "MenuSettings.h"

#define PUMP pins[4]

struct Shot {
  FlowSensor f;
  CupCounter c;
  ExtractionController e;
  float fullAt = 50;       // ml: the pressure rises from there (a negative value: it never does)
  float spikeAt = -1;      // ml: a short spike there (200 ms)
  int spike = 0;
  float fellBack = 0;      // the largest drop of the number shown

  Shot() : c(f), e(4, 16, f, c) { e.begin(); c.setLossMl(47); c.setBarLossMl(4); t = 1000; }

  // Returns the water (In - Out) when the pump stopped
  float run(uint16_t target) {
    f.in = f.out = 0;
    e.start(t, menu(0, 0));
    int shown = 0;
    float atStop = -1;
    for (int i = 0; i < 12000 && (e.isActive() || e.settlePending()); i++) {
      const bool was = (PUMP == 1);
      t += 10;
      f.rate = 0;
      if (was) { f.in += 0.05f; f.rate = 300; }
      if (spikeAt >= 0 && f.in >= spikeAt) { spike = 20; spikeAt = -1; }
      const float bar = (fullAt >= 0 && f.in >= fullAt) || spike > 0 ? 9.0f : 0.1f;
      if (spike > 0) spike--;
      e.setPressure(bar, 0.0f, true);
      e.update(t, target);
      if (e.isActive() && (float)(shown - (int)e.volumeMl()) > fellBack) fellBack = (float)(shown - (int)e.volumeMl());
      shown = e.volumeMl();
      if (was && PUMP == 0 && atStop < 0) atStop = f.in;
    }
    return atStop;
  }
};

int main() {
  // ---- the puck is full at 50 ml: the pump stops at 50 + 4 + 60 (less the anticipation, 0.4 s x 5 ml/s)
  {
    Shot s;
    const float atStop = s.run(60);
    CHECK(s.c.countedFromPressure() && std::fabs(s.c.pressureOffsetMl() - 50.0f) < 0.2f);
    CHECK(std::fabs(atStop - 112.0f) < 0.3f);
    CHECK(std::fabs(s.e.loss() - 54.0f) < 0.2f);   // the journal: all that is not in the cup
    CHECK(s.fellBack == 0);
  }
  // ---- it fills later: the pump goes on as much longer, the cup is the same
  {
    Shot s;
    s.fullAt = 62;
    CHECK(std::fabs(s.run(60) - 124.0f) < 0.3f && s.fellBack == 0);
  }
  // ---- the pressure never rises: the count since the start, with its loss (60 + 47 - 2)
  {
    Shot s;
    s.fullAt = -1;
    CHECK(std::fabs(s.run(60) - 105.0f) < 0.3f);
    CHECK(!s.c.countedFromPressure() && s.e.loss() == 47.0f && s.fellBack == 0);
  }
  // ---- a spike shorter than PUCK_FULL_HOLD_MS is not the puck
  {
    Shot s;
    s.spikeAt = 30;
    s.run(60);
    CHECK(std::fabs(s.c.pressureOffsetMl() - 50.0f) < 0.2f);
  }
  // ---- a pressure there from the start: not before PUCK_FULL_MIN_ML
  {
    Shot s;
    s.fullAt = 0;
    s.run(60);
    CHECK(std::fabs(s.c.pressureOffsetMl() - PUCK_FULL_MIN_ML) < 0.2f);
  }
  // ---- the next extraction starts afresh
  {
    Shot s;
    s.run(60);
    s.fullAt = -1;
    s.run(60);
    CHECK(!s.c.countedFromPressure());
  }
  if (fails == 0) printf("test_bar_loss: ALL OK\n");
  return fails ? 1 : 0;
}
