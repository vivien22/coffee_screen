// "Descale" (docs/profiles/descale.json), a utility, on the whole machine: no heat, the valve closed, the water out by the steam wand, phases that end
// on their volume, one that waits for the owner, what pauses it, and the machine locked in it until its rinse is done.
#include "MachineRig.h"
#include "PlaceOf.h"
#include "src/hw/platform/Contacts.h"

extern int stubRestarts;

#define SAYS_LINE(answer, expected) do { const std::string got = answer, want = expected; \
  if (got != want) { printf("FAIL line %d: \"%s\" and not \"%s\"\n", __LINE__, got.c_str(), want.c_str()); fails++; } } while (0)

#define LOCKED_IN "ERR descaling: switch off and on to leave\n"

static const unsigned long HOUR = 3600000UL;
static const unsigned long SOAK_MS = 600000UL;
static const unsigned long REST_MS = 60000UL;
static const double DESCALER = 650.0, ALL_DESCALER = 2 * DESCALER;   // (ml)
static const double RINSED = 900.0, GROUPHEAD = 150.0, WHOLE = ALL_DESCALER + 2 * RINSED + GROUPHEAD;
enum Phase { FIRST, SOAK, SECOND, SOAK_AGAIN, FILL_TANK, RINSE, REST, RINSE_AGAIN, CLOSE_WAND, GROUP };

static bool pumpsIn(int phase) { return phase == FIRST || phase == SECOND || phase == RINSE || phase == RINSE_AGAIN || phase == GROUP; }
static bool waitsIn(int phase) { return phase == FILL_TANK || phase == CLOSE_WAND; }
static double volumeOf(int phase) { return phase == GROUP ? GROUPHEAD : phase >= RINSE ? RINSED : DESCALER; }

// A machine at rest on "Descale", the wand open
struct Machine {
  CoffeeMachine m;
  bool wandOpen = true;
  bool blind = false;            // a blind basket at the grouphead
  bool water = true;
  bool sensor = true;            // false: the wire of the transducer is off
  float mlPerSec = 6.0f;
  float bar = 0.0f;
  double pumped = 0.0;           // the water the pump has sent (ml)
  bool heated = false, opened = false;   // since the last time these were cleared: the heater in the programme, the valve
  float highest = 0.0f;

  Machine() {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(60.0);   // cold: whenever it may, the heater works
    stubWaterSensor = StubWaterSensor();
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(500);
    while (settings(m).chosenProfile() != profilePlace("descale")) turnActive(m, 1);
    wait(5000);
    CHECK(HEATERON && inForce(m).utility == profilePlace("descale"));
    Serial.out.clear();
  }
  // 20 ms
  void pass() {
    float ml = 0.0f;
    const bool wayOut = wandOpen || (pins[PIN_VALVE_RELAY] == 1 && !blind);
    if (PUMPON && water) {
      if (wayOut) { ml = mlPerSec / 50.0f; bar = 1.0f; }
      else if (bar < 10.0f) { bar += 0.05f; ml = 0.02f; }
    } else if (wayOut) bar = 0.0f;
    pumped += ml;
    flowOf(m).in = (float)pumped;    // (not += ml: over 3 l the roundings of a float would add up to 1 ml)
    flowOf(m).rate = ml * 3000.0f;
    pressureWindows(m, sensor ? bar : -1.4f, 1);
    heated = heated || (HEATERON && m.snapshot().descaling);   // (back in the very pass of the end)
    opened = opened || pins[PIN_VALVE_RELAY] == 1;
    highest = max(highest, bar);
  }
  void wait(unsigned long ms) { for (unsigned long i = 0; i < ms / 20; i++) pass(); }
  void push() { pressStart(m); pass(); }   // (what the screen and the snapshot say of it comes with the pass)
  void start() { push(); heated = opened = false; }
  bool runs() { return m.snapshot().active; }
  PauseReason why() { return m.snapshot().pauseReason; }
  int phase() { return extractionOf(m).phaseIndex(); }
  // Until this phase begins, by itself; false: it was not reached
  bool until(int wanted) {
    for (unsigned long from = t; t - from < 700000; pass()) {
      if (extractionOf(m).isActive() && phase() == wanted) return true;
    }
    return false;
  }
  // From the rest to this phase, the soaks included
  void to(int wanted) {
    start();
    for (int i = 1; i <= wanted && i <= FILL_TANK; i++) CHECK(until(i));
    if (wanted >= RINSE) { wait(2000); push(); }
    for (int i = REST; i <= wanted && i <= CLOSE_WAND; i++) CHECK(until(i));
    if (wanted == GROUP) { wandOpen = false; wait(2000); push(); }
    CHECK(phase() == wanted);
    wait(2000);
  }
  bool allOff() { return !PUMPON && pins[PIN_VALVE_RELAY] == 0; }
  // The rinse to its end: both halves, then the wand is closed and the grouphead gets its water
  void rinse() {
    const unsigned long from = t;
    while (runs() && t - from < 500000) {
      if (why() == PAUSE_CLOSE_WAND) { wandOpen = false; wait(2000); push(); }
      pass();
    }
  }
  // Ended by a fault, and still locked in it: nothing on, the heater neither
  bool endedLocked() {
    if (extractionOf(m).isActive() || !allOff() || !m.snapshot().descaling) return false;
    wait(1000);
    return !HEATERON && inForce(m).utility == profilePlace("descale");
  }
  // Over, and the heat of the coffee is back
  bool over(int reason) {
    if (extractionOf(m).isActive() || extractionOf(m).endReason() != reason || !allOff() || m.snapshot().programmePaused || m.snapshot().descaling) return false;
    wait(1000);
    return HEATERON;
  }
};

