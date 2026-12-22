// The map of the data flash, found by WRITING: every value is saved by the firmware (SettingsStore, Journal, BootLog) in a stub EEPROM
// and the bytes it touched are its place. Nothing here repeats an address of the firmware, so the map follows the code.
// It fails when two values share a byte, when a value is cut in pieces, or when what was saved is not read back once all is saved.
//
//   test_flash_map                    the checks
//   test_flash_map --page <template>  the checks, then the page docs/flash_map.html on the output (tools/flash_map.sh)
//
// A value ADDED to the storage has to be added to buildMap(): the test cannot guess it exists.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <vector>
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/storage/BootLog.h"
#include "src/core/storage/Flash.h"
#include "src/core/storage/Journal.h"
#include "src/core/storage/SettingsStore.h"
#include "TestSupport.h"

typedef std::set<int> Bytes;
typedef std::function<void()> Write;
static const int FLASH_BYTES = 8192;
static const SettingsStore store;

// ----- What a write touches

// The bytes a write leaves different from the flash it found: tried on a flash of 0x00 and on one of 0xFF, a byte written cannot be
// equal to both
static Bytes touched(const Write &write) {
  Bytes bytes;
  for (int fill = 0; fill <= 0xFF; fill += 0xFF) {
    memset(EEPROM.mem, fill, sizeof(EEPROM.mem));
    write();
    for (int i = 0; i < FLASH_BYTES; i++) {
      if (EEPROM.mem[i] != fill) bytes.insert(i);
    }
  }
  return bytes;
}

// The bytes that differ between two writes of the same area: those of the field that changed (and the checksum over it)
static Bytes changed(const Write &one, const Write &other) {
  static uint8_t first[FLASH_BYTES];
  memset(EEPROM.mem, 0, sizeof(EEPROM.mem));
  one();
  memcpy(first, EEPROM.mem, sizeof(first));
  memset(EEPROM.mem, 0, sizeof(EEPROM.mem));
  other();
  Bytes bytes;
  for (int i = 0; i < FLASH_BYTES; i++) {
    if (EEPROM.mem[i] != first[i]) bytes.insert(i);
  }
  return bytes;
}

static Bytes minus(const Bytes &from, const Bytes &these) {
  Bytes rest;
  for (int a : from) if (!these.count(a)) rest.insert(a);
  return rest;
}

static Bytes common(const Bytes &a, const Bytes &b) { return minus(a, minus(a, b)); }

// ----- The map

struct Item {
  int address, size;
  std::string family;   // the colour of the page: set, learn, meas, jour, sys, old, free
  std::string code;     // in the cell
  std::string text, format, standard;
  int record;           // the slot of the profile record it is in, -1 = none
};
static std::vector<Item> items;
static int owner[FLASH_BYTES];   // the item of each byte, -1 = none

static void add(const Bytes &bytes, const char *family, const std::string &code, const std::string &text, const std::string &format = "",
                const std::string &standard = "", int record = -1) {
  if (bytes.empty()) { printf("FAIL: nothing is written for \"%s\"\n", text.c_str()); fails++; return; }
  const int first = *bytes.begin(), size = (int)bytes.size();
  if (*bytes.rbegin() - first + 1 != size) { printf("FAIL: \"%s\" is not in one piece from %d\n", text.c_str(), first); fails++; }
  for (int a : bytes) {
    if (owner[a] >= 0) { printf("FAIL: byte %d is of \"%s\" and of \"%s\"\n", a, items[owner[a]].text.c_str(), text.c_str()); fails++; }
    owner[a] = (int)items.size();
  }
  items.push_back({first, size, family, code, text, format, standard, record});
}

static Bytes area(int from, int size) {
  Bytes bytes;
  for (int a = from; a < from + size; a++) bytes.insert(a);
  return bytes;
}

static std::string number(float value, int decimals = 0) {
  char text[24];
  snprintf(text, sizeof(text), "%.*f", decimals, value);
  return text;
}

