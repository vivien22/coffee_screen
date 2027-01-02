// "Clean" and "Descale" without the pressure transducer (the owner, 2027-01-02), on the whole machine: the flow sensors tell the blind basket and the
// closed wand, and the pump never runs over UTILITY_BLIND_LEVEL. The water is the one measured on the machine that day, cold.
#include "MachineRig.h"
#include "PlaceOf.h"

#define SAYS_LINE(answer, expected) do { const std::string got = answer, want = expected; \
  if (got != want) { printf("FAIL line %d: \"%s\" and not \"%s\"\n", __LINE__, got.c_str(), want.c_str()); fails++; } } while (0)

// The pressure (bar) of the water (ml) pressed behind a blind basket: 0.5 bar at 2 s, 1.1 at 7, 2.6 at 11, 5.4 at 14.7, 7.5 at 16.6 with the pump at 60 %
static float basketBar(float ml) {
  static const float AT[][2] = {{0, 0}, {4.5f, 0.5f}, {15.5f, 1.1f}, {23.7f, 2.6f}, {28.3f, 4.1f}, {30.2f, 5.4f}, {32.6f, 7.5f}, {33.9f, 9.2f}, {36, 14}};
  for (int i = 1; i < 9; i++) {
    if (ml < AT[i][0]) return AT[i - 1][1] + (ml - AT[i - 1][0]) * (AT[i][1] - AT[i - 1][1]) / (AT[i][0] - AT[i - 1][0]);
  }
  return 14;
}

struct Machine {
  CoffeeMachine m;
  bool basket = true;       // the blind basket is in place
  bool wandOpen = false;
  bool newOpv = false;      // lets nothing back under its threshold; the one of today leaks from the first bar
  bool tank = true;
  bool sensor = false;      // the transducer is there
  float inGroup = 0.0f;     // the water pressed behind the basket (ml)
  float inBoiler = 0.0f;    // the same behind the closed wand
  float bar = 0.0f;
  float highest = 0.0f;
  double net = 0.0;         // the water that went in and did not come back (ml)

  explicit Machine(const char *id) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(60.0);
    stubWaterSensor = StubWaterSensor();
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(500);
    for (int i = 0; i < 30 && settings(m).chosenProfile() != profilePlace(id); i++) turnActive(m, 1);
    wait(5000);
    Serial.out.clear();
  }

  // 20 ms
  void pass() {
    const int level = PUMPON ? extractionOf(m).pumpLevel() : 0;
    const bool open = pins[PIN_VALVE_RELAY] == 1;
    if (wasOpen_ && !open && inGroup > 16) inGroup = 16;   // the drain: the next time the basket needs about half the water
    wasOpen_ = open;
    const bool closed = open ? basket : !wandOpen;
    bar = open ? (basket ? basketBar(inGroup) : 0.0f) : wandOpen ? 0.0f : 3.0f * inBoiler;
    const float most = 9.2f + (level - 60) * 0.32f;                       // the pressure at which the pump gives nothing more
    const float freely = 2.3f * powf(level / 60.0f, 1.6f);
    const float pumped = level == 0 || !tank || bar >= most ? 0.0f : freely * sqrtf(1 - (bar / most) * (bar / most));
    const float back = bar <= 0 || (!tank && !closed) ? 0.0f : newOpv ? (bar > 10.5f ? bar - 10.5f : 0.0f) : 0.085f * bar;
    const float kept = (pumped - back) / 50;
    if (closed) {
      float &store = open ? inGroup : inBoiler;
      store = max(store + kept, 0.0f);
    }
    if (!open && wandOpen) inBoiler = 0;
    if (level > 0) net += kept;
    highest = max(highest, bar);

    // the sensors: whole pulses, every FLOW_UPDATE_MS or so; In reads less under pressure
    in_ += max(pumped - 0.016f * bar, 0.0f) / 50;
    out_ += back / 50;
    if (++passes_ % 13 == 0) {
      const int inPulses = (int)(in_ * FLOW_K_FACTOR_IN), outPulses = (int)(out_ * FLOW_K_FACTOR_OUT);
      in_ -= inPulses / FLOW_K_FACTOR_IN;
      out_ -= outPulses / FLOW_K_FACTOR_OUT;
      flowOf(m).in += inPulses / FLOW_K_FACTOR_IN;
      flowOf(m).out += outPulses / FLOW_K_FACTOR_OUT;
      flowOf(m).rate = inPulses / FLOW_K_FACTOR_IN / 0.26f * 60;
      flowOf(m).outRate = outPulses / FLOW_K_FACTOR_OUT / 0.26f * 60;
    }
    pressureWindows(m, sensor ? bar : -1.4f, 1);

    if (PUMPON && extractionOf(m).state() == EXTRACTION_MANUAL && !m.snapshot().pressureValid && extractionOf(m).pumpLevel() > UTILITY_BLIND_LEVEL) overLevel++;
  }
  int overLevel = 0;        // the passes with the pump over its level while the pressure is not trusted

  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 20; i++) pass(); }
  void push() { pressStart(m); pass(); }
  bool runs() { return m.snapshot().active; }
  PauseReason why() { return m.snapshot().pauseReason; }
  int phase() { return extractionOf(m).phaseIndex(); }
  bool allOff() { return !PUMPON && pins[PIN_VALVE_RELAY] == 0; }
  // Until the phase in progress is over, the program paused or ended; its time in ms
  unsigned long phaseLasts(unsigned long most = 700000) {
    const unsigned long from = t;
    const int was = phase();
    while (runs() && phase() == was && !m.snapshot().programmePaused && t - from < most) pass();
    return t - from;
  }
  void toItsEnd() { for (unsigned long from = t; runs() && t - from < 400000; ) pass(); }
  bool complete() { return !runs() && allOff() && extractionOf(m).endReason() == END_TIMER && !m.snapshot().basketMissing && !m.snapshot().noWaterError; }

 private:
  double in_ = 0, out_ = 0;
  int passes_ = 0;
  bool wasOpen_ = false;
};