static std::string gesture(Machine &r, const char *line) {
  Serial.out.clear();
  Serial.in = line;
  r.pass();
  return said();
}

static const char *topName() {
  static std::string name;
  name = "";
  for (const std::string &call : calls) if (call.compare(0, 8, "topName(") == 0) name = call;
  return name.c_str();
}

static void wholeProgramme() {
  Machine r;
  const float setpoint = heaterSetpoint(r.m);
  CHECK(durationShown(screenOf(r.m)) == 0);   // how long it lasts is not known
  Journal journal; JournalEntry e;
  r.start();
  CHECK(PUMPON);
  for (int phase = FIRST; phase <= SOAK_AGAIN; phase++) {
    const bool pumps = pumpsIn(phase);
    CHECK(r.until(phase));
    const double before = r.pumped;
    const unsigned long from = t;
    r.wait(10000);
    const MachineSnapshot &s = r.m.snapshot();
    CHECK(PUMPON == pumps && !s.programmePaused);
    if (pumps) {   // the ml left, the seconds that pass, the arc of the volume
      CHECK(abs((int)s.preinfusionTenths - 5900) <= 5 && s.phaseSecondsLeft == 10 && fabsf(s.phaseProgress - 60.0f / 650) < 0.01f);
      CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_WATER_PUMP && abs((int)volumeShown(screenOf(r.m)) - 590) <= 1 && durationShown(screenOf(r.m)) == 10);
    } else {       // the time left of the soak, the step it follows
      CHECK(s.preinfusionTenths == 0 && abs((int)s.phaseSecondsLeft - 590) <= 1 && fabsf(s.phaseProgress - 10.0f / 600) < 0.002f);
      CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_STEPS_WAIT && s.step == (phase == SOAK ? 1 : 2) && s.stepCount == 5);
    }
    CHECK(r.until(phase + 1));
    if (pumps) CHECK(fabs(r.pumped - before - DESCALER) < 0.5 && t - from < 110000);   // on the volume, long before its 200 s
    else CHECK(r.pumped == before && labs((long)(t - from - SOAK_MS)) < 60);
  }

  // It waits, far longer than the pause for the lack of water and than the standby
  mutableInForce(r.m).standbyMinutes = 1;
  for (int i = 0; i < 90; i++) {
    r.wait(60000);
    const MachineSnapshot &s = r.m.snapshot();
    CHECK(s.programmePaused && r.why() == PAUSE_FILL_TANK && r.allOff() && !s.standby && !s.screenOff && !s.noWaterError);
    CHECK(s.phaseSecondsLeft == 0 && s.phaseProgress == 0.0f && durationShown(screenOf(r.m)) == 0 && arcDrawn(screenOf(r.m)) == 0);
  }
  CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_STEPS_PAUSE && dropBlinking(screenOf(r.m)));
  SAYS_LINE(topName(), "topName(Fill tank,1)");

  const double before = r.pumped;
  calls.clear();
  r.push();
  CHECK(PUMPON && r.phase() == RINSE);   // one push, in its pass
  r.wait(1000);
  SAYS_LINE(topName(), "topName(Descale,0)");
  CHECK(!dropBlinking(screenOf(r.m)) && volumeTagShown(screenOf(r.m)) == PHASE_TAG_WATER_PUMP);
  CHECK(r.until(REST) && fabs(r.pumped - before - RINSED) < 0.5);

  // The pump rests between the two halves of the rinse, which goes on by itself: the machine is still locked in it
  const unsigned long from = t;
  r.wait(10000);
  const MachineSnapshot &s = r.m.snapshot();
  CHECK(r.allOff() && !s.programmePaused && s.descaling && abs((int)s.phaseSecondsLeft - 50) <= 1);
  CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_STEPS_WAIT && s.step == 3 && s.stepCount == 5);
  CHECK(r.until(RINSE_AGAIN) && PUMPON && labs((long)(t - from - REST_MS)) < 60);
  CHECK(r.until(CLOSE_WAND) && fabs(r.pumped - before - 2 * RINSED) < 0.5);
  CHECK(!r.heated && !r.opened);         // neither the heater nor the valve so far

  // It waits for the wand to be closed, without a limit either; then the water goes out by the grouphead, the boiler still not heated
  r.wait(HOUR);
  CHECK(r.why() == PAUSE_CLOSE_WAND && r.allOff() && !r.opened && r.m.snapshot().descaling && !r.m.snapshot().standby && !dropBlinking(screenOf(r.m)));
  SAYS_LINE(topName(), "topName(Close wand,1)");
  r.wandOpen = false; r.wait(1000);
  const double atGroup = r.pumped;
  r.push();
  CHECK(PUMPON && r.phase() == GROUP && pins[PIN_VALVE_RELAY] == 1 && r.m.snapshot().step == 5);
  r.rinse();
  CHECK(fabs(r.pumped - atGroup - GROUPHEAD) < 0.5 && !r.heated);
  CHECK(r.over(END_TIMER) && heaterSetpoint(r.m) == setpoint);
  CHECK(!r.m.snapshot().noWaterError && !r.m.snapshot().basketMissing && !resultShown(r.m) && !journal.read(0, e));
  printf("the whole programme: ok\n");
}

