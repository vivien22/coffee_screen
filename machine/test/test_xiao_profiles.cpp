// The profiles of the ESP32 kept in files (core/storage/ProfileFilesXiao.cpp), over a flash that is not there (stubs/FakeFlash.h): what the menu holds after a
// start, whatever is in the files; a profile replaced, added or removed, with the power lost at every operation; the slots and the names the old lines of
// the journal keep. Then the way from the web server to the loop (link/ProfileOrder.h) and what is answered (link/ProfileAnswers.h).
#include <algorithm>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "src/core/storage/FlashXiao.cpp"   // (included: a restart empties its copy)
#include "src/core/storage/Journal.h"
#include "src/core/storage/JournalFormat.h"
#include "src/core/storage/ProfileFilesXiao.h"
#include "src/core/storage/SettingsStore.h"
#include "src/link/ProfileAnswers.h"
#include "src/link/ProfileOrder.h"
#include "FakeFlash.h"
#include "TestSupport.h"

static const SettingsStore store;
static std::unique_ptr<ProfileFiles> files;
static Settings settings;

// The start of the board: the RAM is lost, the flash is read again
static void start() {
  fake.cutAfter(-1);
  fake.refusal = NONE;
  memset(copy, 0x55, sizeof(copy));
  loaded = false;
  std::unique_ptr<ProfileFiles> next(new ProfileFiles());
  next->begin();
  files = std::move(next);
  settings = store.load();
}
static void newBoard() {
  fake = FakeFlash();
  start();
}

static std::string profile(const char *id, const char *name, const char *slot = "", const char *more = "") {
  return std::string("{ \"id\": \"") + id + "\", \"label\": \"" + name + "\", " + (*slot ? std::string("\"slot\": ") + slot + ", " : "") + more +
         "\"phases\": [ { \"name\": \"All\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 0, \"pump\": 100, "
         "\"targets\": [ { \"type\": \"volumetric\", \"operator\": \"gte\", \"value\": 33 } ] } ] }";
}
static std::string utility(const char *id, const char *name) {
  return std::string("{ \"id\": \"") + id + "\", \"label\": \"" + name + "\", \"utility\": true, \"phases\": [ { \"name\": \"All\", \"phase\": \"brew\", "
         "\"valve\": 1, \"duration\": 9, \"pump\": 100 } ] }";
}
static void putFile(const char *name, const std::string &text) { fake.files[name] = Bytes(text.begin(), text.end()); }
static std::string fileText(const std::string &name) { return fake.files.count(name) ? std::string(fake.files[name].begin(), fake.files[name].end()) : ""; }

// The menu in one line: "Adaptive Ascaso Bloom ... Clean"
static std::string menu() {
  std::string names;
  for (uint8_t i = 0; i < profileCount(); i++) names += (i ? " " : "") + std::string(profileAt(i).shortName);
  return names;
}
static std::string firmwareMenu() {
  uint8_t count;
  const ShotProfile *const *list = builtInProfiles(count);
  std::string names;
  for (uint8_t i = 0; i < count; i++) names += (i ? " " : "") + std::string(list[i]->shortName);
  return names;
}
static const char *whyOf(uint8_t place) { return files->place(place).why; }

// The whole way of a change, as the application and the web server do it. false: refused, and refusal / failure say why
static ProfileRefusal refusal;
static bool carry() {
  ProfileFiles::Piece piece;
  while ((piece = files->writePiece()) == ProfileFiles::PIECE_MORE) {}
  if (piece == ProfileFiles::PIECE_FAILED) return false;
  files->post();
  CHECK(files->changeWaits() && !files->over());
  store.save(settings);
  if (!files->applyChange()) { store.save(settings); return false; }
  CHECK(files->over());
  settings = store.load();
  store.save(settings);
  return true;
}
static bool send(const std::string &text) {
  static std::string kept;
  kept = text;
  return files->check(kept.c_str(), kept.size(), refusal) && carry();
}
static bool removeProfile(const char *id) { return files->checkRemoval(id, refusal) && carry(); }

static uint8_t addLine(uint8_t slot, uint16_t in) {
  JournalEntry line = {};
  line.reason = END_TARGET;
  line.duration = 30;
  line.inTenths = in;
  line.profile = slot;
  return Journal().add(line).sequence;
}
static std::string nameOfLine(uint8_t age) {
  JournalEntry line;
  CHECK(Journal().read(age, line));
  char text[200];
  formatJournalEntry(line, text, sizeof(text));
  const char *at = strstr(text, "profile ");
  return at ? std::string(at + 8).substr(0, std::string(at + 8).find(' ')) : "";
}