// ----- The settings: two values of a field whose bytes all differ (the store writes them as they are: the limits are for reading)
static const int16_t ONE = 0x1111, OTHER = 0x2222;
static float pattern(uint8_t byte) { float f; memset(&f, byte, sizeof(f)); return f; }

// All the profiles alike, so that another profile chosen changes its own byte only
static Settings plain() {
  Settings s = {};
  s.timeSeconds = ONE;
  s.boiler = 1;
  for (ProfileValues &values : s.stored) values = s.current();
  return s;
}

typedef std::function<void(Settings &, int16_t)> Field;
static Bytes ofField(const Field &set, bool remote) {
  Settings one = plain(), other = plain();
  set(one, ONE);
  set(other, OTHER);
  return changed([&] { remote ? store.saveRemote(one) : store.save(one); }, [&] { remote ? store.saveRemote(other) : store.save(other); });
}

static void buildSettings(const Settings &standard) {
  Settings s = plain();
  Bytes left = touched([&] { store.save(s); });
  auto field = [&](const char *family, const char *code, const char *text, const char *format, const std::string &def, const Field &set) {
    const Bytes bytes = ofField(set, false);
    add(bytes, family, code, text, format, def);
    left = minus(left, bytes);
  };
  field("set", "Fl", "Duration of the flush", "1 byte, s", number(standard.flush), [](Settings &x, int16_t v) { x.flush = v; });
  field("set", "Wa", "Water of the warm up of the cup", "1 byte, ml", number(standard.warm), [](Settings &x, int16_t v) { x.warm = v; });
  field("set", "Pr", "Profile chosen (its slot)", "1 byte", number(standard.slot()), [](Settings &x, int16_t v) { x.profile = v == ONE ? 0 : 1; });
  field("set", "Steam", "Steaming temperature", "int16, °C", number(standard.steamingTemperature), [](Settings &x, int16_t v) { x.steamingTemperature = v; });
  field("set", "Time", "Duration of the profile Time", "int16, s", number(standard.timeSeconds), [](Settings &x, int16_t v) { x.timeSeconds = v; });

  // The record of each profile, seen while another one is chosen
  for (int slot = 0; slot < PROFILE_SLOTS; slot++) {
    struct { const char *family, *code, *text, *format; std::function<void(ProfileValues &, int16_t)> set; } fields[] = {
      {"set", "T°", "Temperature", "1 byte, °C", [](ProfileValues &p, int16_t v) { p.temperature = v; }},
      {"set", "Vol", "Volume", "1 byte, ml", [](ProfileValues &p, int16_t v) { p.volume = v; }},
      {"set", "Pre", "Pre-infusion (ml, or Auto)", "1 byte", [](ProfileValues &p, int16_t v) { p.preinfusion = v; }},
      {"set", "Wait", "Wait", "1 byte, s", [](ProfileValues &p, int16_t v) { p.preinfusionWait = v; }},
      {"set", "Lim", "Flow limit (0 = none)", "1 byte, 0.1 ml/s", [](ProfileValues &p, int16_t v) { p.flowLimit = v; }},
      {"set", "Pu", "Pump in the pre-infusion (0 = the profile's)", "1 byte, %", [](ProfileValues &p, int16_t v) { p.preinfusionPump = v; }},
      {"set", "Max", "Timeout of the pre-infusion", "1 byte, s", [](ProfileValues &p, int16_t v) { p.preinfusionTimeout = v; }},
      {"learn", "Loss", "Loss, corrected by the machine", "float, ml", [](ProfileValues &p, int16_t v) { p.loss = pattern((uint8_t)v); }},
    };
    std::vector<Bytes> found;
    for (auto &f : fields) {
      found.push_back(ofField([&](Settings &x, int16_t v) {
        x.profile = profileIndexOfSlot(slot == 0 ? 1 : 0);
        f.set(x.stored[slot], v);
      }, false));
    }
    const Bytes checksum = common(found[0], found[1]);   // what two different fields both change
    for (size_t i = 0; i < found.size(); i++) {
      const Bytes own = minus(found[i], checksum);
      add(own, fields[i].family, fields[i].code, fields[i].text, fields[i].format, "", slot);
      left = minus(left, own);
    }
    add(checksum, "sys", "Σ", "Checksum", "1 byte", "", slot);
    left = minus(left, checksum);
  }
  add(left, "sys", "Mark", "Marker of a written flash", "1 byte");   // the only byte that no field changes
}

