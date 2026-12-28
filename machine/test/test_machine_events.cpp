// The lines the machine says by itself (model/MachineEvents.h, console/ConsoleEvents.h): TARE, S ..., S END / S DROP, NEWSHOT. Their exact
// text, their order, and the moment of each: how many blocks of the data flash were written before it, whether the pump was on, how long
// a reader that stalls is waited for. The bridge, the app and the journal page read these lines. The text of a sample itself is in
// test_machine_samples.cpp.
#include "MachineRig.h"

// Where the console goes: each line is kept with what the machine was when it came
struct Said { std::string text; int blocks; bool pump; };
struct Recorder : ConsoleDestination {
  std::vector<Said> lines; std::string open;
  int room() override { return Serial.availableForWrite(); }
  void write(const uint8_t *bytes, size_t size) override {
    for (size_t i = 0; i < size; i++) {
      if (bytes[i] != '\n') { open += (char)bytes[i]; continue; }
      lines.push_back({open, EEPROM.blockOps, PUMPON}); open.clear();
    }
  }
  void flush() override {}
};
static Recorder rec;
static void clearSaid() { rec.lines.clear(); rec.open.clear(); EEPROM.blockOps = 0; }
static bool isSample(const std::string &s) { return s.compare(0, 2, "S ") == 0 && s[2] >= '0' && s[2] <= '9'; }

static float weight = 0.0f;
static void pass(CoffeeMachine &m) {
  t += 10;
  if (t % 100 == 0) { char s[24]; snprintf(s, sizeof s, "w %.1f\n", weight); Serial.in += s; }
  if (PUMPON) { flowOf(m).in += 0.05f; weight += 0.04f; }
  m.update();
}
static void feed(CoffeeMachine &m, int ms) { for (int i = 0; i < ms / 10; i++) pass(m); }
static void begin(CoffeeMachine &m) {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  { SettingsStore st; st.load(); SAVE(st, preinfusion, 0); SAVE(st, preinfusionWait, 0); SAVE(st, volume, 20); }
  pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1; encSet(1, 1); probeAt(93.0);
  Serial.in.clear(); Serial.room = 1 << 20; weight = 0.0f; t = 1000;
  m.begin(); feed(m, 15000);
}
// A coffee whose line is made and waits for its write: the start that follows has everything to do
static void coffeeNotWritten(CoffeeMachine &m) {
  weight = 0.0f; feed(m, 300); pressStart(m);
  for (int i = 0; i < 6000 && !journalOf(m).writePending(); i++) pass(m);
  CHECK(journalOf(m).writePending());
}
// A setting changed and not written yet: one more block for the start
static void settingWaits(CoffeeMachine &m) { setDraft(m, &Settings::volume, settings(m).volume == 20 ? 21 : 20); }

// A push with everything to do: the tare is asked before any write and with the pump still off, then the end of the samples of the coffee
// before, once its line is written, then the pump, all in the push; the first sample comes with the pass that follows
static void startOrder() {
  CoffeeMachine m; begin(m); coffeeNotWritten(m); settingWaits(m);
  weight = 50.0f; controlOf(m).scaleWeight(50.0f, t);
  clearSaid(); pressStart(m);
  CHECK(PUMPON && extractionOf(m).isActive());
  CHECK(rec.lines.size() == 2);
  CHECK(rec.lines[0].text == "TARE" && rec.lines[0].blocks == 0 && !rec.lines[0].pump);
  CHECK(rec.lines[1].text == "S END 0" && rec.lines[1].blocks >= 2 && !rec.lines[1].pump);   // the settings and the line of the journal
  const int blocks = EEPROM.blockOps;
  pass(m);
  CHECK(rec.lines.size() == 3 && isSample(rec.lines[2].text) && rec.lines[2].text.compare(0, 4, "S 0 ") == 0 && rec.lines[2].pump);
  CHECK(EEPROM.blockOps == blocks);
  printf("start: %s (%d) / %s (%d) / %s (%d): ok\n", rec.lines[0].text.c_str(), rec.lines[0].blocks, rec.lines[1].text.c_str(), rec.lines[1].blocks, rec.lines[2].text.c_str(), rec.lines[2].blocks);
}