// Neither the leak of the OPV counts, which comes back through the Out sensor
static void leakDoesNotCount() {
  Machine r;
  r.start();
  while (r.phase() == FIRST && r.pumped < 800.0) { flowOf(r.m).out += 0.012f; r.pass(); }   // 0.6 ml/s of 6
  CHECK(r.phase() == SOAK && fabs(r.pumped - DESCALER / 0.9) < 2.0);
  printf("the leak: ok\n");
}

// The start button in the middle of a volume: what was pumped counts, the pause does not
static void pausedInAVolume() {
  Machine r;
  r.start();
  r.wait(20000);
  r.push();
  const double before = r.pumped;
  CHECK(r.why() == PAUSE_BY_HAND && r.allOff());
  r.wait(120000);
  CHECK(r.pumped == before && !r.heated && r.m.snapshot().phaseSecondsLeft == 20 && volumeTagShown(screenOf(r.m)) == PHASE_TAG_WATER_PAUSE);
  SAYS_LINE(gesture(r, "g warm\n"), LOCKED_IN);
  r.push();
  CHECK(PUMPON && !r.m.snapshot().programmePaused);
  CHECK(r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5);
  // and in a soak: its time stands still
  r.wait(100000);
  r.push(); r.wait(200000);
  CHECK(r.m.snapshot().programmePaused && abs((int)r.m.snapshot().phaseSecondsLeft - 500) <= 1);
  r.push();
  const unsigned long from = t;
  CHECK(!PUMPON && r.until(SECOND) && labs((long)(t - from - 500000)) < 200 && !r.heated);
  // nobody comes back: it waits
  r.wait(5000);
  r.push(); r.wait(HOUR);
  CHECK(r.why() == PAUSE_BY_HAND && !r.heated && !r.m.snapshot().standby);
  r.push();
  CHECK(PUMPON);
  printf("paused in a volume: ok\n");
}

static void wandClosed() {
  Machine r;
  r.start();
  r.wait(20000);
  r.wandOpen = false;
  r.wait(10000);
  CHECK(r.why() == PAUSE_WAND_CLOSED && r.allOff() && r.highest < UTILITY_PRESSURE_BAR + 1.0f && !r.m.snapshot().pressureLocked);
  SAYS_LINE(topName(), "topName(Open wand,1)");
  SAYS_LINE(gesture(r, "g warm\n"), LOCKED_IN);
  // still closed: each push pauses it again, without the pump
  const double before = r.pumped;
  for (int i = 0; i < 5; i++) {
    r.push(); r.wait(500);
    CHECK(r.why() == PAUSE_WAND_CLOSED && r.allOff() && r.pumped == before);
  }
  r.wandOpen = true;
  r.wait(1000);
  CHECK(r.m.snapshot().programmePaused);   // it waits for the push
  r.push(); r.wait(200);
  CHECK(PUMPON && r.why() == PAUSE_NONE);
  CHECK(r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5 && !r.heated);

  // Closed during the soak: said when the pump starts again, and in the rinse
  r.wandOpen = false;
  CHECK(r.until(SECOND));
  r.wait(10000);
  CHECK(r.why() == PAUSE_WAND_CLOSED && r.phase() == SECOND);
  // not opened: it waits
  r.wait(HOUR);
  CHECK(r.why() == PAUSE_WAND_CLOSED && r.allOff() && !r.heated);
  r.wandOpen = true; r.wait(1000); r.push(); r.pass();
  CHECK(PUMPON);

  // The pressure of before, wand closed, at the very start: no pump at all, then as above
  Machine s;
  s.wandOpen = false; s.bar = 8.0f; s.wait(1000);
  s.push(); s.wait(100);
  CHECK(s.why() == PAUSE_WAND_CLOSED && s.pumped == 0.0);
  s.wandOpen = true; s.wait(1000); s.push();
  CHECK(s.until(SOAK) && fabs(s.pumped - DESCALER) < 0.5);
  printf("the wand closed: ok\n");
}

