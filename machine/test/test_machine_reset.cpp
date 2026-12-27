// The select button held in the navigation of the settings mode puts the settings of the chosen profile back to their defaults (asked by the user
// 2026-12-27): what the hold shows, what gives it up, what is put back and what is not. By hand, then from the console ("g defaults").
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
    store.save(s);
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

static void fromTheConsole() {
  Machine r(FLAT);
  const auto says = [&](const char *line) {
    Serial.out.clear();
    Serial.in = std::string(line) + "\n";
    r.wait(50);
    const std::string text = said();
    return text.substr(0, text.find('\n'));
  };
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

int main() {
  SPI.hook = answer;
  for (uint8_t slot : {AUTO, MANUAL, TIME, FLAT}) held(slot);
  parameterGone();
  cancelled();
  fromTheConsole();
  duringTheDrops();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails;
}
