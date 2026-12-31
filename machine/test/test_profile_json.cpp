// The profiles read from their JSON at run time (src/common/model/ProfileReader.h, for the ESP32; the Nano R4 has the generated Profiles.h):
//   - each file of docs/profiles gives the profile of Profiles.h, field by field;
//   - the slots; both sides of the limits; a hostile text (cut, too long, too deep, wrong types, changed at random).
// The comparison with tools/profile_to_header.py on thousands of profiles is in profile_json_compare.py, which starts this program with
// --answers <file of cases>: one line per case, the profile or its refusal.
//
// Each text is read from memory that ends just before a page that cannot be read (GuardedText), so that one byte too many stops the
// test, on a compiler without the address sanitizer too (the one of the PC of the machine; run.sh uses the sanitizers it finds).

#include <dirent.h>
#include <float.h>
#include <math.h>
#include <string.h>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "TestSupport.h"
#include "src/common/model/Profiles.h"
#include "src/common/model/ProfileReader.h"
#include "src/common/model/JsonText.h"

// ---- the texts

class GuardedText {
public:
  GuardedText() {
#ifdef _WIN32
    page_ = (char *)VirtualAlloc(0, SIZE + 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    const bool guarded = page_ && VirtualProtect(page_ + SIZE, 65536, PAGE_NOACCESS, &old);
#else
    page_ = (char *)mmap(0, SIZE + 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    const bool guarded = page_ != MAP_FAILED && mprotect(page_ + SIZE, 65536, PROT_NONE) == 0;
#endif
    if (!guarded) {
      printf("FAIL: no guarded memory\n");
      exit(1);
    }
  }
  const char *hold(const std::string &text) {
    char *at = page_ + SIZE - text.size();
    memcpy(at, text.data(), text.size());
    return at;
  }

private:
  static const size_t SIZE = 2 * 65536;
  char *page_;
};

static OwnedProfile got;
static ProfileRefusal why;

static bool read(const std::string &text, const ProfileSlots *slots = 0, const char *fileName = "trial.json") {
  static GuardedText guarded;
  memset(&why, 0x55, sizeof(why));
  const bool taken = readProfile(guarded.hold(text), text.size(), fileName, slots, got, why);
  // whatever the text: a profile that can run and no message, or an empty one and a reason
  CHECK(memchr(why.field, 0, sizeof(why.field)) && memchr(why.why, 0, sizeof(why.why)));
  CHECK(taken == (got.profile().phaseCount > 0) && taken == (why.why[0] == 0) && got.profile().phaseCount <= PROFILE_MAX_PHASES);
  return taken;
}

// Refused, on this field
static bool refused(const std::string &text, const char *field, const ProfileSlots *slots = 0) {
  if (read(text, slots)) {
    printf("taken: %s\n", text.substr(0, 300).c_str());
    return false;
  }
  if (strcmp(why.field, field) != 0) {
    printf("refused on \"%s\" (%s), not on \"%s\"\n", why.field, why.why, field);
    return false;
  }
  return true;
}

static bool taken(const std::string &text, const ProfileSlots *slots = 0) {
  if (read(text, slots)) {
    return true;
  }
  printf("refused: %s: %s\n", why.field, why.why);
  return false;
}

static std::string repeat(const std::string &text, unsigned times) {
  std::string all;
  while (times-- > 0) {
    all += text;
  }
  return all;
}

// A profile that is taken; `from` replaced by `to`
static const std::string BASE =
  "{\"id\": \"trial\", \"slot\": 8, \"label\": \"Trial\", \"menu\": false, \"phases\": [\n"
  "  {\"name\": \"Fill\", \"phase\": \"preinfusion\", \"valve\": 1, \"duration\": 9, \"transition\": {\"type\": \"linear\", \"duration\": 2, \"adaptive\": true},\n"
  "   \"pump\": {\"target\": \"pressure\", \"pressure\": 3, \"flow\": 2}, \"targets\": [{\"type\": \"pressure\", \"operator\": \"gte\", \"value\": 2.5}]},\n"
  "  {\"name\": \"Main\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 40, \"pump\": 100, \"targets\": [{\"type\": \"volumetric\", \"operator\": \"gte\", \"value\": 40}]}]}";

static std::string with(const std::string &from, const std::string &to, std::string text = BASE) {
  const size_t at = text.find(from);
  if (at == std::string::npos) {
    printf("FAIL: \"%s\" is not in the text\n", from.c_str());
    fails++;
    return text;
  }
  return text.replace(at, from.size(), to);
}

// ---- the files of the repository

static std::string fileText(const std::string &path) {
  std::string text;
  FILE *file = fopen(path.c_str(), "rb");
  if (!file) {
    return text;
  }
  char part[4096];
  for (size_t length; (length = fread(part, 1, sizeof(part), file)) > 0;) {
    text.append(part, length);
  }
  fclose(file);
  return text;
}

static std::vector<std::string> profileFiles() {
  std::vector<std::string> names;
  DIR *folder = opendir("docs/profiles");
  while (dirent *entry = folder ? readdir(folder) : 0) {
    const std::string name = entry->d_name;
    if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0) {
      names.push_back(name);
    }
  }
  if (folder) {
    closedir(folder);
  }
  return names;
}

static bool sameText(const char *a, const char *b) {
  return a == b || (a && b && strcmp(a, b) == 0);
}

// Field by field: a field added to ShotProfile.h must be added here
static void checkSame(const ShotProfile &a, const ShotProfile &b) {
  CHECK(sameText(a.id, b.id) && sameText(a.label, b.label) && sameText(a.shortName, b.shortName));
  CHECK(a.menu == b.menu && a.utility == b.utility && a.unheated == b.unheated && a.slot == b.slot && a.phaseCount == b.phaseCount);
  for (uint8_t i = 0; i < PROFILE_MAX_PHASES; i++) {   // the empty ones too
    const ProfilePhase &p = a.phases[i], &q = b.phases[i];
    CHECK(sameText(p.name, q.name) && p.kind == q.kind && p.valve == q.valve && p.durationSeconds == q.durationSeconds);
    CHECK(p.transition == q.transition && p.adaptive == q.adaptive && p.rampOver == q.rampOver && p.adjustable == q.adjustable);
    CHECK(p.transitionSeconds == q.transitionSeconds);
    CHECK(p.pump.mode == q.pump.mode && p.pump.level == q.pump.level);
    CHECK(p.pump.flowMlPerS == q.pump.flowMlPerS && p.pump.pressureBar == q.pump.pressureBar);
    CHECK(p.targetCount == q.targetCount);
    for (uint8_t j = 0; j < PROFILE_MAX_TARGETS; j++) {
      CHECK(p.targets[j].type == q.targets[j].type && p.targets[j].op == q.targets[j].op && p.targets[j].value == q.targets[j].value);
    }
  }
}

static void checkFiles(const std::vector<std::string> &files) {
  const uint8_t listed = sizeof(PROFILE_LIST) / sizeof(PROFILE_LIST[0]);
  CHECK(files.size() == listed);
  for (const std::string &file : files) {
    CHECK(taken(fileText("docs/profiles/" + file)));
    uint8_t found = 0;
    for (const ShotProfile *generated : PROFILE_LIST) {
      if (sameText(generated->id, got.profile().id)) {
        checkSame(got.profile(), *generated);
        found++;
      }
    }
    CHECK(found == 1);
  }
}

// ---- what the object keeps

static void checkOwnedProfile() {
  CHECK(taken(BASE));
  OwnedProfile first = got;                      // a copy has its own names
  CHECK(taken(with("Trial", "Other", with("Fill", "Later"))));
  CHECK(sameText(first.profile().label, "Trial") && sameText(first.profile().phases[0].name, "Fill"));
  CHECK(sameText(got.profile().label, "Other") && sameText(got.profile().phases[0].name, "Later"));
  first = got;
  got = OwnedProfile();
  CHECK(got.profile().phaseCount == 0 && sameText(first.profile().phases[1].name, "Main") && first.profile().phases[2].name == 0);
  CHECK(!read("{}") && got.profile().phaseCount == 0 && got.profile().id[0] == 0);   // a refusal leaves nothing of the one before
}

// ---- the slots

static void checkSlots() {
  const std::string noSlot = with("\"slot\": 8, ", "");
  ProfileSlots slots;
  CHECK(sameText(slots.ownerOf(0), "current_auto") && slots.nextFree() == 1);
  CHECK(slots.slotOf("flat") == PROFILE_NO_SLOT && slots.slotOf("") == PROFILE_NO_SLOT);
  // those of the machine, "Const Flow" removed on 2026-12-27 included
  CHECK(slots.give("adaptive", 1) && slots.give("manual", 2) && slots.give("time", 3) && slots.give("constant_flow", 4));
  CHECK(slots.give("bloom", 5) && slots.give("flat", 6) && slots.give("flat", 6));   // (given twice: nothing changes)
  CHECK(slots.nextFree() == 7);

  CHECK(slots.check("flat", 6) == PROFILE_SLOT_OK && slots.check("new", 7) == PROFILE_SLOT_OK && slots.check("new", 8) == PROFILE_SLOT_OK);
  CHECK(slots.check("flat", 7) == PROFILE_SLOT_CHANGED && slots.check("flat", 1) == PROFILE_SLOT_CHANGED);
  CHECK(slots.check("new", 6) == PROFILE_SLOT_TAKEN && slots.check("new", 0) == PROFILE_SLOT_TAKEN);
  CHECK(slots.check("new", 4) == PROFILE_SLOT_TAKEN && slots.check("constant_flow", 4) == PROFILE_SLOT_OK);
  CHECK(slots.check("new", PROFILE_SLOTS) == PROFILE_SLOT_TAKEN && slots.check("new", PROFILE_NO_SLOT) == PROFILE_SLOT_TAKEN);
  CHECK(!slots.give("new", 4) && !slots.give("flat", 7) && !slots.give("new", 9) && !slots.give("", 7));
  CHECK(!slots.give(std::string(PROFILE_ID_SIZE, 'a').c_str(), 7) && slots.nextFree() == 7);

  // in a file: the rule for the slot it has, the slot it gets when it has none
  CHECK(taken(BASE, &slots) && got.profile().slot == 8);
  CHECK(taken(noSlot, &slots) && got.profile().slot == 7);
  CHECK(taken(with("\"slot\": 8", "\"slot\": null"), &slots) && got.profile().slot == 7);
  CHECK(taken(with("trial", "flat", noSlot), &slots) && got.profile().slot == 6);
  CHECK(taken(with("trial", "flat", with("8", "6")), &slots) && refused(with("trial", "flat"), "slot", &slots));
  CHECK(refused(with("8", "6"), "slot", &slots) && refused(with("8", "4"), "slot", &slots));
  CHECK(refused(noSlot, "slot"));

  // the last one, then none
  CHECK(slots.give("new", 8) && slots.nextFree() == 7 && slots.give("last", 7));   // the lowest free one, a hole too
  CHECK(slots.nextFree() == PROFILE_NO_SLOT && refused(noSlot, "slot", &slots));

  // a removed profile: its slot goes to the next one; if it comes back it is a new profile
  CHECK(slots.remove("constant_flow") && !slots.remove("constant_flow") && sameText(slots.ownerOf(4), ""));
  CHECK(slots.slotOf("constant_flow") == PROFILE_NO_SLOT && slots.nextFree() == 4);
  CHECK(taken(noSlot, &slots) && got.profile().slot == 4 && taken(with("8", "4"), &slots) && refused(with("8", "7"), "slot", &slots));
  CHECK(slots.give("trial", 4) && slots.check("constant_flow", 4) == PROFILE_SLOT_TAKEN && slots.nextFree() == PROFILE_NO_SLOT);
  CHECK(slots.remove("bloom") && slots.remove("adaptive") && slots.nextFree() == 1 && slots.slotOf("flat") == 6);   // the others do not move
  // "current_auto" always stays; what is not there cannot go
  CHECK(!slots.remove("current_auto") && slots.slotOf("current_auto") == 0 && !slots.remove("") && !slots.remove("unknown"));

  // "current_auto" is the only one with the slot 0; a utility needs none and takes none
  const std::string automatic = with("trial", "current_auto", with("false", "true", with("\"slot\": 8", "\"slot\": 0")));
  CHECK(taken(automatic) && taken(automatic, &slots));
  CHECK(refused(with("true, \"phases", "false, \"phases", automatic), "slot") && refused(with("\"slot\": 0", "\"slot\": 1", automatic), "slot"));
  CHECK(refused(with("\"slot\": 8", "\"slot\": 0"), "slot"));
  const std::string utility = "{\"label\": \"Wash\", \"utility\": true, \"phases\": [{\"name\": \"a\", \"phase\": \"brew\", \"valve\": 1, \"duration\": 5, \"pump\": 100}]}";
  CHECK(taken(utility, &slots) && got.profile().slot == 0 && got.profile().utility == 1 && sameText(got.profile().id, "trial"));
  CHECK(taken(utility));
}

// ---- both sides of each limit

static void checkLimits() {
  const std::string phase = "{\"name\": \"a\", \"phase\": \"brew\", \"valve\": 1, \"pump\": 100}";
  const auto phases = [&](unsigned count) {
    return "{\"slot\": 1, \"label\": \"a\", \"phases\": [" + phase + repeat(", " + phase, count - 1) + "]}";
  };
  CHECK(taken(phases(1)) && taken(phases(10)) && refused(phases(11), "phases") && refused(with(phase, "", phases(1)), "phases"));
  const std::string target = "{\"type\": \"volumetric\", \"operator\": \"gte\", \"value\": 40}", more = ", {\"type\": \"flow\", \"operator\": \"lte\", \"value\": 1}";
  CHECK(taken(with(target, target + repeat(more, 2))) && refused(with(target, target + repeat(more, 3)), "phases.1.targets"));

  CHECK(taken(with("\"duration\": 40", "\"duration\": 600")) && got.profile().phases[1].durationSeconds == 600);
  CHECK(taken(with("\"duration\": 40", "\"duration\": 0")) && taken(with("\"duration\": 40", "\"duration\": 6e2")));
  CHECK(refused(with("\"duration\": 40", "\"duration\": 601"), "phases.1.duration") && refused(with("\"duration\": 40", "\"duration\": -1"), "phases.1.duration"));
  CHECK(refused(with("\"duration\": 40", "\"duration\": 7.5"), "phases.1.duration") && why.phase == 1);

  CHECK(taken(with("\"pump\": 100", "\"pump\": 0")) && refused(with("\"pump\": 100", "\"pump\": 101"), "phases.1.pump"));
  CHECK(refused(with("\"pump\": 100", "\"pump\": -1"), "phases.1.pump") && refused(with("\"pump\": 100", "\"pump\": 50.5"), "phases.1.pump"));
  CHECK(taken(with("\"pressure\": 3", "\"pressure\": 11")) && refused(with("\"pressure\": 3", "\"pressure\": 11.000000000000002"), "phases.0.pump.pressure"));
  CHECK(taken(with("\"pressure\": 3", "\"pressure\": 0")) && refused(with("\"pressure\": 3", "\"pressure\": -0.1"), "phases.0.pump.pressure"));
  CHECK(taken(with("\"flow\": 2", "\"flow\": 0")) && refused(with("\"flow\": 2", "\"flow\": -0.1"), "phases.0.pump.flow"));
  CHECK(taken(with("\"duration\": 2", "\"duration\": 0")) && refused(with("\"duration\": 2", "\"duration\": -0.1"), "phases.0.transition.duration"));

  CHECK(taken(with("8", "1")) && refused(with("8", "9"), "slot") && refused(with("8", "-1"), "slot") && refused(with("8", "8.0"), "slot"));
  CHECK(taken(with("Trial", "Eleven char")) && refused(with("Trial", "Twelve chars"), "shortName") && refused(with("Trial", ""), "shortName"));
  CHECK(taken(with("Trial", "Pr\xC3\xA9 \\u00e9t\xC3\xA9 1\xC2\xBD")) && sameText(got.profile().label, "Pre ete 112"));   // 11 characters once the accents are removed
  CHECK(refused(with("trial", "tri-al"), "id") && refused(with("trial", "9bar"), "id"));

  // the values as the compiler rounds those of Profiles.h
  CHECK(taken(with("2.5", "1.2")) && got.profile().phases[0].targets[0].value == 1.2f);
  CHECK(taken(with("2.5", "8.600000000000000000001")) && got.profile().phases[0].targets[0].value == 8.6f);
  CHECK(taken(with("2.5", "3.4028234e38")) && refused(with("2.5", "3.5e38"), "phases.0.targets.0.value"));
  CHECK(refused(with("2.5", "1e999"), "phases.0.targets.0.value") && refused(with("2.5", repeat("9", 5000)), "phases.0.targets.0.value"));
  CHECK(taken(with("2.5", "1e-999")) && got.profile().phases[0].targets[0].value == 0.0f);

  // the memory of the names
  const std::string shortName = "\"shortName\": \"Short\", \"label\": \"";
  CHECK(taken(with("\"label\": \"Trial", shortName + repeat("a", PROFILE_LABEL_SIZE - 1))));
  CHECK(refused(with("\"label\": \"Trial", shortName + repeat("a", PROFILE_LABEL_SIZE)), "label"));
  CHECK(refused(with("\"label\": \"Trial", shortName + repeat("\\u33c2", PROFILE_LABEL_SIZE / 3)), "label"));   // several letters each
  CHECK(taken(with("Fill", repeat("b", PROFILE_PHASE_NAME_SIZE - 1))) && refused(with("Fill", repeat("b", PROFILE_PHASE_NAME_SIZE)), "phases.0.name"));
  CHECK(taken(with("trial", repeat("c", PROFILE_ID_SIZE - 1))) && refused(with("trial", repeat("c", PROFILE_ID_SIZE)), "id"));
  const std::string noId = with("\"id\": \"trial\", ", "");
  CHECK(read(noId, 0, "my_file.json") && sameText(got.profile().id, "my_file") && read(noId, 0, "my_file") && sameText(got.profile().id, "my_file"));
  CHECK(!read(noId, 0, "") && !read(noId, 0, ".json") && !read(noId, 0, "../a.json") && !read(noId, 0, repeat("a", 5000).c_str()));
  CHECK(refused(with("Fill", "a\\nb"), "phases.0.name") && refused(with("Fill", "a\\u0000b"), "phases.0.name"));
}

// ---- a text that is not made to be read

static void checkHostile(const std::vector<std::string> &files) {
  CHECK(refused("", "") && refused(" \n", "") && refused("null", "") && refused("[]", "") && refused("12", "") && refused("\"a\"", ""));
  CHECK(refused("{}", "phases") && refused("{\"phases\": {}}", "phases") && refused("{\"phases\": [1]}", "phases.0"));
  for (const char *text : { "{", "{\"", "{\"a", "{\"a\"", "{\"a\":", "{\"a\":1", "{\"a\":1,", "{\"a\":1,}", "{,}", "{\"a\" 1}", "{a: 1}", "{'a': 1}", "{\"a\":[1,]}",
                            "{\"a\":[,1]}", "{\"a\":[1 2]}", "{\"a\":1]", "{\"a\":[1}", "{} {}", "{} x", "{}}", "{\"a\":tru}", "{\"a\":True}", "{\"a\":NaN}",
                            "{\"a\":Infinity}", "{\"a\":-Infinity}", "{\"a\":-}", "{\"a\":+1}", "{\"a\":01}", "{\"a\":1.}", "{\"a\":.5}", "{\"a\":1e}", "{\"a\":1e+}",
                            "{\"a\":0x10}", "{\"a\":\"\\x\"}", "{\"a\":\"\\u12g4\"}", "{\"a\":\"\\u12", "{\"a\":\"\\", "{\"a\":\"\t\"}", "{\"a\":1 /* no */}",
                            "\xEF\xBB\xBF{}" }) {
    CHECK(refused(text, ""));
    CHECK(refused(with("\"menu\": false", std::string("\"_note\": ") + text), ""));   // inside a good one too
  }
  // UTF-8: cut, too long, a surrogate, past the last character, a byte that starts nothing
  for (const char *bad : { "\xC3", "\xE2\x82", "\xF0\x9F\x98", "\xC0\x80", "\xE0\x80\x80", "\xF0\x80\x80\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\x80", "\xFF", "\xC3(" }) {
    CHECK(refused(with("Trial", bad), "") && refused(with("menu", bad), ""));
    CHECK(refused(std::string("{\"a\":\"") + bad, ""));
  }
  CHECK(taken(with("Trial", "a\xF0\x9F\x98\x80\\ud83d\\ude00\\ud83d\\u20ac\\ude00z")) && sameText(got.profile().label, "az"));

  // cut anywhere; a 0 anywhere
  for (size_t i = 0; i < BASE.size(); i++) {
    CHECK(!read(BASE.substr(0, i)));
    std::string cut = BASE;
    cut[i] = 0;
    CHECK(!read(cut));
  }

  // too long, too deep (where nothing reads it), up to the limit
  CHECK(taken(BASE + repeat(" ", PROFILE_TEXT_MAX - BASE.size())) && refused(BASE + repeat(" ", PROFILE_TEXT_MAX + 1 - BASE.size()), ""));
  const auto deep = [](unsigned depth) { return with("\"menu\": false", "\"_note\": " + repeat("[", depth) + repeat("]", depth)); };
  CHECK(taken(deep(JSON_DEPTH_MAX - 1)) && refused(deep(JSON_DEPTH_MAX), "") && refused(deep(8000), ""));
  CHECK(refused(repeat("[", PROFILE_TEXT_MAX), "") && refused(repeat("{\"a\":", PROFILE_TEXT_MAX / 5), ""));
  CHECK(refused(with("\"id\"", "\"phases\": [" + repeat("0,", 7000) + "0], \"id\"", with("\"phases\"", "\"other\"")), "phases"));   // 7001 phases
  CHECK(refused(with("[{\"type\": \"volumetric\"", "[" + repeat("1,", 7000) + "{\"type\": \"volumetric\""), "phases.1.targets"));

  // a key given twice: the last one, as for Python and the page; a key written with escapes is the same key
  CHECK(taken(with("\"slot\": 8", "\"slot\": 99, \"slot\": 3")) && got.profile().slot == 3 && refused(with("\"slot\": 8", "\"slot\": 3, \"slot\": 99"), "slot"));
  CHECK(taken(with("\"slot\": 8", "\"s\\u006Cot\": 5")) && got.profile().slot == 5);
  CHECK(taken(with("\"menu\": false", "\"menu\\u0000\": true, \"\": 1")) && got.profile().menu == 0);

  // changed at random, always the same way: bytes changed, removed, repeated. What is taken is a profile (read() checks it)
  uint32_t seed = 261228;
  const auto random = [&seed](uint32_t below) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % below; };
  static const char BYTES[] = "{}[]\",:\\0123456789.-+eEtfn \n\0\x80\xC3\xFF";
  std::vector<std::string> texts(1, BASE);
  for (const std::string &file : files) {
    texts.push_back(fileText("docs/profiles/" + file));
  }
  unsigned good = 0;
  for (unsigned i = 0; i < 40000; i++) {
    std::string text = texts[random((uint32_t)texts.size())];
    for (uint32_t changes = 1 + random(3); changes > 0; changes--) {
      const uint32_t at = random((uint32_t)text.size() - 40), length = 1 + random(30);
      switch (random(4)) {
        case 0: text.erase(at, length); break;
        case 1: text.insert(random((uint32_t)text.size()), text.substr(at, length)); break;
        case 2: text[at] = (char)random(256); break;
        default: text[at] = BYTES[random(sizeof(BYTES) - 1)];
      }
    }
    good += read(text) ? 1 : 0;
  }
  CHECK(good > 1000 && good < 39000);   // (it goes deeper than the check of the JSON)
}

