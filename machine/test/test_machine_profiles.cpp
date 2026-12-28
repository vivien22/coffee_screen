// The whole machine with its profiles in files (the ESP32: core/storage/ProfileFilesXiao.cpp over stubs/FakeFlash.h): a profile that comes by the network takes its
// place at rest only, never under a coffee, a value being set, a profile being chosen, a result or a past coffee; the settings, the menu, the screen and
// what was learned then follow.
#include "MachineRig.h"
#include "FakeFlash.h"
#include "src/core/storage/ProfileFilesXiao.h"

static std::string profile(const char *id, const char *name, int slot, int volume = 33) {
  char text[400];
  snprintf(text, sizeof(text), "{ \"id\": \"%s\", \"label\": \"%s\", \"slot\": %d, \"phases\": [ { \"name\": \"All\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 0, "
           "\"pump\": 100, \"targets\": [ { \"type\": \"volumetric\", \"operator\": \"gte\", \"value\": %d } ] } ] }", id, name, slot, volume);
  return text;
}

struct Rig {
  ProfileFiles &files = *new ProfileFiles();   // (never freed: the next machine starts from its list, as from the one of the firmware)
  CoffeeMachine m{nullptr, &files};
  std::string text;

  Rig() {
    fake = FakeFlash();
    fake.begin();   // (the zones of the settings are those of the Nano R4 here: nothing else makes it ready)
    memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
    { SettingsStore st; st.load(); SAVE(st, preinfusion, 0); SAVE(st, preinfusionWait, 0); SAVE(st, volume, 20); }
    boot();
  }
  void boot() {
    pins[PIN_START_BUTTON] = pins[PIN_SELECT_BUTTON] = pins[PIN_STEAM_SWITCH] = 1;
    encSet(1, 1);
    probeAt(93.0);
    Serial.in.clear();
    Serial.room = 1 << 20;
    t += 1000;
    m.begin();
    wait(15000);
  }
  void pass() {
    t += 10;
    flowOf(m).rate = PUMPON ? 300 : 0;
    if (PUMPON) flowOf(m).in += 0.05f;
    m.update();
  }
  void wait(int ms) { for (int i = 0; i < ms / 10; i++) pass(); }

  void post() {
    ProfileFiles::Piece piece;
    while ((piece = files.writePiece()) == ProfileFiles::PIECE_MORE) {}
    CHECK(piece == ProfileFiles::PIECE_DONE);
    files.post();
  }
  void send(const std::string &json) {
    ProfileRefusal why;
    text = json;
    const bool good = files.check(text.c_str(), text.size(), why);
    CHECK(good);
    if (good) post(); else printf("  %s: %s\n", why.field, why.why);
  }
  void remove(const char *id) {
    ProfileRefusal why;
    CHECK(files.checkRemoval(id, why));
    post();
  }
  // Nothing happens to the change for ms, whatever the machine does
  bool waits(int ms) {
    for (int i = 0; i < ms / 10; i++) {
      pass();
      if (files.over()) return false;
    }
    return true;
  }
  bool taken() { return !waits(10000) && files.failure() == nullptr; }
};

static void atRest() {
  Rig r;
  calls.clear();
  r.send(profile("current_auto", "x", 0).replace(profile("current_auto", "x", 0).find("\"phases\""), 0, "\"menu\": true, \"shortName\": \"House\", "));
  CHECK(r.taken());
  CHECK(has("topName(House,0)") && std::string(profileAt(settings(r.m).profile).shortName) == "House");
  CHECK(settings(r.m).volume == 20 && inForce(r.m).volume == 20);   // the settings stay with the profile

  // a new one before the one chosen in the menu: the choice stays, its place moves
  r.wait(3000);
  setDraft(r.m, &Settings::profile, profileIndexOfSlot(5));
  uiOf(r.m).validateDraft();
  const int before = inForce(r.m).profile;
  r.send(profile("aa", "Aa", 7, 44));
  CHECK(r.taken());
  CHECK(inForce(r.m).slot() == 5 && inForce(r.m).profile == before + 1 && settings(r.m).profile == before + 1);
  CHECK(inForce(r.m).stored[7].volume == 44 && learningOf(r.m).profile() == before + 1);

  // the one chosen is removed: "current_auto", on the screen too, and still after another one has taken the slot and a restart
  r.wait(3000);
  calls.clear();
  r.remove("bloom");
  CHECK(r.taken() && inForce(r.m).slot() == 0 && settings(r.m).slot() == 0 && has("topName(House,0)"));
  r.wait(3000);
  r.send(profile("new", "New", 5));
  CHECK(r.taken() && inForce(r.m).slot() == 0);
  r.wait(8000);
  SettingsStore st;
  CHECK(st.load().slot() == 0 && std::string(profileOfSlot(5).id) == "new");

  // it runs
  setDraft(r.m, &Settings::profile, profileIndexOfSlot(7));
  uiOf(r.m).validateDraft();
  pressStart(r.m);
  CHECK(PUMPON && std::string(extractionOf(r.m).profile().id) == "aa");
  printf("at rest: ok\n");
}