static std::string gesture(Machine &r, const char *line) {
  Serial.out.clear();
  Serial.in = line;
  r.pass();
  return said();
}

static void cleanWithItsBasket() {
  for (bool newOpv : {false, true}) {
    Machine r("clean");
    r.newOpv = newOpv;
    CHECK(!r.m.snapshot().pressureValid && !has("topName(No sensor,1)"));
    SAYS_LINE(gesture(r, "g start\n"), "OK Clean, 90 s left\n");
    CHECK(PUMPON && extractionOf(r.m).pumpLevel() == UTILITY_BLIND_LEVEL);
    int left = 90;
    for (int phase = 0; phase < 9; phase++) {
      CHECK(r.runs() && r.phase() == phase);
      const unsigned long from = t;
      while (r.runs() && r.phase() == phase) {
        r.pass();
        const int now = r.m.snapshot().phaseSecondsLeft;
        CHECK(now == left || now == left - 1);   // never back, and it waits with the basket
        left = now;
      }
      const long lasted = (long)(t - from);
      if (phase == 0) CHECK(lasted > 16000 && lasted < 23000);      // the first filling is slow
      else if (phase % 2 == 0) CHECK(lasted >= 9900 && lasted < 16000);
      else CHECK(labs(lasted - 10000) < 60);
      if (phase % 2 == 0) CHECK(r.highest > 8.0f);
    }
    CHECK(r.complete() && r.overLevel == 0 && r.highest < 9.5f);
    r.wait(100);
    SAYS_LINE(gesture(r, "g stop\n"), "OK nothing to stop: rest, profile Clean\n");
  }
  printf("clean, the basket in place: ok\n");
}

static void cleanWithoutABasket() {
  Machine r("clean");
  r.basket = false;
  r.push();
  const long lasted = (long)r.phaseLasts();
  CHECK(!r.runs() && r.m.snapshot().basketMissing && r.allOff() && r.overLevel == 0);
  CHECK(labs(lasted - 10000L * UTILITY_BLIND_STRETCH) < 100);
  CHECK(has("topName(No basket,1)"));
  // put in place: it runs
  r.basket = true;
  r.push(); r.toItsEnd();
  CHECK(r.complete());

  // The longer phases are those of the program alone: a flush after one that was cut lasts its own time
  r.push(); r.wait(3000);
  CHECK(r.runs());
  gesture(r, "g stop\n");
  while (settings(r.m).utility) turnActive(r.m, 1);
  r.wait(5000);
  r.basket = false;
  CHECK(gesture(r, "g flush\n").compare(0, 2, "OK") == 0);
  const unsigned long from = t;
  CHECK(extractionOf(r.m).pumpLevel() == PUMP_LEVEL_FULL);
  r.toItsEnd();
  CHECK(labs((long)(t - from) - inForce(r.m).flush * 1000L) < 100);
  printf("clean, no basket: ok\n");
}

static void cleanWithoutWater() {
  {
    Machine r("clean");
    r.tank = false;
    r.push();
    CHECK(r.phaseLasts() <= NO_FLOW_TIMEOUT_MS + 100 && !r.runs() && r.m.snapshot().noWaterError && !r.m.snapshot().basketMissing && r.allOff());
  }
  {   // it empties in the middle of a push: taken for the basket there, found at the next one
    Machine r("clean");
    r.push();
    r.wait(12000);
    r.tank = false;
    CHECK(r.phaseLasts() < 5000 && r.runs() && r.phase() == 1);
    r.phaseLasts();
    CHECK(r.phaseLasts() <= NO_FLOW_TIMEOUT_MS + 100 && !r.runs() && r.m.snapshot().noWaterError);
  }
  printf("clean, no water: ok\n");
}