// ------------------------------------------------------------
static void whateverIsInTheFiles() {
  newBoard();
  const std::string all = firmwareMenu();
  CHECK(menu() == all && all.find("Flat") != std::string::npos);
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) CHECK(whyOf(i)[0] == 0 && files->place(i).origin != ProfileFiles::FROM_FILE);
  start();
  CHECK(menu() == all);

  // no file system, no NVS: the same
  fake.filesMount = fake.valuesMount = false;
  start();
  CHECK(menu() == all);
  fake = FakeFlash();
  start();

  // files that say nothing good: each time the profile of the firmware, and why
  const std::string flat = profile("flat", "Mine", "6");
  struct { std::string text; const char *why; } bad[] = {
    {"x", "JSON"}, {flat.substr(0, flat.size() / 2), "JSON"}, {std::string(500, '\0'), "JSON"}, {std::string(PROFILE_TEXT_MAX + 1, ' '), "too long"},
    {profile("flat", "Mine", "5"), "slot"}, {profile("current_auto", "Mine", "0", "\"menu\": true, "), "slot"}, {utility("flat", "Mine"), "slot"},
    {profile("adaptive", "Mine", "6"), "another place"}, {profile("", "Mine", "6"), "id"}, {"{ \"id\": \"flat\", \"label\": \"x\", \"slot\": 6, \"phases\": [] }", "phases"},
  };
  // (the one of "adaptive" in its own place is read first: the second one is refused)
  putFile("/profile_1.json", profile("adaptive", "Adaptive", "1"));
  for (const auto &b : bad) {
    putFile("/profile_6.json", b.text);
    start();
    CHECK(menu() == all && strstr(whyOf(6), b.why) != nullptr && files->place(6).origin == ProfileFiles::BUILT_IN && whyOf(1)[0] == 0);
    if (menu() != all || !strstr(whyOf(6), b.why)) printf("  %s | %s | %s\n", b.why, whyOf(6), menu().c_str());
    CHECK(fileText("/profile_6.json") == b.text);   // left as it is
  }
  // "current_auto" is always there: a mark cannot remove it, nor can a bad file
  for (const char *text : {"removed\n", "[]", ""}) {
    putFile("/profile_0.json", text);
    start();
    CHECK(profileOfSlot(0).slot == 0 && strcmp(profileOfSlot(0).id, PROFILE_AUTO_ID) == 0 && settings.slot() == 0);
  }

  // a good file: its profile, letter for letter those of the firmware when it is one of its JSON
  newBoard();
  putFile("/profile_6.json", flat);
  putFile("/profile_8.json", profile("mine", "Aa"));   // no slot in the text: the one of its place
  start();
  CHECK(files->place(6).origin == ProfileFiles::FROM_FILE && whyOf(6)[0] == 0 && whyOf(8)[0] == 0);
  CHECK(menu().substr(0, 3) == "Aa " && menu().find("Mine") != std::string::npos && menu().find("Flat") == std::string::npos);
  CHECK(profileOfSlot(8).slot == 8 && settings.stored[8].volume == 33 && profileStyle(profileIndexOfSlot(8)) == PROFILE_STYLE_VOLUME);
  CHECK(std::string(profileAt(profileCount() - 2).shortName) == "Clean" && std::string(profileAt(profileCount() - 1).shortName) == "Descale");
  printf("whatever is in the files: ok\n");
}