static void slowFlow() {
  Machine r;
  r.mlPerSec = 2.0f;
  r.start();
  r.wait(200200);
  CHECK(r.why() == PAUSE_LOW_FLOW && r.allOff() && r.phase() == FIRST && fabs(r.pumped - 400.0) < 1.0);
  SAYS_LINE(topName(), "topName(Low flow,1)");
  SAYS_LINE(gesture(r, "g warm\n"), LOCKED_IN);
  r.wait(HOUR);
  CHECK(r.why() == PAUSE_LOW_FLOW && !r.heated);
  r.push();                              // a whole duration for what is left
  r.wait(50000);
  CHECK(r.runs() && !r.m.snapshot().programmePaused);
  CHECK(r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5);
  // So slow that every phase takes several goes: the guard of the whole time never cuts it
  r.mlPerSec = 0.5f;
  CHECK(r.until(SECOND));
  int goes = 0;
  while (r.phase() == SECOND && goes < 20) { r.wait(1000); if (r.why() == PAUSE_LOW_FLOW) { goes++; r.push(); } }
  CHECK(goes == 6 && r.runs() && r.phase() == SOAK_AGAIN && fabs(r.pumped - ALL_DESCALER) < 1.0);
  r.mlPerSec = 6.0f;
  CHECK(r.until(FILL_TANK));
  r.wait(2000); r.push();
  r.rinse();
  CHECK(r.over(END_TIMER) && fabs(r.pumped - WHOLE) < 1.5);
  printf("a slow flow: ok\n");
}

static void emptyTank() {
  Machine r;
  r.start();
  r.wait(20000);
  r.water = false;
  r.wait(30000);
  CHECK(r.why() == PAUSE_NO_WATER && r.allOff() && r.m.snapshot().noWaterError && r.m.snapshot().programmePaused && dropBlinking(screenOf(r.m)));
  SAYS_LINE(gesture(r, "g warm\n"), LOCKED_IN);
  r.water = true;
  r.wait(60000);
  r.push();
  CHECK(PUMPON && !r.m.snapshot().noWaterError);
  CHECK(r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5 && !r.heated);
  CHECK(r.until(SECOND));
  r.water = false;
  r.wait(30000 + HOUR);
  CHECK(r.why() == PAUSE_NO_WATER && r.m.snapshot().noWaterError && r.allOff() && !r.heated);   // nobody filled it: it waits
  r.water = true; r.push();
  CHECK(PUMPON);
  printf("an empty tank: ok\n");
}

static void select(Machine &r, unsigned long held) { pins[PIN_SELECT_BUTTON] = 0; r.wait(held); pins[PIN_SELECT_BUTTON] = 1; r.wait(100); }

// Every gesture but the start button, by the hand and from the console, then what the phone and the network ask: nothing changes. `where` is for the
// messages of the test
static void everythingRefused(Machine &r, const char *where) {
  const int before = fails;
  const int phase = r.phase();
  const PauseReason why = r.why();
  const bool active = r.runs(), pump = PUMPON;
  const double pumped = r.pumped;
  const float setpoint = heaterSetpoint(r.m);
  const int volume = inForce(r.m).volume;
  const auto same = [&]() {
    return r.runs() == active && r.phase() == phase && r.why() == why && (PUMPON != 0) == pump && (pump || r.pumped == pumped) && (!r.opened || phase == GROUP) && !r.heated &&
           r.m.snapshot().descaling && !r.m.snapshot().steaming && !r.m.snapshot().standby && !r.m.snapshot().pastCoffee.open &&
           inForce(r.m).utility == profilePlace("descale") && !screenOf(r.m).profileScreen() && !inSettingsMode(r.m) && heaterSetpoint(r.m) == setpoint;
  };
  for (int turn : {1, 1, -1, -3, 5}) { turnActive(r.m, turn); r.wait(100); CHECK(same()); }
  select(r, 100); CHECK(same());
  r.wait(600); CHECK(same());
  select(r, 100); select(r, 100); r.wait(600); CHECK(same());
  select(r, LONG_PUSH_MS + 200); CHECK(same());
  toggleSettings(r.m); r.pass(); CHECK(same());
  for (int closed : {0, 1, 0, 1}) { pins[PIN_STEAM_SWITCH] = closed; r.wait(500); CHECK(same()); }
  for (const char *line : {"g flush\n", "g warm\n", "g turn 1\n", "g turn -2\n", "g push\n", "g long\n", "g defaults\n", "g steam 1\n", "g steam 0\n",
                           "s volume 33\n", "s @1 temp 95\n", "s boiler 0\n", "o 1\n", "c zero\n", "c flow\n"}) {
    const std::string reply = gesture(r, line);
    if (r.sensor || line[0] != 'c') SAYS_LINE(reply, LOCKED_IN);   // (without the transducer c says that first)
    r.wait(100);
    CHECK(same() && inForce(r.m).volume == volume && inForce(r.m).boiler);
  }
  if (why != PAUSE_NONE || !active) {      // else it pauses: below
    static const char *const FAULTS[] = {"transducer", "pump dimmer", "buttons"};
    SAYS_LINE(gesture(r, "g stop\n"), why < PAUSE_NO_SENSOR ? std::string(LOCKED_IN) :
                                      std::string("OK paused, Descale, ") + FAULTS[why - PAUSE_NO_SENSOR] + " fault\n");
    CHECK(same());
  }
  CHECK(!controlOf(r.m).profilesFree(t + PROFILE_CHANGE_IDLE_MS));
  Settings other = inForce(r.m);
  other.utility = 0;
  controlOf(r.m).settingsValidated(other);
  CHECK(same());
  if (fails != before) printf("   (%s)\n", where);
}

