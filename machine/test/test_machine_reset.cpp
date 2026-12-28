// The select button held in the navigation of the settings mode puts the settings of the chosen profile back to their defaults (asked by the user
// 2026-12-27): what the hold shows, what gives it up, what is put back and what is not. By hand, then from the console ("g defaults"),
// and with the line of the button Reset of the page ("s @<slot> defaults 1"), which must do the same for the profile it names.
#include "MachineRig.h"

static const uint8_t AUTO = 0, MANUAL = 2, TIME = 3, FLAT = 6;   // slots

static bool same(const ProfileValues &a, const ProfileValues &b) {
  return a.temperature == b.temperature && a.volume == b.volume && a.preinfusion == b.preinfusion && a.preinfusionWait == b.preinfusionWait &&
         a.flowLimit == b.flowLimit && a.pressureBar == b.pressureBar && a.preinfusionPump == b.preinfusionPump &&
         a.preinfusionTimeout == b.preinfusionTimeout && a.loss == b.loss;
}

// Every setting away from its default, in every profile, and something learned for each
struct Machine {
  CoffeeMachine m;
  uint8_t slot;

  explicit Machine(uint8_t chosen) : slot(chosen) {
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    SettingsStore store;
    Settings s = store.load();
    for (uint8_t i = 0; i < PROFILE_SLOTS; i++) {
      ProfileValues &values = s.stored[i];
      values = {89, 55, 7, 3, 25, (int16_t)(profileDefaults(i).pressureBar ? 4 : 0), 77, 21, 9.5f};
    }
    s.profile = profileIndexOfSlot(slot);
    s.apply(s.stored[slot]);
    s.flush = 7;
    s.warm = 77;
    s.steamingTemperature = 131;
    s.timeSeconds = 44;
    s.standbyMinutes = 44;
    store.save(s);
    store.saveRemote(s);   // as on a machine in use: a change from the console writes these too
    for (uint8_t i = 0; i < profileCount(); i++) {
      if (profileAt(i).utility) continue;
      store.saveProfileStopDelay(i, 0.9f);
      store.saveBarLoss(i, 2.0f);
      store.saveFirstDrop(i, 6.0f, 3.0f);
    }
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(3000);
    CHECK(inForce(m).slot() == slot && !isDefault());
  }
  void wait(unsigned long ms) { for (unsigned long end = t + ms; t < end;) step(m, 10); }
  void select(bool down) { pins[PIN_SELECT_BUTTON] = down ? 0 : 1; }
  void enter() { controlOf(m).activity(t); toggleSettings(m); wait(1500); CHECK(inSettingsMode(m) && !editingParameter(m)); }
  // The button goes down, and is held that long since the push counted
  void hold(unsigned long ms) { select(true); wait(PUSH_BUTTON_DEBOUNCE_MS + 10 + ms); }
  void release(unsigned long ms = 600) { select(false); wait(ms); }
  // What is lit from 12 o'clock when the ring is one whole circle, -1 when it is the parts of the navigation (a gap between two) or empty
  int gauge() {
    int lit = 0;
    for (int slice = 0; slice < ARC_SEGMENTS; slice++) {
      const ArcLook look = ringLook(screenOf(m), slice);
      if (look == ARC_OFF) return -1;
      lit += look == ARC_LIT;
    }
    return lit;
  }
  void navigateTo(ActiveParameter parameter) {
    for (int i = 0; i < PARAMETER_COUNT && activeParameter(m) != parameter; i++) { navigate(m, 1); wait(20); }
    CHECK(activeParameter(m) == parameter);
    controlOf(m).activity(t);   // (these gestures do not go through the encoder)
    wait(1000);
  }
  bool isDefault() { return same(inForce(m).current(), profileDefaults(slot)); }
};

// What the flash has, but for the records of one slot: its settings and its loss
static std::string flashBut(uint8_t slot) {
  std::string bytes((const char *)EEPROM.mem, sizeof(EEPROM.mem));
  bytes.replace(PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE, PROFILE_RECORD_SIZE, PROFILE_RECORD_SIZE, '-');
  bytes.replace(learnedAddress(slot, LEARNED_LOSS), sizeof(float), sizeof(float), '-');
  return bytes;
}