static void buildRemote(const Settings &standard) {
  Settings s = plain();
  Bytes left = touched([&] { store.saveRemote(s); });
  struct { const char *family, *code, *text, *format; std::string standard; Field set; } fields[] = {
    {"set", "Off", "Temperature offset", "1 byte, °C", number(standard.tempOffset), [](Settings &x, int16_t v) { x.tempOffset = v; }},
    {"set", "Stby", "Standby", "1 byte, min", number(standard.standbyMinutes), [](Settings &x, int16_t v) { x.standbyMinutes = v; }},
    {"set", "St", "Timeout of the steaming mode", "1 byte, min", number(standard.steamTimeoutMinutes), [](Settings &x, int16_t v) { x.steamTimeoutMinutes = v; }},
    {"old", "–", "Pump of the pre-infusion (written, not read any more)", "", "", [](Settings &x, int16_t v) { x.preinfusionPump = v; }},
    {"old", "–", "Timeout of the pre-infusion (written, not read any more)", "", "", [](Settings &x, int16_t v) { x.preinfusionTimeout = v; }},
    {"set", "GS", "Learning gain, scale", "1 byte, tenths", number(standard.scaleStopGain), [](Settings &x, int16_t v) { x.scaleStopGain = v; }},
    {"set", "GF", "Learning gain, flow sensors", "1 byte, tenths", number(standard.flowStopGain), [](Settings &x, int16_t v) { x.flowStopGain = v; }},
    {"set", "Scr", "Screen off in standby", "1 byte, min", number(standard.screenOffMinutes), [](Settings &x, int16_t v) { x.screenOffMinutes = v; }},
  };
  std::vector<Bytes> found;
  for (auto &f : fields) found.push_back(ofField(f.set, true));
  const Bytes checksum = common(found[0], found[1]);
  for (size_t i = 0; i < found.size(); i++) {
    const Bytes own = minus(found[i], checksum);
    add(own, fields[i].family, fields[i].code, fields[i].text, fields[i].format, fields[i].standard);
    left = minus(left, own);
  }
  add(checksum, "sys", "Σ", "Phone settings: checksum", "1 byte");
  left = minus(left, checksum);

  const Bytes boiler = ofField([](Settings &x, int16_t v) { x.boiler = v == ONE; }, true);
  add(boiler, "set", "Boil", "Boiler on or off", "1 byte, 0xB0 = off", standard.boiler ? "on" : "off");
  left = minus(left, boiler);
  add(left, "sys", "Sig", "Phone settings: signature", "1 byte");
}