static void locked() {
  {   // before the first start: free
    Machine r;
    turnActive(r.m, 1); turnActive(r.m, 1); r.wait(5000);
    CHECK(inForce(r.m).utility == 0 && !r.m.snapshot().descaling && HEATERON);
  }
  for (int phase : {(int)FIRST, (int)SOAK, (int)RINSE, (int)REST, (int)RINSE_AGAIN, (int)GROUP}) {
    Machine r;
    r.to(phase);
    everythingRefused(r, "a phase");
    const std::string said = gesture(r, "g stop\n");
    CHECK(said.compare(0, 19, "OK paused, Descale,") == 0 && r.why() == PAUSE_BY_HAND && r.allOff());
    everythingRefused(r, "a pause");
    r.push();
    CHECK(r.why() == PAUSE_NONE && (PUMPON != 0) == pumpsIn(phase) && r.phase() == phase);
  }
  {
    Machine r;
    r.to(FILL_TANK);
    everythingRefused(r, "the wait");
    r.push();
    CHECK(r.until(CLOSE_WAND));
    r.wait(2000);
    everythingRefused(r, "the wait for the wand");
    r.rinse();
    CHECK(r.over(END_TIMER));
    // released: the flush, the profiles, the steam, as before
    pins[PIN_STEAM_SWITCH] = 0; r.wait(1000);
    CHECK(r.m.snapshot().steaming);
    pins[PIN_STEAM_SWITCH] = 1; r.wait(1000);
    r.push(); r.wait(1000);                // (ends the cooldown)
    turnActive(r.m, 1); turnActive(r.m, 1); r.wait(5000);
    CHECK(inForce(r.m).utility == 0);
    select(r, 100);
    CHECK(PUMPON && r.m.snapshot().state == EXTRACTION_FLUSHING);
  }
  printf("locked in it: ok\n");
}

enum Fault { SENSOR_LOST, DIMMER_SILENT, BUTTONS_LOST };

static void fault(Machine &r, int which, bool there) {
  if (which == SENSOR_LOST) r.sensor = !there;
  if (which == DIMMER_SILENT) stubDimmer.present = !there;
  if (which == BUTTONS_LOST) stubContactsLost = there;
}