// The end of a coffee: nothing but samples while it runs, then S END and NEWSHOT in the same pass, the pump off, after every write
static void endOrder() {
  CoffeeMachine m; begin(m); weight = 0.0f; clearSaid(); pressStart(m);
  CHECK(rec.lines.empty());   // the scale at 0: no tare
  bool together = false; size_t before = 0;
  for (int i = 0; i < 6000 && !together; i++) {
    before = rec.lines.size(); pass(m);
    together = rec.lines.size() == before + 2;
    if (!together) CHECK(rec.lines.size() <= before + 1 && (rec.lines.size() == before || isSample(rec.lines.back().text)));
  }
  CHECK(together && rec.lines[before].text == "S END 0" && rec.lines[before + 1].text == "NEWSHOT");
  CHECK(!PUMPON && !journalOf(m).writePending() && !journalOf(m).curvePending() && !learningOf(m).writePending());
  // written before, not between nor after
  const int blocks = rec.lines[before].blocks; CHECK(blocks >= 2 && rec.lines[before + 1].blocks == blocks);
  // the weight of the cup entered later: the journal again, no second end
  clearSaid(); journalOf(m).setLastCal(20); feed(m, 3000);
  CHECK(rec.lines.size() == 1 && rec.lines[0].text == "NEWSHOT" && rec.lines[0].blocks >= 1);
  // stopped by hand: dropped
  weight = 0.0f; feed(m, 300); pressStart(m); feed(m, 3000); pressStart(m); CHECK(!PUMPON); clearSaid();
  for (int i = 0; i < 6000 && (rec.lines.empty() || isSample(rec.lines.back().text)); i++) pass(m);
  CHECK(rec.lines.size() >= 2 && rec.lines[rec.lines.size() - 2].text == "S DROP" && rec.lines.back().text == "NEWSHOT");
  printf("end: S END, NEWSHOT in one pass after %d blocks; CAL; S DROP: ok\n", blocks);
}

// The reader stalls at the push: the two lines of a start share the short wait of one pass, and the pump is on at the end of it. At
// rest the two lines of the end share the long one.
static void stalled() {
  CoffeeMachine m; begin(m); coffeeNotWritten(m);
  weight = 50.0f; controlOf(m).scaleWeight(50.0f, t);
  consolePassStart(false); stubMillisStep = 1; Serial.room = 0; clearSaid();
  unsigned long at = t; pressStart(m); unsigned long waited = t - at; stubMillisStep = 0;
  CHECK(PUMPON && waited >= CONSOLE_PASS_BUSY_MS && waited < CONSOLE_PASS_BUSY_MS + 60);
  CHECK(rec.lines.empty() && rec.open.empty());   // nothing, and no half of a line
  t = (t + 9) / 10 * 10; Serial.room = 1 << 20;
  pressStart(m); feed(m, 20000);

  CHECK(!journalOf(m).writePending() && !journalOf(m).curvePending()); weight = 0.0f; feed(m, 300); pressStart(m);
  for (int i = 0; i < 6000 && !(journalOf(m).writePending()); i++) pass(m);
  Serial.room = 0; clearSaid(); unsigned long longest = 0;
  for (int i = 0; i < 100; i++) { at = t; Serial.in.clear(); t += 10; m.update(); if (t - at - 10 > longest) longest = t - at - 10; }
  t = (t + 9) / 10 * 10; Serial.room = 1 << 20;
  CHECK(longest == CONSOLE_PASS_IDLE_MS && rec.lines.empty() && rec.open.empty());
  printf("reader stalled: %lu ms at a start, %lu ms at rest: ok\n", waited, longest);
}

// The journal is being sent, in the middle of a line: the line is ended first, each event has a line of its own
static void inTheMiddleOfAJournal() {
  CoffeeMachine m; begin(m); coffeeNotWritten(m); feed(m, 8000); coffeeNotWritten(m);
  controlOf(m).scaleWeight(50.0f, t);
  EEPROM.failOps = 100000;   // the line of the last coffee cannot be written: it still waits when the journal is asked
  clearSaid(); Serial.in = "j"; Serial.room = 7; stubMillisStep = 1;   // a few bytes per pass
  for (int i = 0; i < 200 && rec.open.empty(); i++) { t += 10; m.update(); }
  stubMillisStep = 0; t = (t + 9) / 10 * 10;
  CHECK(!rec.open.empty() && consoleOf(m).sendingJournal() && journalOf(m).writePending());
  EEPROM.failOps = 0;
  Serial.room = 1 << 20; const std::string start = rec.open; const size_t before = rec.lines.size(); pressStart(m);
  CHECK(rec.lines.size() == before + 3);
  CHECK(rec.lines[before].text.size() > start.size() && rec.lines[before].text.compare(0, start.size(), start) == 0);
  CHECK(rec.lines[before + 1].text == "TARE" && rec.lines[before + 2].text == "S END 1");
  printf("in the middle of a journal: ok\n");
}

int main() {
  SPI.hook = answer; consoleSetDestination(&rec);
  startOrder(); endOrder(); stalled(); inTheMiddleOfAJournal();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