static void buildLearned() {
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    const std::string n = std::to_string((int)slot);
    const uint8_t index = profileIndexOfSlot(slot);
    const bool used = profileAt(index).slot == slot;   // the store is asked by profile: a slot without one has its reserved place only
    Bytes delay, loss = area(BAR_LOSS_ADDRESS + slot, 1), drop = area(FIRST_DROP_ADDRESSES[slot], 2);
    if (slot > 0) delay = area(PROFILE_STOP_DELAY_ADDRESS + (slot - 1) * 4, 4);
    if (used) {
      const Bytes d = touched([&] { store.saveProfileStopDelay(index, pattern(0x11)); });
      CHECK(slot == 0 || d == delay);
      delay = d;
      CHECK(touched([&] { store.saveBarLoss(index, 5.0f); }) == loss);
      CHECK(touched([&] { store.saveFirstDrop(index, 5.0f, 5.0f); }) == drop);
    }
    // The last slot has no stop delay (its place holds first drops)
    if (slot < PROFILE_STOP_DELAY_SLOTS) {
      add(delay, "learn", "Stop " + n, "Stop delay of each profile (Stop 0 to Stop 7, by slot)", "float, s", number(STOP_DELAY_DEFAULT_S, 2));
    }
    add(loss, "learn", "L" + n, "Loss from 1 bar of each profile (L0 to L7, by slot)", "1 byte, 0.1 ml", number(DEFAULT_BAR_LOSS_ML, 1) + " ml");
    add(drop, "learn", "D" + n, "First drop of each profile (D0 to D7, by slot)", "delay 0.1 s, volume 0.5 ml", "not learned");
  }
  add(touched([] { store.saveScaleStopDelay(pattern(0x11)); }), "learn", "Scale", "Stop delay on the scale", "float, s", number(SCALE_STOP_DELAY_DEFAULT_S, 2));
  add(touched([] { store.savePressureZero(pattern(0x11)); }), "meas", "Zero", "Zero of the pressure transducer (c zero)", "float, ratio of the 5 V", number(PRESSURE_ZERO_RATIO, 3));
  add(touched([] { store.saveOpvPressure(pattern(0x11)); }), "meas", "OPV", "Opening pressure of the OPV (c opv save)", "float, bar", "none");
}

static void buildJournal() {
  const Bytes entries = touched([] {
    const Journal journal;
    JournalEntry entry;
    for (int i = 0; i < JOURNAL_COUNT; i++) {
      memset(&entry, 0x55, sizeof(entry));
      journal.add(entry);
    }
  });
  add(entries, "jour", "Journal", "Journal: next slot, then " + number(JOURNAL_COUNT) + " entries of " + number(sizeof(JournalEntry)) + " bytes");

  // The curves go round their area: what they touch out of it is the head of the chain
  const Bytes curves = area(CURVE_ADDRESS, CURVE_AREA_END - CURVE_ADDRESS);
  const Bytes written = touched([] {
    static uint8_t samples[CURVE_BYTES];
    memset(samples, 0x55, sizeof(samples));
    Journal journal;
    for (int i = 0; i < 40; i++) {
      journal.beginCurve((uint8_t)i, samples, CURVE_SAMPLES - i);
      journal.flushCurve();
    }
  });
  CHECK(common(written, curves).size() > curves.size() / 2);
  add(curves, "jour", "Curves", "Curves of the extractions, a chain of records");
  add(minus(written, curves), "jour", "Head", "Address of the newest curve", "uint16");
}

static void buildMap() {
  for (int &o : owner) o = -1;
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  const Settings standard = store.load();   // the defaults: those of a blank flash

  buildSettings(standard);
  buildRemote(standard);
  buildLearned();
  buildJournal();
  add(touched([] { bootLogRecord(0x11, 0x11); bootLogWrite(); }), "sys", "Restarts", "Log of the last " + number(BOOT_LOG_COUNT) + " restarts",
      "signature, causes, traces");

  // What nothing writes: before the journal, the places of values that each profile has in its record now
  for (int a = 0; a < FLASH_BYTES; ) {
    int end = a;
    while (end < FLASH_BYTES && owner[end] < 0) end++;
    if (end > a) {
      const bool old = end <= CURVE_HEAD_ADDRESS;
      add(area(a, end - a), old ? "old" : "free", old ? "old" : "", old ? "Not used any more (old settings)" : "Free");
    }
    a = end + 1;
  }
}

