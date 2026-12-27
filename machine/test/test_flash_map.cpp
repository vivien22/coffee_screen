// The map of the data flash, found by WRITING: every value is saved by the firmware (SettingsStore, Journal, BootLog) in a stub EEPROM
// and the bytes it touched are its place. Nothing here repeats an address of the firmware, so the map follows the code.
// It fails when two values share a byte, when a value is cut in pieces, or when what was saved is not read back once all is saved.
//
//   test_flash_map                    the checks
//   test_flash_map --page <template>  the checks, then the page docs/flash_map.html on the output (tools/mapping/flash_map.sh)
//
// A value ADDED to the storage has to be added to buildMap(): the test cannot guess it exists.
// The power cut at the end is the reason of the two zones (storage/FlashMap.h): a block lost takes only what is in it.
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

static bool hasProfile(int slot) { return profileOfSlot((uint8_t)slot).slot == slot; }

// The two records of a slot that no profile has: blanked at the start, and left so by a save, whatever the settings hold for it
static void addBlankSlot(int slot, int address, int size) {
  Settings s = plain();
  memset(EEPROM.mem, 0, sizeof(EEPROM.mem));
  store.load();
  store.save(s);
  for (int a = address; a < address + size; a++) CHECK(EEPROM.mem[a] == 0xFF);
  add(area(address, size), "free", "", "Blank: no profile has this slot", "", "", slot);
}

static void buildSettings(const Settings &standard) {
  Settings s = plain();
  Bytes left = common(touched([&] { store.save(s); }), area(SETTINGS_ADDRESS, SETTINGS_ZONE_SIZE));
  auto field = [&](const char *family, const char *code, const char *text, const char *format, const std::string &def, const Field &set) {
    const Bytes bytes = ofField(set, false);
    add(bytes, family, code, text, format, def);
    left = minus(left, bytes);
  };
  field("set", "Fl", "Duration of the flush", "1 byte, s", number(standard.flush), [](Settings &x, int16_t v) { x.flush = v; });
  field("set", "Wa", "Water of the warm up of the cup", "1 byte, ml", number(standard.warm), [](Settings &x, int16_t v) { x.warm = v; });
  field("set", "Pr", "Profile chosen (its slot)", "1 byte", number(standard.slot()), [](Settings &x, int16_t v) { x.profile = v == ONE ? 0 : 1; });
  field("set", "Stm", "Steaming temperature", "1 byte, °C", number(standard.steamingTemperature), [](Settings &x, int16_t v) { x.steamingTemperature = v; });
  field("set", "Ti", "Duration of the profile Time", "1 byte, s", number(standard.timeSeconds), [](Settings &x, int16_t v) { x.timeSeconds = v; });

  // The record of each profile, seen while another one is chosen. Its loss is with what the machine learned.
  for (int slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (!hasProfile(slot)) {
      const int address = PROFILE_VALUES_ADDRESS + slot * PROFILE_RECORD_SIZE;
      addBlankSlot(slot, address, PROFILE_RECORD_SIZE);
      left = minus(left, area(address, PROFILE_RECORD_SIZE));
      continue;
    }
    struct { const char *family, *code, *text, *format; std::function<void(ProfileValues &, int16_t)> set; } fields[] = {
      {"set", "T°", "Temperature", "1 byte, °C", [](ProfileValues &p, int16_t v) { p.temperature = v; }},
      {"set", "Vol", "Volume", "1 byte, ml", [](ProfileValues &p, int16_t v) { p.volume = v; }},
      {"set", "Pre", "Pre-infusion (ml, or Auto)", "1 byte", [](ProfileValues &p, int16_t v) { p.preinfusion = v; }},
      {"set", "Wait", "Wait", "1 byte, s", [](ProfileValues &p, int16_t v) { p.preinfusionWait = v; }},
      {"set", "Lim", "Flow limit (0 = none)", "1 byte, 0.1 ml/s", [](ProfileValues &p, int16_t v) { p.flowLimit = v; }},
      {"set", "Bar", "Pressure held (0 = none)", "1 byte, bar", [](ProfileValues &p, int16_t v) { p.pressureBar = v; }},
      {"set", "Pu", "Pump in the pre-infusion (0 = the profile's)", "1 byte, %", [](ProfileValues &p, int16_t v) { p.preinfusionPump = v; }},
      {"set", "Max", "Timeout of the pre-infusion", "1 byte, s", [](ProfileValues &p, int16_t v) { p.preinfusionTimeout = v; }},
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
      add(own, fields[i].family, fields[i].code, fields[i].text, fields[i].format, "its JSON", slot);
      left = minus(left, own);
    }
    add(checksum, "sys", "Σ", "Checksum", "1 byte", "", slot);
    left = minus(left, checksum);

    const Bytes loss = ofField([&](Settings &x, int16_t v) {
      x.profile = profileIndexOfSlot(slot == 0 ? 1 : 0);
      x.stored[slot].loss = pattern((uint8_t)v);
    }, false);
    add(loss, "learn", "Loss", "Loss, a setting the machine corrects", "float, ml", "its JSON", slot);
  }
  add(left, "sys", "Mark", "Marker of a written zone", "1 byte");   // the only byte that no field changes
}