static void held(uint8_t slot) {
  Machine r(slot);
  r.enter();
  const ActiveParameter parameter = activeParameter(r.m);
  const std::string others = flashBut(slot);

  // A short push, even a slow one (0.35 s), shows nothing and still edits
  r.select(true);
  for (int i = 0; i < 35; i++) { step(r.m, 10); CHECK(r.gauge() < 0); }
  r.release();
  CHECK(editingParameter(r.m));

  // In the edit, a push validates however long it is held
  r.hold(SETTINGS_RESET_HOLD_MS + 500);
  CHECK(editingParameter(r.m) && !r.isDefault());
  r.release();
  CHECK(inSettingsMode(r.m) && !editingParameter(r.m) && !r.isDefault());

  // Given up: the ring has filled, goes back to its parts, and nothing else happens
  r.hold((SETTINGS_RESET_ARC_AFTER_MS + SETTINGS_RESET_HOLD_MS) / 2);
  CHECK(abs(r.gauge() - ARC_SEGMENTS / 2) <= 3);
  r.release();
  CHECK(r.gauge() < 0 && inSettingsMode(r.m) && !editingParameter(r.m) && !r.isDefault());
  r.hold(100);   // ...nor is a push that follows the second one of a double push
  r.release();
  CHECK(editingParameter(r.m));
  r.hold(100);
  r.release();

  // To its end: the ring never goes back, and is full
  r.select(true);
  int last = 0;
  while (!r.isDefault() && r.gauge() >= last - 1) { last = max(last, r.gauge()); step(r.m, 10); }
  CHECK(r.isDefault() && last >= ARC_SEGMENTS - 4);
  CHECK(same(settings(r.m).current(), profileDefaults(slot)));
  r.wait(1000);
  CHECK(r.gauge() < 0 && inSettingsMode(r.m) && !editingParameter(r.m) && activeParameter(r.m) == parameter);
  CHECK(same(settings(r.m).current(), profileDefaults(slot)));   // the loss too: the draft follows the control
  CHECK(volumeShown(screenOf(r.m)) == editor(r.m).readyVolume() && durationShown(screenOf(r.m)) == editor(r.m).readyDuration());
  r.release();
  CHECK(inSettingsMode(r.m) && !editingParameter(r.m));

  // Kept, with the rest as it was
  r.wait(SETTINGS_MODE_TIMEOUT_MS + SETTINGS_SAVE_DELAY_MS + 500);
  CHECK(!inSettingsMode(r.m) && !PUMPON);
  const Settings kept = SettingsStore().load();
  CHECK(same(kept.stored[slot], profileDefaults(slot)));
  CHECK(kept.flush == 7 && kept.warm == 77 && kept.steamingTemperature == 131);
  CHECK(kept.timeSeconds == (slot == TIME ? (int)profileTimeSeconds() : 44));
  if (slot != TIME) CHECK(flashBut(slot) == others);   // (the duration of "Time" is with the settings of the machine)
  CHECK(SettingsStore().loadProfileStopDelay((uint8_t)kept.profile) == 0.9f && SettingsStore().loadBarLoss((uint8_t)kept.profile) == 2.0f);
}

// The parameter shown stays when the profile still has it, else the first one is shown
static void parameterGone() {
  for (uint8_t slot : {AUTO, FLAT}) {
    Machine r(slot);
    r.enter();
    r.navigateTo(PARAMETER_PREINFUSION_WAIT);
    r.hold(SETTINGS_RESET_HOLD_MS + 100);
    r.release();
    CHECK(activeParameter(r.m) == (profileDefaults(slot).preinfusion > 0 ? PARAMETER_PREINFUSION_WAIT : PARAMETER_VOLUME));
  }
  Machine r(AUTO);
  r.enter();
  r.navigateTo(PARAMETER_TEMPERATURE);
  r.hold(SETTINGS_RESET_HOLD_MS + 100);
  CHECK(activeParameter(r.m) == PARAMETER_TEMPERATURE && settings(r.m).temperature == DEFAULT_TEMPERATURE);
  r.release();
}