// A change that waits, and what holds it back
static void neverInUse() {
  {
    Rig r;   // a coffee, its last drops, its result
    r.send(profile("flat", "Mine", 6));
    r.wait(50);
    if (!r.files.over()) {   // (the machine had just been touched, or not: whichever, it goes on)
      CHECK(r.taken());
    }
    r.wait(3000);
    pressStart(r.m);
    CHECK(PUMPON && !r.files.changeWaits());
    r.send(profile("flat", "Other", 6));   // (the gate of the web server is closed then: here the loop alone is tried)
    int shown = 0;
    bool early = false;
    while (PUMPON || resultShown(r.m) || r.m.snapshot().settlePending) {
      r.pass();
      early = early || r.files.over();
      shown += resultShown(r.m);
    }
    CHECK(!early && shown > 100 && std::string(profileOfSlot(6).shortName) == "Mine");
    CHECK(r.taken() && std::string(profileOfSlot(6).shortName) == "Other");
  }
  {
    Rig r;   // a flush
    pushSelect(r.m, PUSH_SHORT);
    CHECK(PUMPON);
    r.send(profile("flat", "Mine", 6));
    while (PUMPON) { r.pass(); CHECK(!r.files.over()); }
    CHECK(r.taken());
  }
  {
    Rig r;   // the settings mode
    controlOf(r.m).activity(t);
    toggleSettings(r.m);
    CHECK(inSettingsMode(r.m));
    r.send(profile("flat", "Mine", 6));
    CHECK(r.waits(SETTINGS_MODE_TIMEOUT_MS - 100) && inSettingsMode(r.m) && r.taken());
  }
  {
    Rig r;   // a hand that has just touched the machine
    controlOf(r.m).activity(t);
    r.send(profile("flat", "Mine", 6));
    CHECK(r.waits(PROFILE_CHANGE_IDLE_MS - 100) && r.taken());
  }
  {
    Rig r;   // a profile being chosen
    turnActive(r.m, 1);
    r.pass();
    CHECK(uiOf(r.m).state().profileScreen);
    r.send(profile("flat", "Mine", 6));
    int on = 0;
    while (uiOf(r.m).state().profileScreen) { r.pass(); on++; CHECK(!r.files.over()); if (on > 5000) break; }
    CHECK(on > 10 && r.taken());
  }
  {
    Rig r;   // "Clean" is chosen: it stays chosen
    setDraft(r.m, &Settings::utility, profileCount() - 1);
    uiOf(r.m).validateDraft();
    r.send(profile("flat", "Mine", 6));
    CHECK(inForce(r.m).utility && r.waits(8000));
    CHECK(r.files.cancel() && r.files.over());
  }
  {
    Rig r;   // given up: it never comes back
    r.send(profile("flat", "Mine", 6));
    CHECK(r.files.cancel());
    r.wait(5000);
    CHECK(std::string(profileOfSlot(6).shortName) == "Flat" && !fake.files.count("/profile_6.json"));
  }
  printf("never in use: ok\n");
}

// Refused by the flash after the values were blanked: the settings in force are written again
static void refusedByTheFlash() {
  Rig r;
  Settings s = inForce(r.m);
  s.stored[6].volume = 71;
  mutableInForce(r.m) = s;
  editor(r.m).replace(s);
  r.remove("flat");
  fake.refusal = RENAME_REFUSED;
  CHECK(!r.waits(10000) && r.files.failure() != nullptr);
  SettingsStore st;
  CHECK(st.load().stored[6].volume == 71 && std::string(profileOfSlot(6).id) == "flat");
  printf("refused by the flash: ok\n");
}

int main() {
  SPI.hook = answer;   // the probe
  t = 1000;
  atRest();
  neverInUse();
  refusedByTheFlash();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails ? 1 : 0;
}