// ----- All saved together: each value is read back, none was changed by the ones saved after it
static void testReadBack() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Settings s = store.load();
  s.flush = 7; s.warm = 77; s.steamingTemperature = 131; s.timeSeconds = 44;
  s.tempOffset = 3; s.standbyMinutes = 41; s.steamTimeoutMinutes = 9; s.scaleStopGain = 6; s.flowStopGain = 4; s.screenOffMinutes = 12; s.boiler = 0;
  for (int i = 0; i < PROFILE_SLOTS; i++) {
    s.stored[i].temperature = 85 + i;
    s.stored[i].volume = 30 + i;
    s.stored[i].loss = 20.5f + i;
  }
  s.apply(s.stored[s.slot()]);
  store.save(s);
  store.saveRemote(s);
  for (uint8_t i = 0; i < profileCount(); i++) {
    store.saveProfileStopDelay(i, 0.5f + 0.1f * i);
    store.saveBarLoss(i, 2.0f + i);
    store.saveFirstDrop(i, 6.0f + i, 10.0f + i);
  }
  store.saveScaleStopDelay(1.25f);
  store.savePressureZero(0.11f);
  CHECK(store.saveOpvPressure(9.5f));
  bootLogRecord(1, 1);
  bootLogWrite();
  const Journal journal;
  JournalEntry entry = {};
  entry.reason = END_TARGET;   // END_NONE is an empty slot
  entry.cup = 36;
  for (int i = 0; i < JOURNAL_COUNT; i++) journal.add(entry);

  const Settings r = store.load();
  CHECK(r.flush == 7 && r.warm == 77 && r.steamingTemperature == 131 && r.timeSeconds == 44 && r.profile == s.profile);
  CHECK(r.tempOffset == 3 && r.standbyMinutes == 41 && r.steamTimeoutMinutes == 9 && r.scaleStopGain == 6 && r.flowStopGain == 4);
  CHECK(r.screenOffMinutes == 12 && r.boiler == 0);
  for (int i = 0; i < PROFILE_SLOTS; i++) {
    CHECK(r.stored[i].temperature == 85 + i && r.stored[i].volume == 30 + i && r.stored[i].loss == 20.5f + i);
  }
  for (uint8_t i = 0; i < profileCount(); i++) {
    float delay, volume;
    store.loadFirstDrop(i, delay, volume);
    CHECK(store.loadProfileStopDelay(i) == 0.5f + 0.1f * i && store.loadBarLoss(i) == 2.0f + i && delay == 6.0f + i && volume == 10.0f + i);
  }
  CHECK(store.loadScaleStopDelay() == 1.25f && store.loadPressureZero() == 0.11f && store.loadOpvPressure() == 9.5f);
  for (int i = 0; i < JOURNAL_COUNT; i++) CHECK(journal.read((uint8_t)i, entry) && entry.cup == 36);
}

// ----- The page: the template, its line "/*DATA*/" replaced by the map
static void printData() {
  printf("const BLOCK = %d, SIZE = %d;\nconst SLOTS = [", FLASH_BLOCK_BYTES, FLASH_BYTES);
  for (int slot = 0; slot < PROFILE_SLOTS; slot++) {
    const ShotProfile &profile = profileAt(profileIndexOfSlot((uint8_t)slot));
    printf("%s\"%s\"", slot ? ", " : "", profile.slot == slot ? profile.shortName : "no profile");
  }
  printf("];\n// address, size, family, code, content, format, default, slot of the profile record (-1 = none)\nconst MAP = [\n");
  for (int a = 0; a < FLASH_BYTES; a += items[owner[a]].size) {
    const Item &i = items[owner[a]];
    printf("  [%d, %d, \"%s\", \"%s\", \"%s\", \"%s\", \"%s\", %d],\n", i.address, i.size, i.family.c_str(), i.code.c_str(), i.text.c_str(),
           i.format.c_str(), i.standard.c_str(), i.record);
  }
  printf("];\n");
}

int main(int argc, char **argv) {
  CHECK(flashLength() == FLASH_BYTES);
  buildMap();
  testReadBack();
  if (fails == 0 && argc == 3 && std::string(argv[1]) == "--page") {
    std::ifstream page(argv[2]);
    std::string line;
    bool filled = false;
    while (std::getline(page, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line == "/*DATA*/") { printData(); filled = true; } else { printf("%s\n", line.c_str()); }
    }
    return filled ? 0 : 1;
  }
  printf(fails ? "%d FAIL\n" : "ALL OK\n", fails); return fails != 0;
}