// A fault pauses the programme where it is, wherever it is; the start button resumes it, only once the fault is over
static void pausedByAFault() {
  const PauseReason REASON[] = {PAUSE_NO_SENSOR, PAUSE_NO_DIMMER, PAUSE_NO_BUTTONS};
  const char *const SAID[] = {"transducer fault", "pump dimmer fault", "buttons fault"};
  for (int which = SENSOR_LOST; which <= BUTTONS_LOST; which++) {
    for (int phase = FIRST; phase <= GROUP; phase++) {
      if (phase == SECOND || phase == SOAK_AGAIN) continue;
      Machine r;
      const bool pumps = pumpsIn(phase), rinses = phase == RINSE || phase == RINSE_AGAIN;
      r.to(phase);
      const double before = phase == FIRST ? 0.0 : phase == RINSE ? ALL_DESCALER : phase == RINSE_AGAIN ? ALL_DESCALER + RINSED : phase == GROUP ? WHOLE - GROUPHEAD : r.pumped;
      if (phase == FIRST) while (r.pumped < 100.0) r.pass();
      if (rinses) while (r.pumped - before < RINSED - (which == DIMMER_SILENT ? 35.0 : 10.0)) r.pass();   // (3 s make a silence)
      if (phase == SOAK) r.wait(98000);
      calls.clear();
      fault(r, which, true); r.wait(5000);
      CHECK(r.runs() && r.phase() == phase && r.why() == REASON[which] && r.allOff() && r.m.snapshot().programmePaused);
      SAYS_LINE(topName(), "topName(Error,1)");
      const double pumped = r.pumped;
      const MachineSnapshot at = r.m.snapshot();
      CHECK(at.step == (phase == GROUP ? 5 : phase >= RINSE_AGAIN ? 4 : phase >= RINSE ? 3 : phase == FILL_TANK ? 2 : 1) && at.stepCount == 5);
      if (pumps) CHECK(at.preinfusionTenths > 0 && abs((int)at.preinfusionTenths - (int)(volumeOf(phase) - (pumped - before)) * 10) <= 15);

      r.push(); r.wait(500);                 // refused while it is there
      CHECK(r.runs() && r.phase() == phase && r.why() == REASON[which] && r.allOff());
      SAYS_LINE(gesture(r, "g start\n"), std::string("ERR ") + SAID[which] + "\n");
      if (which != BUTTONS_LOST) everythingRefused(r, SAID[which]);
      r.wait(HOUR);
      CHECK(r.runs() && r.phase() == phase && r.allOff() && !r.heated && !r.m.snapshot().standby && r.pumped == pumped);

      calls.clear();
      fault(r, which, false); r.wait(HOUR);  // over: nothing by itself
      CHECK(r.runs() && r.phase() == phase && r.allOff() && !r.heated && r.pumped == pumped);
      CHECK(r.m.snapshot().preinfusionTenths == at.preinfusionTenths && r.m.snapshot().phaseSecondsLeft == at.phaseSecondsLeft);
      if (phase == FILL_TANK) {
        CHECK(r.why() == PAUSE_FILL_TANK && dropBlinking(screenOf(r.m)));
        SAYS_LINE(topName(), "topName(Fill tank,1)");
      } else if (phase == CLOSE_WAND) {
        CHECK(r.why() == PAUSE_CLOSE_WAND && !dropBlinking(screenOf(r.m)));
        SAYS_LINE(topName(), "topName(Close wand,1)");
      } else {
        CHECK(r.why() == REASON[which]);
        SAYS_LINE(topName(), "");            // "Error" is still there
      }
      if (which != BUTTONS_LOST) everythingRefused(r, "the fault over");

      calls.clear();
      if (phase == CLOSE_WAND) r.wandOpen = false;
      r.push();
      CHECK(!r.m.snapshot().programmePaused && r.phase() == phase + waitsIn(phase) && (PUMPON != 0) == (pumps || waitsIn(phase)));
      r.wait(500);
      SAYS_LINE(topName(), "topName(Descale,0)");
      if (phase == FIRST) CHECK(r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5);
      if (phase == SOAK) {                   // its time stood still
        const unsigned long from = t;
        CHECK(r.until(SECOND) && abs((int)at.phaseSecondsLeft - (int)((t - from) / 1000)) <= 2 && at.phaseSecondsLeft > 490);
      }
      if (phase >= FILL_TANK) {
        r.rinse();
        CHECK(fabs(r.pumped - WHOLE) < 0.8 && !r.heated && r.over(END_TIMER));
      }
      stubDimmer = StubDimmer();
    }
  }
  printf("paused by a fault: ok\n");
}

// The pump stops in the pass that finds the fault, as before
static void pumpOffInThePass() {
  Machine r;
  r.to(FIRST);
  r.sensor = false;
  while (r.m.snapshot().pressureValid) { CHECK(PUMPON); r.pass(); }
  CHECK(r.allOff() && r.why() == PAUSE_NO_SENSOR);
  Machine b;
  b.to(FIRST);
  stubContactsLost = true; b.pass();
  CHECK(b.allOff() && b.why() == PAUSE_NO_BUTTONS);
  stubContactsLost = false;
  printf("off in the pass: ok\n");
}

// A fault that comes during another pause: the one of the hand becomes "Error" until the resume, the others keep what they wait for
static void faultDuringAPause() {
  for (int how = 0; how < 3; how++) {
    Machine r;
    r.to(FIRST);
    if (how == 0) r.push();
    if (how == 1) { r.wandOpen = false; r.wait(5000); CHECK(r.why() == PAUSE_WAND_CLOSED); }
    if (how == 2) { r.water = false; r.wait(10000); CHECK(r.why() == PAUSE_NO_WATER); }
    const double before = r.pumped;
    r.sensor = false; r.wait(5000);
    CHECK(r.why() == PAUSE_NO_SENSOR && r.phase() == FIRST && r.allOff());
    SAYS_LINE(topName(), "topName(Error,1)");
    r.push(); r.wait(500);
    CHECK(r.m.snapshot().programmePaused);
    r.wandOpen = r.water = r.sensor = true; r.wait(5000);
    CHECK(r.why() == (how == 0 ? PAUSE_NO_SENSOR : how == 1 ? PAUSE_WAND_CLOSED : PAUSE_NO_WATER) && r.pumped == before);
    SAYS_LINE(topName(), how == 0 ? "topName(Error,1)" : how == 1 ? "topName(Open wand,1)" : "topName(Descale,0)");
    r.push();
    CHECK(PUMPON && r.until(SOAK) && fabs(r.pumped - DESCALER) < 0.5);
  }
  printf("a fault during a pause: ok\n");
}