static void cancelled() {
  {   // the start button: the mode is left, a coffee starts, with the settings as they were
    Machine r(AUTO);
    r.enter();
    r.hold(1500);
    pins[PIN_START_BUTTON] = 0; r.wait(100); pins[PIN_START_BUTTON] = 1;
    CHECK(!inSettingsMode(r.m) && PUMPON);
    r.wait(3000);
    CHECK(!r.isDefault());
    r.release();
    CHECK(!r.isDefault() && r.m.snapshot().state <= EXTRACTION_RUNNING && PUMPON);
  }
  {   // the steam switch
    Machine r(AUTO);
    r.enter();
    r.hold(1500);
    pins[PIN_STEAM_SWITCH] = 0;
    r.wait(3000);
    CHECK(!inSettingsMode(r.m) && r.m.snapshot().steaming && !r.isDefault());
    r.release();
    CHECK(!r.isDefault() && r.m.snapshot().steaming);
  }
  {   // the mode left by the encoder and entered again under the finger: the hold is over
    Machine r(AUTO);
    r.enter();
    r.hold(500);
    toggleSettings(r.m);
    r.wait(500);
    toggleSettings(r.m);
    r.wait(SETTINGS_RESET_HOLD_MS);
    CHECK(inSettingsMode(r.m) && r.gauge() < 0 && !r.isDefault());
    r.release();
    CHECK(!editingParameter(r.m) && !r.isDefault());
  }
  {   // outside the mode, the hold is the one of the warm up
    Machine r(AUTO);
    r.hold(SETTINGS_RESET_HOLD_MS + 500);
    CHECK(r.m.snapshot().state == EXTRACTION_WARMING && !r.isDefault());
    r.release();
  }
}

// The first line the machine answers to a line of the console
static std::string answerTo(Machine &r, const std::string &line) {
  Serial.out.clear();
  Serial.in = line + "\n";
  r.wait(50);
  const std::string text = said();
  return text.substr(0, text.find('\n'));
}
static std::string resetLine(uint8_t slot) { return "s @" + std::to_string(slot) + " defaults 1"; }
// The data flash without the block of the journal, which holds the log of the starts: what was learned, the curves, the settings
static std::string keptFlash() { return std::string((const char *)EEPROM.mem + LEARNED_ADDRESS, sizeof(EEPROM.mem) - LEARNED_ADDRESS); }

static void fromTheConsole() {
  Machine r(FLAT);
  const auto says = [&](const char *line) { return answerTo(r, line); };
  CHECK(says("g defaults") == "ERR nothing changed: rest, profile Flat" && !PUMPON && !r.isDefault());
  says("g long");
  says("g flush");
  CHECK(says("g defaults").find("ERR nothing changed: edit volume 55") == 0 && editingParameter(r.m) && !r.isDefault());
  says("g flush");
  CHECK(says("g defaults") == "OK defaults: settings volume " + std::to_string(profileDefaults(FLAT).volume));
  CHECK(r.isDefault() && inSettingsMode(r.m) && !editingParameter(r.m));
}

// The last drops of a coffee are counted with the loss it began with: no reset meanwhile, and no ring that would promise one
static void duringTheDrops() {
  Machine r(AUTO);
  pressStart(r.m);
  for (int i = 0; i < 500; i++) { flowOf(r.m).in += 0.05f; step(r.m, 20); }
  pressStart(r.m);
  step(r.m, 20);
  CHECK(!r.m.snapshot().active && r.m.snapshot().settlePending);
  controlOf(r.m).activity(t);
  toggleSettings(r.m);
  CHECK(inSettingsMode(r.m));
  r.select(true);
  while (r.m.snapshot().settlePending) { step(r.m, 10); CHECK(r.gauge() < 0 || !r.m.snapshot().settlePending); }
  CHECK(!r.isDefault());
  r.release();
}

// The page, on the profile of the machine: what was learned and the settings are kept, byte for byte, as the hold leaves them
static void pageAsTheHold(uint8_t slot) {
  std::string byHand;
  {
    Machine r(slot);
    r.enter();
    r.hold(SETTINGS_RESET_HOLD_MS + 100);
    r.release();
    r.wait(SETTINGS_MODE_TIMEOUT_MS + SETTINGS_SAVE_DELAY_MS + 500);
    CHECK(r.isDefault());
    byHand = keptFlash();
  }
  Machine r(slot);
  const std::string before = keptFlash();
  CHECK(answerTo(r, resetLine(slot)) == "OK defaults 1");
  CHECK(keptFlash() == byHand && byHand != before);   // written when it says OK: no wait
  CHECK(r.isDefault() && same(settings(r.m).current(), profileDefaults(slot)) && !inSettingsMode(r.m) && !PUMPON);
}

