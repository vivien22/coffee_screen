// The first drop without the scale (volume/FirstDrop.h, asked by the user 2026-12-19): the detector alone, the rule that says which
// profiles use it (ShotProfile::countsFirstDrop(), read from the phases), whole extractions counted from 1 bar with the mock flow sensor,
// and the place of the learned values in the EEPROM.
#include <cstdio>
#include <cmath>
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/core/volume/FirstDrop.h"
#include "src/common/model/ShotProfile.h"
#include "src/common/model/Profiles.h"
#include "src/core/control/ExtractionController.h"
#include "src/core/storage/SettingsStore.h"
#include "src/core/storage/BootLog.h"
#include "src/core/storage/Journal.h"
#include "TestSupport.h"
#include "MenuSettings.h"
#include "ConstantFlowProfile.h"

#define PUMP pins[4]

static bool near(float a, float b, float tolerance = 0.05f) { return std::fabs(a - b) <= tolerance; }

// The profile of the list with this id (Profiles.h)
static const ShotProfile *profileWithId(const char *id) {
  for (uint8_t i = 0; i < sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0]); i++) {
    if (strcmp(PROFILE_LIST[i]->id, id) == 0) {
      return PROFILE_LIST[i];
    }
  }
  return 0;
}

// As test_bar_loss: 5 ml/s of In while the pump runs, the pressure jumps to 9 bar once `fullAt` ml went in. Returns In at the stop.
struct Shot {
  FlowSensor f;
  CupCounter c;
  ExtractionController e;
  float fullAt = 50;

  Shot() : c(f), e(4, 16, f, c) { e.begin(); c.setLossMl(47); c.setBarLossMl(4); t = 1000; }

  float run(uint16_t target, float delaySeconds, float typicalMl) {
    f.in = f.out = 0;
    c.firstDrop().setLearned(delaySeconds, typicalMl);
    e.start(t, menu(0, 0));   // no pre-infusion, no wait: the pump runs in every phase, a volume target
    float atStop = -1;
    for (int i = 0; i < 12000 && (e.isActive() || e.settlePending()); i++) {
      const bool was = (PUMP == 1);
      t += 10;
      f.rate = 0;
      if (was) { f.in += 0.05f; f.rate = 300; }
      e.setPressure(fullAt >= 0 && f.in >= fullAt ? 9.0f : 0.1f, 0.0f, true);
      e.update(t, target);
      if (was && PUMP == 0 && atStop < 0) atStop = f.in;
    }
    return atStop;
  }
};