// The overpressure keeps its own rule: everything stopped until the machine restarts
static void overpressureEndsIt() {
  for (int phase : {(int)SOAK, (int)FILL_TANK, (int)RINSE, (int)REST}) {
    Machine r;
    r.to(phase);
    r.wandOpen = false; r.bar = PRESSURE_MAX_BAR + 0.3f; r.wait(1000);
    CHECK(r.endedLocked() && r.m.snapshot().pressureLocked && extractionOf(r.m).endReason() == END_OVERPRESSURE);
    r.bar = 0.0f; r.wait(1000);
    everythingRefused(r, "the overpressure");
    for (int i = 0; i < 3; i++) { r.push(); r.wait(500); }
    CHECK(r.endedLocked() && r.m.snapshot().pressureLocked);
  }
  printf("the overpressure: ok\n");
}

// The limit of the whole programme, that only a loop that hung can reach: a pause, not the end
static void neverTooLong() {
  Machine r;
  r.to(SOAK);
  t += 3000000UL; r.pass();
  CHECK(r.runs() && r.phase() == SECOND && r.why() == PAUSE_BY_HAND && r.allOff() && r.m.snapshot().step == 2);
  r.push();
  CHECK(PUMPON && r.until(SOAK_AGAIN) && r.until(FILL_TANK) && fabs(r.pumped - ALL_DESCALER) < 1.0);
  r.wait(2000); r.push(); r.rinse();
  CHECK(fabs(r.pumped - WHOLE) < 1.0 && r.over(END_TIMER));
  printf("too long: ok\n");
}

// The ways out that are not the end of the rinse: the ON/OFF switch of a board that stays powered, the power cut. A restart by the network waits.
static void switchedOffAndOn() {
  for (int how = 0; how < 3; how++) {      // in a phase, in the wait, after a fault
    Machine r;
    r.to(how == 1 ? FILL_TANK : FIRST);
    if (how == 2) { r.sensor = false; r.wait(5000); CHECK(r.why() == PAUSE_NO_SENSOR); r.sensor = true; }
    stubRestarts = 0;
    controlOf(r.m).askRestart();
    if (how != 0) r.wait(HOUR);
    CHECK(stubRestarts == 0 && r.m.snapshot().descaling);
    stubMachineOff = true; r.wait(MACHINE_SWITCH_HOLD_MS + 200);
    CHECK(!r.m.snapshot().descaling && !extractionOf(r.m).isActive() && r.allOff() && !HEATERON && inForce(r.m).utility == 0);
    stubMachineOff = false; r.wait(15000);
    CHECK(stubRestarts > 0);
    CoffeeMachine again;                   // the board restarts, on the same flash
    again.begin();
    for (int i = 0; i < 250; i++) pressureWindows(again, 0.0f, 1);
    CHECK(!again.snapshot().descaling && inForce(again).utility == 0 && HEATERON);
  }
  printf("switched off and on: ok\n");
}

static void waitForTheOwner() {
  {   // two quick pushes: the rinse starts, then pauses, with nothing lost; a third goes on
    Machine r;
    r.to(FILL_TANK);
    const double before = r.pumped;
    r.push(); r.push();
    CHECK(r.phase() == RINSE && r.why() == PAUSE_BY_HAND && r.allOff());
    r.wait(1000);
    r.push(); r.wait(1000);
    CHECK(PUMPON && r.phase() == RINSE);
    r.rinse();
    CHECK(r.over(END_TIMER) && fabs(r.pumped - before - 2 * RINSED - GROUPHEAD) < 0.5);
  }
  {   // the console: what it waits for, and its start
    Machine r;
    r.to(FILL_TANK);
    SAYS_LINE(gesture(r, "g warm\n"), LOCKED_IN);
    SAYS_LINE(gesture(r, "g flush\n"), LOCKED_IN);
    CHECK(r.why() == PAUSE_FILL_TANK && r.allOff());
    CHECK(gesture(r, "g start\n").compare(0, 14, "OK Descale, 90") == 0 && r.phase() == RINSE && PUMPON);
  }
  printf("the wait for the owner: ok\n");
}