static void cleanPaused() {
  for (unsigned long at : {500UL, 5000UL, 15000UL, 35000UL}) {
    Machine r("clean");
    r.push(); r.wait(at);
    const int left = r.m.snapshot().phaseSecondsLeft;
    r.push(); r.wait(60000);
    CHECK(r.m.snapshot().programmePaused && r.allOff() && r.m.snapshot().phaseSecondsLeft == left);
    r.push(); r.toItsEnd();
    CHECK(r.complete() && r.overLevel == 0);
  }
  printf("clean, paused: ok\n");
}

// Lost at any moment, and back a little later or not at all: the program goes to its end, without a jump of the pump over its level; so with "No basket"
static void lostInTheMiddle() {
  for (bool basket : {true, false}) {
    for (unsigned long at : {1000UL, 4000UL, 7000UL, 9500UL, 15000UL, 23000UL}) {
      for (unsigned long away : {400UL, 3000UL, 8000UL, 300000UL}) {
        Machine r("clean");
        r.sensor = true;
        r.basket = true;
        r.wait(2000);
        CHECK(r.m.snapshot().pressureValid);
        r.push(); r.wait(at);
        r.basket = basket;
        r.sensor = false;
        r.wait(200);
        CHECK(r.runs() && !r.m.snapshot().pressureValid && !r.m.snapshot().programmePaused);
        r.wait(away);
        r.sensor = true;
        r.toItsEnd();
        CHECK(!r.m.snapshot().pressureLocked && r.overLevel == 0 && r.highest < 10.5f);
        if (basket) CHECK(r.complete());
        else CHECK(r.m.snapshot().basketMissing);
      }
    }
  }
  {   // in the pause: it waits, and goes on
    Machine r("clean");
    r.sensor = true; r.wait(2000);
    r.push(); r.wait(5000); r.push();
    r.sensor = false; r.wait(5000);
    CHECK(r.runs() && r.m.snapshot().programmePaused);
    r.push(); r.toItsEnd();
    CHECK(r.complete() && r.overLevel == 0);
  }
  printf("clean, the transducer lost and back: ok\n");
}

enum Phase { FIRST, SOAK, SECOND, SOAK_AGAIN, FILL_TANK, RINSE, REST, RINSE_AGAIN, CLOSE_WAND, GROUP };

static void wholeDescale() {
  for (bool newOpv : {false, true}) {
    Machine r("descale");
    r.newOpv = newOpv;
    r.basket = false;
    r.wandOpen = true;
    r.push();
    for (int phase = FIRST; phase <= GROUP; phase++) {
      CHECK(r.runs() && r.phase() == phase);
      const double before = r.net;
      const long lasted = (long)r.phaseLasts();
      const double volume = phase == GROUP ? 150 : phase == FIRST || phase == SECOND ? 650 : phase == RINSE || phase == RINSE_AGAIN ? 900 : 0;
      CHECK(fabs(r.net - before - volume) < 2);
      if (phase == SOAK || phase == SOAK_AGAIN) CHECK(labs(lasted - 600000) < 60);   // (only what pumps may last longer)
      if (phase == REST) CHECK(labs(lasted - 60000) < 60);
      if (phase == FILL_TANK || phase == CLOSE_WAND) {
        CHECK(r.why() == (phase == FILL_TANK ? PAUSE_FILL_TANK : PAUSE_CLOSE_WAND));
        if (phase == CLOSE_WAND) r.wandOpen = false;
        r.wait(2000); r.push();
      } else CHECK(r.why() == PAUSE_NONE || r.phase() == FILL_TANK || r.phase() == CLOSE_WAND);   // (nothing but the waits for the owner)
    }
    CHECK(r.complete() && r.overLevel == 0 && !r.m.snapshot().descaling);
  }
  printf("descale: ok\n");
}

static void wandClosed() {
  for (bool newOpv : {false, true}) {
    Machine r("descale");
    r.newOpv = newOpv;
    r.wandOpen = false;                    // from the start
    r.push();
    CHECK(r.phaseLasts() < 8000 && r.why() == PAUSE_WAND_CLOSED && r.allOff());
    CHECK(has("topName(Open wand,1)"));
    // pushed again, still closed: the OPV of today gives the same answer. A new one holds the pressure and lets no water in: the drop
    r.push();
    CHECK(r.phaseLasts() < 8000 && r.why() == (newOpv ? PAUSE_NO_WATER : PAUSE_WAND_CLOSED) && r.allOff());
    r.wandOpen = true;
    r.push(); r.wait(30000);
    CHECK(PUMPON && r.why() == PAUSE_NONE);
    r.wandOpen = false;                    // and in the middle
    CHECK(r.phaseLasts() < 8000 && r.why() == PAUSE_WAND_CLOSED && r.allOff() && r.phase() == FIRST);
    r.wandOpen = true;
    r.push(); r.phaseLasts();
    CHECK(r.phase() == SOAK && r.why() == PAUSE_NONE && r.overLevel == 0 && r.highest < 9.5f);
  }
  printf("descale, the wand closed: ok\n");
}