// The page on another profile than the one of the machine: that one only, and the machine keeps its profile and its values
static void pageOnAnotherProfile(uint8_t chosen, uint8_t slot) {
  Machine r(chosen);
  const ProfileValues mine = inForce(r.m).current();
  const std::string others = flashBut(slot);
  CHECK(answerTo(r, resetLine(slot)) == "OK defaults 1");
  CHECK(inForce(r.m).slot() == chosen && same(inForce(r.m).current(), mine) && same(settings(r.m).current(), mine));
  const Settings kept = SettingsStore().load();
  CHECK(kept.slot() == chosen && same(kept.stored[slot], profileDefaults(slot)));
  CHECK(kept.timeSeconds == (slot == TIME ? (int)profileTimeSeconds() : 44));
  if (slot != TIME) CHECK(flashBut(slot) == others);
  Serial.out.clear();
  Serial.in = "s @" + std::to_string(slot) + "\n";
  r.wait(50);
  CHECK(said().find("SET temp " + std::to_string(DEFAULT_TEMPERATURE) + " ") != std::string::npos);   // what the page reads next
}

static void pageRefused() {
  {
    Machine r(FLAT);
    const std::string before = keptFlash();
    CHECK(answerTo(r, "s defaults 1") == "ERR syntax: s @<slot> defaults 1");
    CHECK(answerTo(r, "s @6 defaults 0") == "ERR bad value");
    CHECK(answerTo(r, "s @6 defaults 11") == "ERR bad value");
    CHECK(answerTo(r, "s @6 defaults") == "ERR syntax: s <name> <value>");
    CHECK(answerTo(r, "s @6 default 1") == "ERR unknown name");
    CHECK(answerTo(r, "s @7 defaults 1") == "ERR unknown profile");
    pressStart(r.m);
    step(r.m, 10);
    CHECK(r.m.snapshot().active && answerTo(r, resetLine(FLAT)) == "ERR busy" && answerTo(r, resetLine(AUTO)) == "ERR busy" && PUMPON);
    CHECK(!r.isDefault() && keptFlash() == before);
  }
  {   // the last drops: that cup keeps the loss it began with
    Machine r(AUTO);
    pressStart(r.m);
    for (int i = 0; i < 500; i++) { flowOf(r.m).in += 0.05f; step(r.m, 20); }
    pressStart(r.m);
    step(r.m, 20);
    CHECK(r.m.snapshot().settlePending && answerTo(r, resetLine(AUTO)) == "ERR busy" && r.m.snapshot().settlePending && !r.isDefault());
  }
  {   // a block that cannot be written: said, and sent again
    Machine r(AUTO);
    EEPROM.failOps = 1;
    CHECK(answerTo(r, resetLine(AUTO)) == "ERR not saved" && r.isDefault());
    EEPROM.failOps = 0;
    CHECK(answerTo(r, resetLine(AUTO)) == "OK defaults 1" && same(SettingsStore().load().stored[AUTO], profileDefaults(AUTO)));
  }
}

// What the machine shows meanwhile: an edit of another profile is kept and the settings mode is left, as for any change of the page;
// "Clean" stays chosen, over the coffee that is reset
static void pageWhileTheMachineIsUsed() {
  {
    Machine r(AUTO);
    r.enter();
    CHECK(answerTo(r, "g flush").find("OK edit volume 55") == 0 && answerTo(r, "g turn 1").find("OK edit volume 56") == 0);
    CHECK(answerTo(r, resetLine(FLAT)) == "OK defaults 1" && !inSettingsMode(r.m) && inForce(r.m).volume == 56);
  }
  {
    Machine r(AUTO);
    for (uint8_t i = 0; i < profileCount() && !profileAt(inForce(r.m).chosenProfile()).utility; i++) {
      answerTo(r, "g turn 1");
    }
    r.wait(SETTINGS_SAVE_DELAY_MS + 3000);
    const uint8_t clean = inForce(r.m).chosenProfile();
    CHECK(profileAt(clean).utility);
    const uint8_t coffee = inForce(r.m).slot();
    CHECK(answerTo(r, resetLine(coffee)) == "OK defaults 1" && inForce(r.m).chosenProfile() == clean);
    CHECK(same(inForce(r.m).current(), profileDefaults(coffee)));
  }
}

int main() {
  SPI.hook = answer;
  for (uint8_t slot : {AUTO, MANUAL, TIME, FLAT}) held(slot);
  parameterGone();
  cancelled();
  fromTheConsole();
  duringTheDrops();
  for (uint8_t slot : {AUTO, MANUAL, TIME, FLAT}) pageAsTheHold(slot);
  pageOnAnotherProfile(AUTO, FLAT);
  pageOnAnotherProfile(FLAT, AUTO);
  pageOnAnotherProfile(AUTO, TIME);
  pageOnAnotherProfile(MANUAL, AUTO);
  pageRefused();
  pageWhileTheMachineIsUsed();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails;
}