int main() {
  // ---- the detector alone: armed at 1 bar (t 10 s, 30 ml), the drop 4 s later
  {
    FirstDrop d;
    d.setLearned(4.0f, 15.0f);
    d.begin();
    d.tick(9000, 25.0f);
    CHECK(!d.armed() && !d.dropped() && d.correctionMl() == 0.0f);
    d.arm(10000, 30.0f);
    d.arm(11000, 35.0f);                              // once only
    d.tick(13900, 40.0f);
    CHECK(d.armed() && !d.dropped());
    d.tick(14000, 42.0f);
    CHECK(d.dropped() && near(d.volumeMl(), 12.0f));
    CHECK(near(d.correctionMl(), 3.0f));              // 3 ml less in the puck than usual: 3 more in the cup
    d.tick(15000, 50.0f);
    CHECK(near(d.volumeMl(), 12.0f));                 // kept
  }
  {
    FirstDrop d;                                      // nothing learned: no drop, no correction
    d.begin();
    d.arm(10000, 30.0f);
    d.tick(30000, 80.0f);
    CHECK(!d.dropped() && d.correctionMl() == 0.0f && !d.learned());
  }
  {
    FirstDrop d;                                      // the correction is bounded
    d.setLearned(1.0f, 40.0f);
    d.begin();
    d.arm(0, 0.0f);
    d.tick(1000, 5.0f);
    CHECK(near(d.correctionMl(), FIRST_DROP_CORRECTION_MAX_ML));
  }
  {
    FirstDrop d;                                      // a puck that takes more than usual: the cup waits, it never goes back
    d.setLearned(4.0f, 15.0f);
    d.begin();
    d.arm(10000, 30.0f);
    d.tick(11000, 40.0f);
    CHECK(d.correctionMl() == 0.0f);                  // 10 ml so far, under the typical 15
    d.tick(12000, 48.0f);
    CHECK(near(d.correctionMl(), -3.0f));             // 18 ml: the 3 over it are not in the cup (48 - 30 - 3 = 15)
    d.tick(13000, 51.0f);
    CHECK(near(d.correctionMl(), -6.0f));             // the cup stays at 15
    d.tick(14000, 52.0f);
    CHECK(d.dropped() && near(d.correctionMl(), -7.0f));   // at the drop: the same value as before it, no step
    d.tick(15000, 60.0f);
    CHECK(near(d.correctionMl(), -7.0f));             // kept: the cup grows again
  }

  // ---- the scale: the weight must stay over the threshold; the first learning takes the values as they are
  {
    FirstDrop d;
    d.begin();
    d.arm(8000, 40.0f);
    d.weigh(17000, 0.4f, 58.0f);                      // a touch of the cup...
    d.weigh(18000, 0.0f, 59.0f);                      // ...gone
    d.weigh(18500, 0.4f, 60.0f);                      // the drop
    d.weigh(21000, 1.0f, 64.0f);
    float seconds, ml;
    CHECK(!d.weighedDrop(seconds, ml));               // not yet held 3 s
    d.weigh(21500, 1.5f, 65.0f);
    CHECK(d.weighedDrop(seconds, ml) && near(seconds, 10.5f) && near(ml, 20.0f));
    CHECK(d.learn(true) && near(d.delaySeconds(), 10.5f) && near(d.typicalMl(), 20.0f));
  }
  {
    FirstDrop d;                                      // learned: FIRST_DROP_GAIN of the difference, the volume of the delay found
    d.setLearned(10.0f, 20.0f);
    d.begin();
    d.arm(8000, 40.0f);
    d.tick(18000, 64.0f);                             // 24 ml at the learned delay
    d.weigh(20000, 0.5f, 70.0f);                      // the scale: 12 s after 1 bar
    d.weigh(23000, 2.0f, 75.0f);
    CHECK(d.learn(true));
    CHECK(near(d.delaySeconds(), 10.0f + FIRST_DROP_GAIN * 2.0f));
    CHECK(near(d.typicalMl(), 20.0f + FIRST_DROP_GAIN * 4.0f));
  }
  {
    FirstDrop d;                                      // a weight in CAL: only the typical water, and only once a delay is known
    d.begin();
    d.arm(0, 0.0f);
    CHECK(!d.learn(false) && !d.learned());
    d.setLearned(2.0f, 10.0f);
    d.begin();
    d.arm(0, 0.0f);
    d.tick(2000, 14.0f);
    CHECK(d.learn(false) && near(d.delaySeconds(), 2.0f) && near(d.typicalMl(), 10.0f + FIRST_DROP_GAIN * 4.0f));
  }
  {
    FirstDrop d;                                      // a drop on the scale before 1 bar teaches nothing
    d.begin();
    d.weigh(5000, 1.0f, 20.0f);
    d.weigh(9000, 2.0f, 30.0f);
    d.arm(10000, 35.0f);
    float seconds, ml;
    CHECK(!d.weighedDrop(seconds, ml) && !d.learn(true));
  }

  // ---- which profiles: read from the phases as they run
  {
    CHECK(profileWithId("adaptive")->countsFirstDrop());           // the pump runs in every phase, a volume target
    CHECK(!profileWithId("bloom")->countsFirstDrop());          // a soak with the pump off
    CHECK(!profileWithId("manual")->countsFirstDrop());         // no volume target
    CHECK(!profileWithId("time")->countsFirstDrop());
    const ShotProfile &ascaso = *profileWithId("current_auto");
    CHECK(!makeMenuProfile(ascaso, menu(10, 5, 0.0f)).countsFirstDrop());   // the wait of the menu: pump off
    CHECK(makeMenuProfile(ascaso, menu(10, 0, 0.0f)).countsFirstDrop());    // no wait
    CHECK(makeMenuProfile(ascaso, menu(0, 5, 0.0f)).countsFirstDrop());     // no pre-infusion: no wait either
    CHECK(!makeMenuProfile(ascaso, menu(PREINFUSION_AUTO, 5, 0.0f)).countsFirstDrop());
    CHECK(makeMenuProfile(TEST_CONSTANT_FLOW, menu(0, 0, 0.0f)).countsFirstDrop());
  }

  // ---- whole extractions (as test_bar_loss: full at 50 ml, the pump stops at 50 + 4 + 60 - 2 = 112 without the first drop)
  {
    Shot s;                                           // nothing learned: as before
    CHECK(near(s.run(60, -1.0f, -1.0f), 112.0f, 0.3f));
    CHECK(s.c.firstDropUsed() && !s.c.firstDrop().dropped());
  }
  {
    Shot s;                                           // 2 s after 1 bar = 10 ml at 5 ml/s, 8 usual: 2 ml more stay in the puck
    CHECK(near(s.run(60, 2.0f, 8.0f), 114.0f, 0.3f));
    CHECK(s.c.firstDrop().dropped() && near(s.c.firstDrop().volumeMl(), 10.0f, 0.2f));
    CHECK(near(s.c.pressureOffsetMl(), 52.0f, 0.3f) && near(s.e.loss(), 56.0f, 0.3f));
  }
  {
    Shot s;                                           // 12 usual: 2 ml less in the puck, the pump stops 2 ml earlier
    CHECK(near(s.run(60, 2.0f, 12.0f), 110.0f, 0.3f));
  }
  {
    Shot s;                                           // the pressure never rises: nothing armed, the count since the start
    s.fullAt = -1;
    CHECK(near(s.run(60, 2.0f, 8.0f), 105.0f, 0.3f) && !s.c.firstDrop().armed());
  }

  // ---- the EEPROM: blank = not learned, the values by slot, in places of their own
  {
    SettingsStore store;
    float delay, typical;
    memset(EEPROM.mem + LEARNED_ADDRESS, 0xFF, LEARNED_ZONE_SIZE);   // blank, as the data flash
    store.loadFirstDrop(0, delay, typical);
    CHECK(delay < 0.0f && typical < 0.0f);
    for (uint8_t p = 0; p < profileCount(); p++) {
      if (profileAt(p).utility) continue;   // it keeps nothing, so it has no slot
      store.saveFirstDrop(p, 1.0f + p, 10.0f + p);
    }
    for (uint8_t p = 0; p < profileCount(); p++) {
      if (profileAt(p).utility) continue;
      store.loadFirstDrop(p, delay, typical);
      CHECK(near(delay, 1.0f + p) && near(typical, 10.0f + p));
    }
    CHECK(near(store.loadBarLoss(0), DEFAULT_BAR_LOSS_ML) && EEPROM.read(learnedAddress(profileAt(0).slot, LEARNED_BAR_LOSS)) == 0xFF);   // its neighbour in the record
    store.saveFirstDrop(1, -1.0f, 8.0f);              // one forgotten: blank again, the other kept
    store.loadFirstDrop(1, delay, typical);
    CHECK(delay < 0.0f && near(typical, 8.0f));
    store.saveFirstDrop(1, -1.0f, -1.0f);
    store.loadFirstDrop(1, delay, typical);
    CHECK(delay < 0.0f && typical < 0.0f);
    memset(EEPROM.mem + learnedAddress(profileAt(0).slot, LEARNED_DROP_DELAY), 0, 2);   // zeroed bytes are not a learned drop
    store.loadFirstDrop(0, delay, typical);
    CHECK(delay < 0.0f && typical < 0.0f);
    // (that no value shares a byte with another is checked by test_flash_map, for every value of the data flash)
  }

  if (fails == 0) printf("test_first_drop: ALL OK\n");
  return fails ? 1 : 0;
}