static void descaleWithoutWater() {
  Machine r("descale");
  r.wandOpen = true;
  r.push(); r.wait(20000);
  r.tank = false;
  CHECK(r.phaseLasts() < 3000 && r.why() == PAUSE_WAND_CLOSED && r.allOff());   // it cannot be told from a closed wand...
  r.push();
  CHECK(r.phaseLasts() <= NO_FLOW_TIMEOUT_MS + 100 && r.why() == PAUSE_NO_WATER && r.allOff());   // ...but by the next push
  r.tank = true;
  r.push(); r.phaseLasts();
  CHECK(r.phase() == SOAK && r.overLevel == 0);
  printf("descale, no water: ok\n");
}

// Started with the transducer, at full power; lost: the phase goes on at the level of a blind pump, and keeps it if the transducer is back
static void descaleLostInTheMiddle() {
  Machine r("descale");
  r.sensor = r.wandOpen = true;
  r.wait(2000);
  r.push(); r.wait(20000);
  CHECK(extractionOf(r.m).pumpLevel() == PUMP_LEVEL_FULL);
  r.sensor = false; r.wait(200);
  CHECK(PUMPON && extractionOf(r.m).pumpLevel() == UTILITY_BLIND_LEVEL && r.why() == PAUSE_NONE);
  r.wait(20000);
  r.sensor = true; r.wait(20000);
  CHECK(r.m.snapshot().pressureValid && extractionOf(r.m).pumpLevel() == UTILITY_BLIND_LEVEL);
  r.phaseLasts();
  CHECK(r.phase() == SOAK && r.why() == PAUSE_NONE);
  r.sensor = false; r.wait(5000); r.sensor = true;   // in the soak: nothing happens
  CHECK(r.runs() && !r.m.snapshot().programmePaused);
  r.phaseLasts(); r.pass();
  CHECK(r.phase() == SECOND && extractionOf(r.m).pumpLevel() == PUMP_LEVEL_FULL && r.overLevel == 0);
  printf("descale, the transducer lost and back: ok\n");
}

// A blind basket left for the rinse of the grouphead: no water goes through, a pause at the time of the phase as with the transducer
static void basketLeftInDescale() {
  Machine r("descale");
  r.basket = false; r.wandOpen = true;
  r.push();
  for (int stops = 0; r.runs() && r.phase() < GROUP && stops < 20; stops++) {
    r.phaseLasts();
    if (r.why() == PAUSE_CLOSE_WAND) { r.wandOpen = false; r.basket = true; }
    if (r.m.snapshot().programmePaused) { r.wait(2000); r.push(); }
  }
  CHECK(labs((long)r.phaseLasts() - 90000L) < 100 && r.why() == PAUSE_LOW_FLOW && r.allOff() && r.highest < 9.5f);
  r.basket = false;
  r.push(); r.toItsEnd();
  CHECK(r.complete() && r.overLevel == 0);
  printf("descale, a basket left: ok\n");
}

// The tank empties in the rinse of the grouphead: the water is missing, at once and not at the end of the 90 s of the phase
static void tankEmptyInTheGrouphead() {
  Machine r("descale");
  r.basket = false; r.wandOpen = true;
  r.push();
  for (int stops = 0; r.runs() && r.phase() < GROUP && stops < 20; stops++) {
    r.phaseLasts();
    if (r.why() == PAUSE_CLOSE_WAND) r.wandOpen = false;
    if (r.m.snapshot().programmePaused) { r.wait(2000); r.push(); }
  }
  CHECK(r.phase() == GROUP);
  r.wait(6000);
  r.tank = false;
  CHECK(r.phaseLasts() <= NO_FLOW_TIMEOUT_MS + 100 && r.why() == PAUSE_NO_WATER && !PUMPON);
  r.tank = true;
  r.push(); r.toItsEnd();
  CHECK(r.complete() && r.overLevel == 0);
  printf("descale, no water for the grouphead: ok\n");
}

int main() {
  SPI.hook = answer;
  cleanWithItsBasket();
  cleanWithoutABasket();
  cleanWithoutWater();
  cleanPaused();
  lostInTheMiddle();
  wholeDescale();
  wandClosed();
  descaleWithoutWater();
  descaleLostInTheMiddle();
  basketLeftInDescale();
  tankEmptyInTheGrouphead();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