// The JSON of the repository, sent one after the other: the machine is the one of the firmware
static void theFilesOfTheRepository() {
  newBoard();
  const std::string all = firmwareMenu();
  for (const char *id : {"adaptive", "bloom", "clean", "current_auto", "descale", "flat", "manual", "time"}) {
    std::ifstream in(std::string("docs/profiles/") + id + ".json", std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    const bool good = text.str().size() > 100 && send(text.str());
    CHECK(good);
    if (!good) printf("  %s: %s %s\n", id, refusal.field, refusal.why);
  }
  CHECK(menu() == all && files->place(0).origin == ProfileFiles::FROM_FILE);
  start();
  CHECK(menu() == all && files->place(0).origin == ProfileFiles::FROM_FILE && files->place(9).origin == ProfileFiles::FROM_FILE);
  uint8_t count;
  const ShotProfile *const *list = builtInProfiles(count);
  for (uint8_t i = 0; i < count; i++) {
    const ShotProfile &a = *list[i], &b = profileAt(i);
    CHECK(strcmp(a.id, b.id) == 0 && a.slot == b.slot && a.menu == b.menu && a.unheated == b.unheated && a.phaseCount == b.phaseCount && profileStyle(i) == (a.utility ? PROFILE_STYLE_UTILITY :
          strcmp(a.id, "manual") == 0 ? PROFILE_STYLE_MANUAL : strcmp(a.id, "time") == 0 ? PROFILE_STYLE_TIME : PROFILE_STYLE_VOLUME));
    for (uint8_t p = 0; p < a.phaseCount; p++) {
      CHECK(memcmp(&a.phases[p].pump, &b.phases[p].pump, sizeof(ProfilePump)) == 0 && a.phases[p].durationSeconds == b.phases[p].durationSeconds);
    }
  }
  printf("the files of the repository: ok\n");
}

// What the machine asks over the rules of the format
static void checksOfTheBoard() {
  newBoard();
  const auto refused = [](const std::string &text, const char *field) {
    const bool no = !files->check(text.c_str(), text.size(), refusal) && strcmp(refusal.field, field) == 0;
    if (!no) printf("  %s: \"%s\" %s\n", field, refusal.field, refusal.why);
    return no;
  };
  CHECK(refused(profile("new", "New", "6"), "slot") && refused(profile("flat", "Flat", "7"), "slot") && refused(profile("new", "New", "0"), "slot"));
  std::string big = profile("new", "New");
  big.replace(big.find("33"), 2, "300");
  CHECK(refused(big, "phases"));
  CHECK(refused(profile("manual", "Manual", "2"), "phases") && refused(profile("time", "Time", "3"), "phases"));
  CHECK(refused(utility("flat", "Flat"), "id") && refused(profile("clean", "Clean"), "id"));
  std::string automatic = profile("current_auto", "Ascaso", "0", "\"menu\": true, ");
  automatic.replace(automatic.find("volumetric"), 10, "pumped");
  CHECK(refused(automatic, "phases"));
  std::string wait = "{ \"id\": \"soak\", \"label\": \"Soak\", \"menu\": true, \"phases\": [ "
    "{ \"name\": \"Pre\", \"phase\": \"preinfusion\", \"valve\": 1, \"duration\": 30, \"pump\": 100, \"targets\": [ { \"type\": \"pumped\", \"operator\": \"gte\", \"value\": 10 } ] }, "
    "{ \"name\": \"Wait\", \"phase\": \"preinfusion\", \"valve\": 1, \"duration\": 30, \"pump\": 0 }, "
    "{ \"name\": \"All\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 0, \"pump\": 100, \"targets\": [ { \"type\": \"volumetric\", \"operator\": \"gte\", \"value\": 40 } ] } ] }";
  CHECK(files->check(wait.c_str(), wait.size(), refusal));
  wait.replace(wait.rfind("\"duration\": 30"), 14, "\"duration\": 31");
  CHECK(refused(wait, "menu"));

  // the limits of the settings, both sides
  const auto menuProfile = [](int pumped, int timeout, const char *brew, const char *phase = "brew") {
    return "{ \"id\": \"soak\", \"label\": \"Soak\", \"menu\": true, \"phases\": [ { \"name\": \"Pre\", \"phase\": \"preinfusion\", \"valve\": 1, \"duration\": " +
      std::to_string(timeout) + ", \"pump\": 100, \"targets\": [ { \"type\": \"pumped\", \"operator\": \"gte\", \"value\": " + std::to_string(pumped) +
      " } ] }, { \"name\": \"All\", \"phase\": \"" + phase + "\", \"valve\": 1, \"duration\": 60, \"pump\": " + brew + " } ] }";
  };
  const auto taken = [](const std::string &text) {
    const bool yes = files->check(text.c_str(), text.size(), refusal);
    if (!yes) printf("  %s: %s\n", refusal.field, refusal.why);
    return yes;
  };
  CHECK(taken(menuProfile(PREINFUSION_MAX_ML, 30, "100")) && refused(menuProfile(PREINFUSION_MAX_ML + 1, 30, "100"), "menu"));   // (101 would read as "Auto")
  CHECK(taken(menuProfile(10, 120, "100")) && refused(menuProfile(10, 121, "100"), "menu"));
  CHECK(taken(menuProfile(10, 5, "100")) && refused(menuProfile(10, 4, "100"), "menu"));
  const auto held = [](const char *bar) { return std::string("{ \"target\": \"pressure\", \"pressure\": ") + bar + " }"; };
  CHECK(taken(menuProfile(10, 30, held("9").c_str())) && refused(menuProfile(10, 30, held("9.5").c_str()), "menu") && refused(menuProfile(10, 30, held("0.5").c_str()), "menu"));
  // the pre-infusion switched off leaves nothing to run
  CHECK(refused(menuProfile(10, 30, "0", "preinfusion"), "menu") && refused(menuProfile(10, 30, "100", "preinfusion"), "menu"));
  // "Manual" and "Time": one phase
  const auto one = [](const char *id, int slot, const char *duration, const char *second = "") {
    return std::string("{ \"id\": \"") + id + "\", \"label\": \"One\", \"slot\": " + std::to_string(slot) +
      ", \"phases\": [ { \"name\": \"All\", \"phase\": \"brew\", \"valve\": 1, \"duration\": " + duration + ", \"pump\": 100 }" + second + " ] }";
  };
  const char *second = ", { \"name\": \"More\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 5, \"pump\": 100 }";
  CHECK(taken(one("manual", 2, "0")) && refused(one("manual", 2, "5"), "phases.0.duration") && refused(one("manual", 2, "0", second), "phases"));
  CHECK(taken(one("time", 3, "120")) && refused(one("time", 3, "121"), "phases.0.duration") && refused(one("time", 3, "0"), "phases.0.duration") &&
        refused(one("time", 3, "30", second), "phases"));
  CHECK(fake.written.empty() || fake.files.empty());   // a refusal writes nothing

  // places: the last slots, then no more; three utilities, two of them in the firmware
  CHECK(send(profile("a7", "A7")) && send(profile("a8", "A8")));
  uint8_t slots = 0;
  while (send(profile(("b" + std::to_string(slots)).c_str(), "B"))) slots++;
  CHECK(slots <= PROFILE_SLOTS && strcmp(refusal.field, "slot") == 0 && strstr(refusal.why, "no slot is left") != nullptr);
  CHECK(send(utility("u1", "U1")) && !send(utility("u3", "U3")) && strcmp(refusal.field, "utility") == 0);
  CHECK(send(utility("u1", "U1 new")) && profileCount() == PROFILE_PLACES);
  CHECK(!removeProfile("current_auto") && !removeProfile("nobody") && !removeProfile(""));
  CHECK(removeProfile("clean") && menu().find("Clean") == std::string::npos && send(utility("u3", "U3")));
  start();
  CHECK(profileCount() == PROFILE_PLACES && menu().find("Clean") == std::string::npos && menu().find("U3") != std::string::npos);
  printf("the checks of the board: ok\n");
}

// The slot of a removed profile goes to another one: nothing of the first is left but the names in the journal
static void slotsAndNames() {
  newBoard();
  settings.stored[6].volume = 55;
  settings.stored[6].temperature = 91;
  store.save(settings);
  store.saveProfileStopDelay(profileIndexOfSlot(6), 1.25f);
  addLine(6, 100);
  addLine(5, 200);
  addLine(6, 300);
  CHECK(nameOfLine(0) == "Flat" && nameOfLine(1) == "Bloom");
  settings.switchProfile(profileIndexOfSlot(6));
  store.save(settings);

  // replaced by itself: everything stays
  CHECK(send(profile("flat", "Flat", "6")));
  CHECK(settings.slot() == 6 && settings.volume == 55 && store.loadProfileStopDelay(profileIndexOfSlot(6)) == 1.25f && nameOfLine(0) == "Flat");
  // renamed: the old lines keep the old name, the settings stay
  CHECK(send(profile("flat", "Plate", "6")) && settings.volume == 55 && nameOfLine(0) == "Flat" && nameOfLine(1) == "Bloom");
  addLine(6, 400);
  CHECK(nameOfLine(0) == "Plate" && nameOfLine(1) == "Flat");

  CHECK(removeProfile("flat"));
  CHECK(settings.slot() == 0 && menu().find("Plate") == std::string::npos && fileText("/profile_6.json") == "removed flat\n");
  CHECK(nameOfLine(0) == "Plate" && nameOfLine(1) == "Flat");
  start();
  CHECK(menu().find("Flat") == std::string::npos && nameOfLine(0) == "Plate" && nameOfLine(1) == "Flat" && nameOfLine(3) == "Flat");
  CHECK(!removeProfile("flat"));

  CHECK(send(profile("other", "Other", "6")));
  const uint8_t index = profileIndexOfSlot(6);
  CHECK(settings.slot() == 0);   // the one chosen does not come back with another profile in its slot
  CHECK(settings.stored[6].volume == 33 && settings.stored[6].temperature == DEFAULT_TEMPERATURE && store.loadProfileStopDelay(index) == STOP_DELAY_DEFAULT_S);
  addLine(6, 500);
  start();
  CHECK(nameOfLine(0) == "Other" && nameOfLine(1) == "Plate" && nameOfLine(2) == "Flat" && nameOfLine(3) == "Bloom" && nameOfLine(4) == "Flat");
  // "flat" comes back: a new one, in another slot, and the firmware's own stays out of the slot 6
  CHECK(send(profile("flat", "Flat")) && strcmp(profileOfSlot(6).id, "other") == 0 && files->place(6).origin == ProfileFiles::FROM_FILE);
  start();
  uint8_t flats = 0;
  for (uint8_t i = 0; i < profileCount(); i++) flats += strcmp(profileAt(i).id, "flat") == 0;
  CHECK(flats == 1 && strcmp(profileOfSlot(6).id, "other") == 0);

  // the number of a line comes back after 256 coffees: it is another line
  const uint8_t first = addLine(6, 600);
  CHECK(removeProfile("other") && nameOfLine(0) == "Other" && send(profile("third", "Third", "6")));
  for (int i = 1; i < 256; i++) addLine(0, (uint16_t)(1000 + i));
  CHECK(addLine(6, 700) == first && nameOfLine(0) == "Third");

  // its file is damaged, and nothing else has the id of the firmware's own: the slot stays its own, the profile the firmware had there does not come back, and it can be sent again or removed
  CHECK(removeProfile("flat"));
  putFile("/profile_6.json", "{");
  start();
  CHECK(menu().find("Flat") == std::string::npos && menu().find("Third") == std::string::npos && files->place(6).profile == nullptr && strcmp(files->ownerOf(6), "third") == 0);
  start();
  CHECK(files->place(6).profile == nullptr && !send(profile("fourth", "Fourth", "6")) && strcmp(refusal.field, "slot") == 0);
  CHECK(send(profile("third", "Third")) && profileOfSlot(6).slot == 6 && whyOf(6)[0] == 0);
  putFile("/profile_6.json", "{");
  start();
  CHECK(removeProfile("third") && send(profile("fourth", "Fourth", "6")));

  CHECK(nameOfLine(0) == "Third");
  printf("slots and names: ok\n");
}

// A file that cannot be used, or that is lost with its file system: the slot, its settings, what it learned and its name wait for it
static void keptPlaces() {
  const std::string mine = profile("mine", "Mine", "7"), plate = profile("flat", "Plate", "6");
  enum Loss { DAMAGED, UNREADABLE, GONE, FORMATTED, NOT_MOUNTED, LOSSES };
  for (int loss = 0; loss < LOSSES; loss++) {
    newBoard();
    CHECK(send(mine) && send(plate));
    settings.stored[7].volume = 61; settings.stored[6].volume = 62;
    store.save(settings);
    store.saveProfileStopDelay(profileIndexOfSlot(7), 1.25f);
    addLine(7, 100); addLine(6, 200);
    const auto wait = [&] {
      if (loss == DAMAGED) { putFile("/profile_7.json", "{"); putFile("/profile_6.json", "{"); }
      if (loss == UNREADABLE) fake.unreadable = {"/profile_7.json", "/profile_6.json"};
      if (loss >= GONE && loss <= FORMATTED) { fake.files.erase("/profile_7.json"); fake.files.erase("/profile_6.json"); }
      if (loss == FORMATTED) fake.problem = "formatted";
      if (loss == NOT_MOUNTED) { fake.filesMount = false; fake.problem = "not usable"; }
    };
    wait();
    for (int again = 0; again < 3; again++) {
      start();
      CHECK(files->place(7).profile == nullptr && strcmp(files->ownerOf(7), "mine") == 0);
      CHECK(strstr(whyOf(7), loss == DAMAGED ? "JSON" : loss == UNREADABLE ? "cannot be read" : "gone") != nullptr);
      CHECK(loss < FORMATTED || strstr(whyOf(7), fake.problem.c_str()) != nullptr);
      // the one of the firmware has the same id: it is there meanwhile, with the settings
      CHECK(files->place(6).origin == ProfileFiles::BUILT_IN && whyOf(6)[0] != 0 && settings.stored[6].volume == 62);
      CHECK(whyOf(5)[0] == 0 && whyOf(1)[0] == 0 && menu() == firmwareMenu());
      char line[PROFILE_LINE_SIZE];
      CHECK(profileLine(line, sizeof(line), *files, 7) && strstr(line, "\"id\":\"mine\"") && strstr(line, "\"from\":\"none\""));
      CHECK(profilePlace(*files, "mine") == 7 && profilePlace(*files, "flat") == 6 && profilePlace(*files, "nobody") == PROFILE_PLACES && profilePlace(*files, "") == PROFILE_PLACES);
      if (loss != NOT_MOUNTED) {   // (the journal is a file too)
        CHECK(nameOfLine(1) == "Mine" && nameOfLine(0) == "Plate");
        store.save(settings);      // as the machine does all the time
      }
      static char back[PROFILE_TEXT_MAX];
      CHECK(files->readText(7, back) == (loss == DAMAGED ? 1u : 0u));
      // nobody else takes the slot
      CHECK(!files->check(profile("next", "Next", "7").c_str(), profile("next", "Next", "7").size(), refusal) && strcmp(refusal.field, "slot") == 0);
    }
    // it comes back: all is there
    fake.filesMount = true; fake.unreadable.clear(); fake.problem.clear();
    start();
    CHECK(send(mine) && profileOfSlot(7).slot == 7 && whyOf(7)[0] == 0);
    CHECK(settings.stored[7].volume == 61 && store.loadProfileStopDelay(profileIndexOfSlot(7)) == 1.25f && nameOfLine(1) == "Mine");
    start();
    CHECK(settings.stored[7].volume == 61 && whyOf(7)[0] == 0);
    // or it is removed: then the slot is free, and blank
    wait();
    if (loss == NOT_MOUNTED) continue;
    start();
    CHECK(removeProfile("mine") && nameOfLine(1) == "Mine" && send(profile("next", "Next", "7")));
    CHECK(settings.stored[7].volume == 33 && store.loadProfileStopDelay(profileIndexOfSlot(7)) == STOP_DELAY_DEFAULT_S && nameOfLine(1) == "Mine");
  }
  // a bad file nobody knows the owner of keeps nothing: the slot can be taken
  newBoard();
  putFile("/profile_7.json", "{");
  start();
  CHECK(whyOf(7)[0] != 0 && send(mine) && profileOfSlot(7).slot == 7);
  printf("kept places: ok\n");
}

// A removal is the one of a profile, not of its place: another one that a later firmware has there comes in
static void theMarkOfARemoval() {
  newBoard();
  CHECK(removeProfile("flat") && removeProfile("clean"));
  start();
  CHECK(menu().find("Flat") == std::string::npos && menu().find("Clean") == std::string::npos && whyOf(6)[0] == 0 && whyOf(9)[0] == 0);
  for (const char *text : {"removed older\n", "removed flat2 xflat\n", "removed fla\n", "removed a b\n"}) {   // (as if "flat" were the new one)
    putFile("/profile_6.json", text);
    start();
    CHECK(menu().find("Flat") != std::string::npos && whyOf(6)[0] == 0);
  }
  // one that took its place, removed in turn: the first one does not come back
  CHECK(removeProfile("flat") && send(profile("other", "Other", "6")) && removeProfile("other"));
  CHECK(fileText("/profile_6.json") == "removed other flat\n");
  start();
  CHECK(menu().find("Flat") == std::string::npos && menu().find("Other") == std::string::npos);
  const std::string longId(PROFILE_ID_SIZE - 1, 'x');
  CHECK(send(profile(longId.c_str(), "Long", "6")) && removeProfile(longId.c_str()));
  start();
  CHECK(menu().find("Flat") == std::string::npos && menu().find("Long") == std::string::npos && whyOf(6)[0] == 0);
  printf("the mark of a removal: ok\n");
}

// A change that fails in the middle: what the profile learned, which is in the flash only, is put back
static void failedRemoval() {
  for (Refusal kind : {RENAME_REFUSED}) {
    newBoard();
    CHECK(send(profile("mine", "Mine", "7")));
    settings.stored[7].volume = 61;
    store.save(settings);
    store.saveProfileStopDelay(profileIndexOfSlot(7), 1.25f);
    store.saveBarLoss(profileIndexOfSlot(7), 4.5f);
    fake.refusal = kind;
    CHECK(!removeProfile("mine") && fake.refusal == NONE);
    for (int again = 0; again < 2; again++) {
      const uint8_t index = profileIndexOfSlot(7);
      CHECK(profileOfSlot(7).slot == 7 && store.load().stored[7].volume == 61 && store.loadProfileStopDelay(index) == 1.25f && store.loadBarLoss(index) == 4.5f);
      start();
    }
  }
  printf("a change that fails: ok\n");
}

// The power is lost at every operation of a change: at the next start the profile is the old one or the new one, whole, and never with the
// settings nor the lines of the journal of the other
static void powerCuts(const char *what, const std::function<bool()> &change, const std::string &oldId, const std::string &newId) {
  int cuts = 0, news = 0;
  for (bool stored : {false, true}) {
    for (int at = 0;; at++) {
      newBoard();
      CHECK(send(profile("mine", "Mine", "7")));
      settings.stored[7].volume = 61;
      store.save(settings);
      addLine(7, 100);
      fake.setIsStored = stored;
      fake.cutAfter(at);
      bool cut = false;
      try { change(); } catch (PowerCut) { cut = true; }
      if (!cut) break;
      cuts++;
      for (int again = 0; again < 2; again++) {
        start();
        const ShotProfile &now = profileOfSlot(7);
        const std::string id = now.slot == 7 ? now.id : "";
        CHECK(id == oldId || id == newId || id.empty());   // (empty: removed, and the next one not there yet)
        CHECK(!id.empty() || newId != oldId);
        CHECK(whyOf(7)[0] == 0 && nameOfLine(0) == "Mine");
        if (id == newId && newId != oldId) CHECK(newId.empty() || settings.stored[7].volume == 33);
        if (id == oldId) CHECK(settings.stored[7].volume == 61 || (newId != oldId && settings.stored[7].volume == 33));   // (its own, or the defaults)
        CHECK(menu().find("Flat") != std::string::npos);
        news += again && id == newId;
      }
      // and the same change goes through afterwards, or is already done
      if (newId.empty() ? profileOfSlot(7).slot == 7 : true) CHECK(change());
    }
  }
  CHECK(cuts > 12 && news > 0 && (newId == oldId || news < cuts));
  printf("%s: the power lost at %d places, ok\n", what, cuts);
}

// The same in a place that never had a file: the profile is there or not, and no place is kept for a file that never came
static void cutWhileAdding() {
  for (int at = 0;; at++) {
    newBoard();
    fake.cutAfter(at);
    bool cut = false;
    try { send(profile("mine", "Mine", "8")); } catch (PowerCut) { cut = true; }
    if (!cut) { CHECK(at > 5); break; }
    start();
    CHECK(whyOf(8)[0] == 0 && files->place(8).origin != ProfileFiles::BUILT_IN);
    CHECK(send(profile("next", "Next", files->place(8).profile == nullptr ? "8" : "7")));
  }
  printf("cut while adding: ok\n");
}

// The flash says no at each write in turn: what is refused changes nothing, and is said
static void refusedWrites() {
  // the record alone, written once the profile is in place: the change is done, the next start writes the record
  newBoard();
  CHECK(send(profile("mine", "Mine", "7")));
  fake.refusal = STORED_BUT_REFUSED;   // (the first write in NVS)
  CHECK(send(profile("mine", "Mine too", "7")) && fake.refusal == NONE);
  start();
  CHECK(menu().find("Mine too") != std::string::npos && whyOf(7)[0] == 0);
  for (Refusal kind : {WRITE_REFUSED, FILE_CUT_SHORT, RENAME_REFUSED}) {
    newBoard();
    CHECK(send(profile("mine", "Mine", "7")));
    const std::string before = menu();
    fake.refusal = kind;
    const bool sent = send(profile("mine", "Mine too", "7"));
    CHECK(!sent && fake.refusal == NONE && menu() == before);
    start();
    CHECK(menu() == before);
    CHECK(send(profile("mine", "Mine too", "7")) && menu().find("Mine too") != std::string::npos);
  }
  // full: nothing is replaced
  newBoard();
  CHECK(send(profile("mine", "Mine", "7")));
  const std::string before = menu(), text = fileText("/profile_7.json");
  for (size_t room : {(size_t)0, (size_t)100}) {
    fake.room = room;
    CHECK(!send(profile("mine", "Mine too", "7")) && menu() == before && fileText("/profile_7.json") == text);
    CHECK(!removeProfile("mine") || room == 100);
    if (room == 100) break;
  }
  // a long text: by pieces of 4 KB
  newBoard();
  std::string longText = profile("mine", "Mine", "7");
  longText.insert(1, " \"_notes\": \"" + std::string(9000, 'n') + "\",");
  CHECK(files->check(longText.c_str(), longText.size(), refusal));
  int pieces = 0;
  while (files->writePiece() == ProfileFiles::PIECE_MORE) pieces++;
  CHECK(pieces == 3 && carry() && fileText("/profile_7.json") == longText);
  static char back[PROFILE_TEXT_MAX];
  CHECK(files->readText(7, back) == longText.size() && memcmp(back, longText.data(), longText.size()) == 0 && files->readText(6, back) == 0);
  fake.room = 5000;   // full in the middle
  CHECK(!send(longText) && fileText("/profile_7.json") == longText);
  printf("refused writes: ok\n");
}

// ------------------------------------------------------------
// From the web server to the loop
static FlashGate gate;
static uint32_t clockMs;
static std::function<void()> loopPass;   // what the main loop does while the task rests
static uint32_t nowMs() { return clockMs; }
static void restMs() { clockMs += 5; loopPass(); }

static void theOrder() {
  newBoard();
  const std::string text = profile("mine", "Mine", "7"), all = menu();
  CHECK(files->check(text.c_str(), text.size(), refusal));
  // a coffee runs: no write at all, and it is given up
  gate.set(false);
  loopPass = [] {};
  fake.written.clear();
  uint32_t from = clockMs;
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_MACHINE_IN_USE && clockMs - from >= PROFILE_ORDER_MS && clockMs - from < 2 * PROFILE_ORDER_MS);
  CHECK(!fake.files.count("/profile.tmp") && fake.written.empty() && !files->changeWaits());
  // the loop does not take it (a result on the screen): given up, and it never will
  gate.set(true);
  CHECK(files->check(text.c_str(), text.size(), refusal));
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_MACHINE_IN_USE);
  CHECK(!files->changeWaits() && !files->applyChange() && menu() == all && !fake.files.count("/profile_7.json"));
  // taken after a while
  CHECK(files->check(text.c_str(), text.size(), refusal));
  int passes = 0;
  loopPass = [&] { if (++passes == 100 && files->changeWaits()) CHECK(files->applyChange()); };
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_IN_PLACE && menu().find("Mine") != std::string::npos);
  // the loop uses the files: each piece waits. A coffee started meanwhile: nothing is written once the turn comes
  CHECK(files->check(text.c_str(), text.size(), refusal) && fileLock().tryTake());
  fake.withoutTurn = 0;
  fake.files.erase("/profile.tmp");
  const int before = fake.operations();
  passes = 0;
  loopPass = [&] { if (++passes == 10) { gate.set(false); fileLock().give(); } };
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_MACHINE_IN_USE && fake.operations() == before && !fileLock().taken());
  gate.set(true);
  CHECK(files->check(text.c_str(), text.size(), refusal) && fileLock().tryTake());
  loopPass = [&] { if (fileLock().taken()) fileLock().give(); else if (files->changeWaits()) CHECK(files->applyChange()); };
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_IN_PLACE && fake.withoutTurn == 0 && !fileLock().taken());
  // taken, and refused by the flash
  CHECK(files->check(text.c_str(), text.size(), refusal));
  loopPass = [&] { if (files->changeWaits()) { fake.refusal = RENAME_REFUSED; CHECK(!files->applyChange()); } };
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_NOT_WRITTEN && files->failure() != nullptr);
  CHECK(files->check(text.c_str(), text.size(), refusal));
  fake.refusal = WRITE_REFUSED;
  CHECK(carryProfileOrder(*files, gate, nowMs, restMs) == PROFILE_NOT_WRITTEN);
  printf("the order: ok\n");
}