static void buildRemote(const Settings &standard) {
  struct { const char *code, *text, *format; std::string standard; Field set; } fields[] = {
    {"Off", "Temperature offset", "1 byte, °C", number(standard.tempOffset), [](Settings &x, int16_t v) { x.tempOffset = v; }},
    {"Sby", "Standby", "1 byte, min", number(standard.standbyMinutes), [](Settings &x, int16_t v) { x.standbyMinutes = v; }},
    {"St", "Timeout of the steaming mode", "1 byte, min", number(standard.steamTimeoutMinutes), [](Settings &x, int16_t v) { x.steamTimeoutMinutes = v; }},
    {"GS", "Learning gain, scale", "1 byte, tenths", number(standard.scaleStopGain), [](Settings &x, int16_t v) { x.scaleStopGain = v; }},
    {"GF", "Learning gain, flow sensors", "1 byte, tenths", number(standard.flowStopGain), [](Settings &x, int16_t v) { x.flowStopGain = v; }},
    {"Scr", "Screen off in standby", "1 byte, min", number(standard.screenOffMinutes), [](Settings &x, int16_t v) { x.screenOffMinutes = v; }},
  };
  std::vector<Bytes> found;
  for (auto &f : fields) found.push_back(ofField(f.set, true));
  const Bytes checksum = common(found[0], found[1]);
  for (size_t i = 0; i < found.size(); i++) {
    add(minus(found[i], checksum), "set", fields[i].code, fields[i].text, fields[i].format, fields[i].standard);
  }
  add(checksum, "sys", "Σ", "Phone settings: checksum", "1 byte");
  add(ofField([](Settings &x, int16_t v) { x.boiler = v == ONE; }, true), "set", "Bo", "Boiler on or off", "1 byte, 0xB0 = off",
      standard.boiler ? "on" : "off");
  add(ofField([](Settings &x, int16_t v) { x.tankFullMm = v; }, true), "set", "Full", "Water tank: distance when full", "1 byte, mm", number(standard.tankFullMm));
  add(ofField([](Settings &x, int16_t v) { x.waterLook = v; }, true), "set", "Look", "Water tank: look of the drop (0 = filling, 1 = number)", "1 byte", number(standard.waterLook));
  add(ofField([](Settings &x, int16_t v) { x.tankEmptyMm = v; }, true), "set", "Empty", "Water tank: distance when empty", "2 bytes, mm", number(standard.tankEmptyMm));
}

