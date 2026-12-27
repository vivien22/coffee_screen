// The water of a flush on the screen (decided by the user 2026-12-27): from 0 with its tenths while it runs, then the target at once; the volume of
// a coffee whose result is shown stays; a warm up goes on from it. And what a flush must leave alone.
#include "MachineRig.h"

static const float FLUSH_ML_PER_S = 7.0f;
static const uint8_t AUTO = 0, MANUAL = 2;   // slots

struct Machine {
  CoffeeMachine m;
  bool scale = false;

  explicit Machine(uint8_t slot = AUTO) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    store.load();
    SAVE(store, profile, profileIndexOfSlot(slot));
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(3000);
    calls.clear();
  }
  void pass() {   // 20 ms: free water while the pump runs
    if (PUMPON) flowOf(m).in += FLUSH_ML_PER_S * 0.02f;
    if (scale) Serial.in += "w 12.0\n";
    pressureWindows(m, 1.0f, 1);
  }
  void wait(unsigned long ms) { for (unsigned long end = t + ms; t < end;) pass(); }
  void select() { pushSelect(m, PUSH_SHORT); }
  bool flushing() { return PUMPON && m.snapshot().state == EXTRACTION_FLUSHING; }
  int shown() { return volumeShown(screenOf(m)); }
  bool tenths() { return volumeInTenths(screenOf(m)); }
};

static std::string volume(int value, TextSize size, PhaseTag tag, bool whole) {
  char text[40];
  snprintf(text, sizeof(text), "vol(%d,%d,%d,%d)", value, size, tag, whole);
  return text;
}

// From rest, for a profile: the field at 0.0 at once, then the water, then the target
static void fromRest(uint8_t slot, int target) {
  Machine r(slot);
  CHECK(r.shown() == target && !r.tenths());
  const ExtractionController &extraction = extractionOf(r.m);
  const uint16_t coffeeMl = extraction.volumeTenths(), coffeeSeconds = extraction.durationSeconds();
  calls.clear();
  r.select();
  r.pass();
  CHECK(r.flushing() && r.shown() == 0 && r.tenths());
  CHECK(has(volume(0, TEXT_SIZE_LARGE, PHASE_TAG_TENTHS, true).c_str()));   // drawn whole: its unit and its zone changed

  int last = 0, changes = 0;
  unsigned long changedAt = t;
  const unsigned long start = t;
  while (r.flushing()) {
    calls.clear();
    r.pass();
    if (!r.flushing()) break;
    CHECK(r.shown() == r.m.snapshot().flushTenths && r.shown() >= last && r.tenths());
    CHECK(!has(volume(target, TEXT_SIZE_LARGE, PHASE_TAG_NONE, true).c_str()));
    if (r.shown() != last) {
      CHECK(changes == 0 || t - changedAt >= VOLUME_PERIOD_MS);   // no more often than the volume of an extraction
      CHECK(abs(r.shown() - (int)((t - start) * FLUSH_ML_PER_S / 100.0f)) <= 3);
      changedAt = t; changes++; last = r.shown();
    }
  }
  CHECK(changes >= 15 && last > 300);

  // the pass of its end: the target, and no result
  CHECK(r.shown() == target && !r.tenths() && !resultShown(r.m) && !PUMPON);
  CHECK(extraction.volumeTenths() == coffeeMl && extraction.durationSeconds() == coffeeSeconds && extraction.endReason() == END_NONE);
  r.wait(5000);
  CHECK(r.shown() == target);
  Journal journal; JournalEntry e;
  CHECK(!journal.read(0, e) && !calOffered(r.m));

  // the next one starts from 0 again; stopped by hand it is the same
  r.select(); r.pass();
  CHECK(r.flushing() && r.shown() == 0);
  r.wait(1500);
  CHECK(r.shown() > 70);
  r.select(); r.pass();
  CHECK(!PUMPON && r.shown() == target && !r.tenths());
}

// Over a result: the volume of the coffee stays, during the flush and after it
static void overResult() {
  Machine r;
  pressStart(r.m);
  r.wait(12000);
  pressStart(r.m);
  r.wait(8000);
  CHECK(resultShown(r.m) && !r.m.snapshot().active);
  const int coffee = r.shown();
  const uint16_t ml = extractionOf(r.m).volumeTenths();
  r.select();
  while (r.pass(), r.flushing()) CHECK(r.shown() == coffee && r.tenths());
  CHECK(resultShown(r.m) && r.shown() == coffee && ml == extractionOf(r.m).volumeTenths());
  printf("over a result: ok\n");
}

// It becomes a warm up: the number goes on
static void intoWarm() {
  Machine r;
  r.select();
  r.wait(2100);
  const int flushed = r.shown();
  CHECK(flushed > 100);
  pushSelect(r.m, PUSH_LONG);
  int last = flushed;
  for (int i = 0; i < 100; i++) {
    r.pass();
    CHECK(r.m.snapshot().state == EXTRACTION_WARMING && r.shown() >= last && r.shown() - last <= 25 && r.tenths());   // (250 ms of water: 17.5)
    last = r.shown();
  }
  CHECK(abs(last - (int)(4100 * FLUSH_ML_PER_S / 100)) < 25);
  printf("into a warm up: ok\n");
}

// With the scale the field is its display, as during a warm up; the unit under it is ml, for the water that is there once the weights stop
static void withScale() {
  Machine r;
  r.scale = true;
  r.wait(3000);
  r.select();
  r.wait(1000);
  calls.clear();
  r.wait(500);
  const std::string weight = "vol(120,";
  for (const std::string &call : calls) CHECK(call.compare(0, 4, "vol(") != 0 || call.compare(0, weight.size(), weight) == 0);
  CHECK(r.flushing() && !volumeInGrams(screenOf(r.m)));
  printf("with the scale: ok\n");
}

int main() {
  SPI.hook = answer;
  fromRest(AUTO, 40);
  fromRest(MANUAL, 0);
  printf("from rest: ok\n");
  overResult();
  intoWarm();
  withScale();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails != 0;
}