static void theAnswers() {
  newBoard();
  putFile("/profile_5.json", "{ \"a\": \"\\\"\" ");
  start();
  CHECK(removeProfile("flat"));
  char line[PROFILE_LINE_SIZE];
  CHECK(profileLine(line, sizeof(line), *files, 0) && strstr(line, "{\"id\":\"current_auto\",\"slot\":0,\"name\":\"Ascaso\"") == line);
  CHECK(strstr(line, "\"utility\":false,\"from\":\"firmware\",\"shown\":true,\"problem\":\"\"}") != nullptr);
  CHECK(!profileLine(line, sizeof(line), *files, 6) && line[0] == 0);
  CHECK(profileLine(line, sizeof(line), *files, 5) && strstr(line, "\"id\":\"bloom\"") && strstr(line, "\"problem\":\"not a JSON"));
  CHECK(profileLine(line, sizeof(line), *files, 9) && strstr(line, "\"id\":\"clean\",\"slot\":0") && strstr(line, "\"utility\":true"));
  char text[40];
  jsonText(text, sizeof(text), "a\"b\\c\nd");
  CHECK(strcmp(text, "\"a\\\"b\\\\c?d\"") == 0);
  jsonText(text, 16, "a long one that does not fit \"");
  CHECK(strlen(text) < 16 && text[strlen(text) - 1] == '"');
  profileRefusalLine(line, sizeof(line), {2, "phases.2.pump", "too \"high\""});
  CHECK(strcmp(line, "{\"field\":\"phases.2.pump\",\"why\":\"too \\\"high\\\"\"}") == 0);
  printf("the answers: ok\n");
}

int main() {
  t = 1000;
  whateverIsInTheFiles();
  theFilesOfTheRepository();
  checksOfTheBoard();
  slotsAndNames();
  keptPlaces();
  theMarkOfARemoval();
  failedRemoval();
  powerCuts("a profile replaced", [] { return send(profile("mine", "Mine", "7", "\"menu\": false, ")); }, "mine", "mine");
  powerCuts("a profile removed", [] { return removeProfile("mine"); }, "mine", "");
  // (removed whole, then the power is lost while the new one takes the slot)
  powerCuts("a slot that changes hands", [] {
    if (profileOfSlot(7).slot == 7 && strcmp(profileOfSlot(7).id, "mine") == 0 && !removeProfile("mine")) return false;
    return send(profile("next", "Next", "7"));
  }, "mine", "next");
  cutWhileAdding();
  refusedWrites();
  theOrder();
  theAnswers();
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails);
  return fails ? 1 : 0;
}