// The start and a turn of the encoder read in the same pass, judged on the snapshot of the pass before: the screen stays on "Descale"
static void startAndTurnTogether() {
  for (int turn : {1, -1, 3}) {
    Machine r;
    const int coffee = inForce(r.m).profile;
    look(r.m);
    pressStart(uiOf(r.m));
    turnActive(uiOf(r.m), turn); turnActive(uiOf(r.m), turn);
    r.pass(); r.wait(3000);
    CHECK(PUMPON && r.m.snapshot().descaling && inForce(r.m).utility == profilePlace("descale") && inForce(r.m).profile == coffee);
    CHECK(settings(r.m).utility == profilePlace("descale") && settings(r.m).profile == coffee && !screenOf(r.m).profileScreen());
    CHECK(volumeTagShown(screenOf(r.m)) == PHASE_TAG_WATER_PUMP && !r.m.snapshot().pastCoffee.open);
    SAYS_LINE(topName(), "topName(Descale,0)");
    r.wandOpen = false; r.wait(10000);
    SAYS_LINE(topName(), "topName(Open wand,1)");
  }
  printf("the start and a turn together: ok\n");
}

// A push meant for the soak that has just ended does not start the rinse; Tuning.h says for how long
static void pushTooSoon() {
  Machine r;
  r.start();
  for (int i = SOAK; i <= FILL_TANK; i++) CHECK(r.until(i));
  for (int i = 0; i < 5; i++) {
    r.push(); r.wait(200);
    CHECK(r.why() == PAUSE_FILL_TANK && r.phase() == FILL_TANK && r.allOff());
  }
  r.wait(FILL_TANK_PUSH_IGNORED_MS - 1000);
  r.push();
  CHECK(PUMPON && r.phase() == RINSE);
  r.push(); r.wait(100); r.push();       // nowhere else
  CHECK(PUMPON);
  // nor does one meant for the rinse, once it waits for the wand
  CHECK(r.until(CLOSE_WAND));
  r.push(); r.wait(200);
  CHECK(r.why() == PAUSE_CLOSE_WAND && r.phase() == CLOSE_WAND && r.allOff());
  r.wandOpen = false; r.wait(FILL_TANK_PUSH_IGNORED_MS);
  r.push();
  CHECK(PUMPON && r.phase() == GROUP);
  printf("a push too soon: ok\n");
}

// The water of the grouphead: paused by hand, without water, against a blind basket; each time it goes on for what is left, and the machine stays locked
static void groupheadRinse() {
  for (int how = 0; how < 3; how++) {
    Machine r;
    r.blind = how == 2;
    r.to(GROUP);
    r.highest = 0.0f;
    if (how == 0) r.push();
    if (how == 1) r.water = false;
    r.wait(100000);
    const PauseReason why = r.why();
    CHECK(how == 0 ? why == PAUSE_BY_HAND && r.allOff() : how == 1 ? why == PAUSE_NO_WATER : why == PAUSE_NO_WATER || why == PAUSE_LOW_FLOW);
    CHECK(!PUMPON && r.runs() && r.m.snapshot().descaling && !r.m.snapshot().basketMissing && !r.m.snapshot().pressureLocked && !r.heated);
    CHECK(r.highest < UTILITY_PRESSURE_BAR + 1.0f);
    r.wait(HOUR);
    CHECK(r.runs() && !PUMPON && r.m.snapshot().descaling && !r.heated);
    r.water = true; r.blind = false;
    r.push();
    CHECK(PUMPON && pins[PIN_VALVE_RELAY] == 1);
    r.rinse();
    CHECK(r.over(END_TIMER) && (how == 2 || fabs(r.pumped - WHOLE) < 0.8));   // (the mock counts what leaks by a blind basket)
  }
  printf("the grouphead: ok\n");
}

// As "Clean": not without a pressure to trust, no flush nor warm up
static void refusals() {
  Machine r;
  select(r, 100);
  r.wait(1000);
  CHECK(!r.runs() && r.pumped == 0.0);
  SAYS_LINE(gesture(r, "g flush\n"), "ERR no flush with a cleaning program\n");
  SAYS_LINE(gesture(r, "g warm\n"), "ERR no warm up with a cleaning program\n");
  r.sensor = false;
  r.wait(5000);
  r.push(); r.wait(1000);
  CHECK(!r.runs() && r.pumped == 0.0 && r.allOff());
  printf("refused: ok\n");
}

int main() {
  SPI.hook = answer;
  wholeProgramme();
  leakDoesNotCount();
  pausedInAVolume();
  wandClosed();
  slowFlow();
  emptyTank();
  locked();
  pausedByAFault();
  pumpOffInThePass();
  faultDuringAPause();
  overpressureEndsIt();
  neverTooLong();
  startAndTurnTogether();
  switchedOffAndOn();
  waitForTheOwner();
  pushTooSoon();
  groupheadRinse();
  refusals();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