static void buildLearned() {
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    if (!hasProfile(slot)) {
      addBlankSlot(slot, learnedAddress(slot, LEARNED_STOP_DELAY), LEARNED_RECORD_SIZE);
      continue;
    }
    const uint8_t index = profileIndexOfSlot(slot);
    const Bytes delay = area(learnedAddress(slot, LEARNED_STOP_DELAY), 4), loss = area(learnedAddress(slot, LEARNED_BAR_LOSS), 1);
    const Bytes drop = area(learnedAddress(slot, LEARNED_DROP_DELAY), 2);
    CHECK(touched([&] { store.saveProfileStopDelay(index, pattern(0x11)); }) == delay);
    CHECK(touched([&] { store.saveBarLoss(index, 5.0f); }) == loss);
    CHECK(touched([&] { store.saveFirstDrop(index, 5.0f, 5.0f); }) == drop);
    add(delay, "learn", "Stop", "Stop delay of the flow sensors", "float, s", number(STOP_DELAY_DEFAULT_S, 2), slot);
    add(loss, "learn", "L1", "Loss counted from 1 bar", "1 byte, 0.1 ml", number(DEFAULT_BAR_LOSS_ML, 1) + " ml", slot);
    add(drop, "learn", "Drop", "First drop: its delay, its typical water", "0.1 s, then 0.5 ml", "not learned", slot);
    add(area(learnedAddress(slot, LEARNED_DROP_VOLUME) + 1, LEARNED_RECORD_SIZE - LEARNED_DROP_VOLUME - 1), "free", "", "Free", "", "", slot);
  }
  add(touched([] { store.saveScaleStopDelay(pattern(0x11)); }), "learn", "Scale", "Stop delay on the scale", "float, s", number(SCALE_STOP_DELAY_DEFAULT_S, 2));
  add(touched([] { store.savePressureZero(pattern(0x11)); }), "meas", "Zero", "Zero of the pressure transducer (c zero)", "float, ratio of the 5 V", number(PRESSURE_ZERO_RATIO, 3));
  add(touched([] { store.saveOpvPressure(pattern(0x11)); }), "meas", "OPV", "Opening pressure of the OPV (c opv save)", "float, bar", "none");

  // The signature of the zone: what a blank flash gets at its first load(), apart from the losses
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  store.load();
  Bytes signature;
  for (int a = LEARNED_ADDRESS; a < LEARNED_ADDRESS + LEARNED_ZONE_SIZE; a++) {
    if (EEPROM.mem[a] != 0xFF && owner[a] < 0) signature.insert(a);
  }
  add(signature, "sys", "Sign", "Signature of the zone of the learned values", "4 bytes");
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

  // What nothing writes: free
  for (int a = 0; a < FLASH_BYTES; ) {
    int end = a;
    while (end < FLASH_BYTES && owner[end] < 0) end++;
    if (end > a) {
      add(area(a, end - a), "free", "", "Free");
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
  s.tankFullMm = 63; s.tankEmptyMm = 311; s.waterLook = WATER_LOOK_NUMBER;
  for (int i = 0; i < PROFILE_SLOTS; i++) {
    s.stored[i].temperature = 85 + i;
    s.stored[i].volume = 30 + i;
    s.stored[i].pressureBar = profileDefaults(i).pressureBar ? 4 : 0;
    s.stored[i].loss = 20.5f + i;
  }
  s.apply(s.stored[s.slot()]);
  store.save(s);
  store.saveRemote(s);
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (profileAt(i).utility) continue;   // it keeps nothing, so it has no slot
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
  entry.cupTenths = 364;
  for (int i = 0; i < JOURNAL_COUNT; i++) journal.add(entry);

  const Settings r = store.load();
  CHECK(r.flush == 7 && r.warm == 77 && r.steamingTemperature == 131 && r.timeSeconds == 44 && r.profile == s.profile);
  CHECK(r.tempOffset == 3 && r.standbyMinutes == 41 && r.steamTimeoutMinutes == 9 && r.scaleStopGain == 6 && r.flowStopGain == 4);
  CHECK(r.screenOffMinutes == 12 && r.boiler == 0);
  CHECK(r.tankFullMm == 63 && r.tankEmptyMm == 311 && r.waterLook == WATER_LOOK_NUMBER);
  for (int i = 0; i < PROFILE_SLOTS; i++) {
    if (!hasProfile(i)) {   // nothing is kept for it
      CHECK(r.stored[i].temperature == profileDefaults(i).temperature && r.stored[i].loss == profileDefaults(i).loss);
      continue;
    }
    CHECK(r.stored[i].temperature == 85 + i && r.stored[i].volume == 30 + i && r.stored[i].loss == 20.5f + i);
    CHECK(r.stored[i].pressureBar == (i == 6 ? 4 : 0));   // only "Flat" holds one
  }
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (profileAt(i).utility) continue;   // it keeps nothing, so it has no slot
    float delay, volume;
    store.loadFirstDrop(i, delay, volume);
    CHECK(store.loadProfileStopDelay(i) == 0.5f + 0.1f * i && store.loadBarLoss(i) == 2.0f + i && delay == 6.0f + i && volume == 10.0f + i);
  }
  CHECK(store.loadScaleStopDelay() == 1.25f && store.loadPressureZero() == 0.11f && store.loadOpvPressure() == 9.5f);
  for (int i = 0; i < JOURNAL_COUNT; i++) CHECK(journal.read((uint8_t)i, entry) && entry.cupTenths == 364);
}

// ----- The temperature of the coffee saved out of its limits (before they were narrowed): the default. The steaming one has its own.
static void testTemperatureLimits() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  for (int saved : {BREWING_TEMPERATURE_MIN - 1, BREWING_TEMPERATURE_MIN, BREWING_TEMPERATURE_MAX, BREWING_TEMPERATURE_MAX + 1}) {
    Settings s = store.load();
    s.temperature = saved;
    s.steamingTemperature = 142;
    store.save(s);
    const Settings r = store.load();
    const bool inside = saved >= BREWING_TEMPERATURE_MIN && saved <= BREWING_TEMPERATURE_MAX;
    CHECK(r.temperature == (inside ? saved : profileDefaults(r.slot()).temperature) && r.steamingTemperature == 142);
  }
}