// ---- the answers for profile_json_compare.py, a profile written as profile_to_header.py writes it, but for its numbers: the bits of the float

static void printFloat(float value, const char *after) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  printf("#%08lx%s", (unsigned long)bits, after);
}

static void printProfile(const ShotProfile &p) {
  static const char *const KIND[] = { "PREINFUSION", "BREW" }, *const RAMP[] = { "TIME", "CUP", "PUMPED" }, *const OP[] = { "GTE", "LTE" };
  static const char *const TRANSITION[] = { "INSTANT", "LINEAR", "EASE_IN", "EASE_OUT", "EASE_IN_OUT" };
  static const char *const PUMP[] = { "LEVEL", "FLOW", "PRESSURE", "CONSTANT_FLOW", "HELD_FLOW" };
  static const char *const TARGET[] = { "PUMPED", "VOLUMETRIC", "RESISTANCE", "PRESSURE", "FLOW" };
  printf("TAKEN \"%s\", \"%s\", \"%s\", %u, %u, %u, %u, %u, {", p.id, p.label, p.shortName, p.menu, p.utility, p.unheated, p.slot, p.phaseCount);
  for (uint8_t i = 0; i < PROFILE_MAX_PHASES; i++) {
    const ProfilePhase &phase = p.phases[i];
    printf(phase.name ? "%s{ \"%s\"" : "%s{ 0", i ? "," : "", phase.name);
    printf(", PROFILE_KIND_%s, %u, %u, PROFILE_TRANSITION_%s, %u, PROFILE_RAMP_%s, %u, ", KIND[phase.kind], phase.valve, phase.durationSeconds,
           TRANSITION[phase.transition], phase.adaptive, RAMP[phase.rampOver], phase.adjustable);
    printFloat(phase.transitionSeconds, "");
    printf(", { PROFILE_PUMP_%s, %u, ", PUMP[phase.pump.mode], phase.pump.level);
    printFloat(phase.pump.flowMlPerS, ", ");
    printFloat(phase.pump.pressureBar, " }");
    printf(", %u, { ", phase.targetCount);
    for (uint8_t j = 0; j < PROFILE_MAX_TARGETS; j++) {
      const ProfileTarget &target = phase.targets[j];
      if (j < phase.targetCount) {
        printf("%s{ PROFILE_TARGET_%s, PROFILE_OP_%s, ", j ? ", " : "", TARGET[target.type], OP[target.op]);
      } else {
        printf("%s{ %u, %u, ", j ? ", " : "", target.type, target.op);
      }
      printFloat(target.value, " }");
    }
    printf(" } }");
  }
  printf("}\n");
}

// The cases: the length of each in decimal, a line end, then its bytes
static int answer(const char *path) {
  const std::string cases = fileText(path);
  for (size_t at = 0; at < cases.size();) {
    const size_t line = cases.find('\n', at), length = strtoul(cases.c_str() + at, 0, 10);
    if (read(cases.substr(line + 1, length))) {
      printProfile(got.profile());
    } else {
      printf("REFUSED %s: %s\n", why.field, why.why);
    }
    at = line + 1 + length;
  }
  return fails;
}

int main(int argc, char **argv) {
  if (argc == 3 && strcmp(argv[1], "--answers") == 0) {
    return answer(argv[2]);
  }
  const std::vector<std::string> files = profileFiles();   // (run from machine/, as run.sh does)
  checkFiles(files);
  checkOwnedProfile();
  checkSlots();
  checkLimits();
  checkHostile(files);
  if (fails == 0) {
    printf("test_profile_json: ALL OK\n");
  }
  return fails;
}