// ----- The zone of a firmware from before the settings of the tank: their place is blank. They take their defaults, every other setting
// stays, and nothing is written by the first load().
static void testBeforeTheTank() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Settings s = store.load();
  s.flush = 7; s.tempOffset = 3; s.temperature = 88;
  store.save(s);
  store.saveRemote(s);
  memset(EEPROM.mem + WATER_SETTINGS_ADDRESS, 0xFF, SETTINGS_ADDRESS + SETTINGS_ZONE_SIZE - WATER_SETTINGS_ADDRESS);
  const int ops = EEPROM.blockOps;
  Settings r = store.load();
  CHECK(r.flush == 7 && r.tempOffset == 3 && r.temperature == 88 && EEPROM.blockOps == ops);
  CHECK(r.tankFullMm == WATER_LEVEL_FULL_MM && r.tankEmptyMm == WATER_LEVEL_EMPTY_MM && r.waterLook == WATER_LOOK_FILL);

  // One is set: one operation, and the save of the other settings keeps it
  r.tankEmptyMm = 300;
  store.saveRemote(r);
  CHECK(EEPROM.blockOps == ops + 1);
  r.flush = 8;
  store.save(r);
  CHECK(store.load().tankEmptyMm == 300 && store.load().flush == 8 && store.load().tempOffset == 3);
}

// ----- A block lost (a power cut while it is erased): the other zones keep their values
static void saveEverything() {
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Settings s = store.load();
  s.flush = 7; s.tempOffset = 3; s.temperature = 88; s.loss = 33.5f;
  store.save(s);
  store.saveRemote(s);
  store.saveProfileStopDelay((uint8_t)s.profile, 0.75f);
  store.saveBarLoss((uint8_t)s.profile, 2.5f);
  store.savePressureZero(0.11f);
  bootLogRecord(1, 1);
  bootLogWrite();
  const Journal journal;
  JournalEntry entry = {};
  entry.reason = END_TARGET;
  journal.add(entry);
}

static void testBlockLost() {
  const Journal journal;
  JournalEntry entry;

  // The block of the journal: the settings and what was learned stay
  saveEverything();
  memset(EEPROM.mem, 0xFF, FLASH_BLOCK_BYTES);
  Settings r = store.load();
  CHECK(r.flush == 7 && r.tempOffset == 3 && r.temperature == 88 && r.loss == 33.5f && store.loadPressureZero() == 0.11f);
  CHECK(store.loadProfileStopDelay((uint8_t)r.profile) == 0.75f && store.loadBarLoss((uint8_t)r.profile) == 2.5f && !journal.read(0, entry));

  // The block of what was learned: the settings and the journal stay, the loss and the delays take their defaults
  saveEverything();
  memset(EEPROM.mem + LEARNED_ADDRESS / FLASH_BLOCK_BYTES * FLASH_BLOCK_BYTES, 0xFF, FLASH_BLOCK_BYTES);
  r = store.load();
  CHECK(r.flush == 7 && r.tempOffset == 3 && r.temperature == 88 && store.loadPressureZero() == 0.11f && journal.read(0, entry));
  CHECK(r.loss == profileDefaults(r.slot()).loss && store.loadProfileStopDelay((uint8_t)r.profile) == STOP_DELAY_DEFAULT_S);

  // The block of the settings: what was learned stays, the loss of the profile too
  saveEverything();
  memset(EEPROM.mem + SETTINGS_ADDRESS / FLASH_BLOCK_BYTES * FLASH_BLOCK_BYTES, 0xFF, FLASH_BLOCK_BYTES);
  r = store.load();
  CHECK(r.flush == DEFAULT_FLUSH_SECONDS && r.tempOffset == TEMPERATURE_OFFSET && store.loadPressureZero() == PRESSURE_ZERO_RATIO);
  CHECK(r.loss == 33.5f && store.loadProfileStopDelay((uint8_t)r.profile) == 0.75f && store.loadBarLoss((uint8_t)r.profile) == 2.5f && journal.read(0, entry));
}

// ----- What an extraction writes (its line, what it taught, the loss corrected) never touches the block of the settings
static void testWritesOfAnExtraction() {
  saveEverything();
  static uint8_t before[FLASH_BLOCK_BYTES];
  const int block = SETTINGS_ADDRESS / FLASH_BLOCK_BYTES * FLASH_BLOCK_BYTES;
  memcpy(before, EEPROM.mem + block, sizeof(before));
  Settings s = store.load();
  const int ops = EEPROM.blockOps;

  LearnedUpdate update = {};
  update.stopDelay = update.barLoss = update.firstDrop = update.scaleStopDelay = true;
  update.stopDelaySeconds = 0.5f; update.barLossMl = 3.0f; update.dropDelaySeconds = 6.0f; update.dropTypicalMl = 9.0f; update.scaleStopDelaySeconds = 1.5f;
  store.saveLearned((uint8_t)s.profile, update);
  CHECK(EEPROM.blockOps == ops + 1);   // the four of them: ONE block operation
  s.loss = 40.25f;
  store.save(s);
  CHECK(EEPROM.blockOps == ops + 2 && store.load().loss == 40.25f);
  CHECK(memcmp(before, EEPROM.mem + block, sizeof(before)) == 0);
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
  testTemperatureLimits();
  testBeforeTheTank();
  testBlockLost();
  testWritesOfAnExtraction();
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
