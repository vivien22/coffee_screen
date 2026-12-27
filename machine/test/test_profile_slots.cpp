// What the data flash holds about a profile (the choice of the user, its learned stop delay, the journal) goes by its SLOT, never by its
// place in the menu: the menu can be reordered (the order of the files given to tools/profile_to_header.py) without losing anything.
// Written without any assumption on that order: it holds for every Profiles.h.

#include <cstdio>
#include <cmath>
#include <string.h>
#include "EEPROM.h"
#include "src/common/config/Config.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/storage/SettingsStore.h"
#include "TestSupport.h"

// The place in the menu of the profile with this id
static uint8_t indexOf(const char *id) {
  for (uint8_t i = 0; i < profileCount(); i++) {
    if (strcmp(profileAt(i).id, id) == 0) {
      return i;
    }
  }
  CHECK(false);
  return 0;
}

// Values left in the slot 4 (its settings, what was learned, or both): blanked at the start, with nothing else changed, and once only
static void checkFreedSlot(bool settingsLeft, bool learnedLeft) {
  const int record = PROFILE_VALUES_ADDRESS + 4 * PROFILE_RECORD_SIZE, learned = learnedAddress(4, LEARNED_STOP_DELAY);
  SettingsStore store;
  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  Settings settings = store.load();
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {   // values of its own in each slot
    settings.stored[slot].volume = (int16_t)(20 + slot);
    settings.stored[slot].loss = 5.0f + slot;
  }
  settings.apply(settings.stored[settings.slot()]);
  store.save(settings);
  for (uint8_t i = 0; i < profileCount(); i++) {
    store.saveProfileStopDelay(i, 0.25f + 0.1f * i);
    store.saveFirstDrop(i, 6.0f + i, 3.0f);
  }
  uint8_t wanted[sizeof(EEPROM.mem)];
  memcpy(wanted, EEPROM.mem, sizeof(wanted));
  for (int i = 0; i < PROFILE_RECORD_SIZE; i++) {
    CHECK(wanted[record + i] == 0xFF);   // a save puts nothing there
  }
  for (int i = 0; i < LEARNED_RECORD_SIZE; i++) {
    CHECK(wanted[learned + i] == 0xFF);
  }

  if (settingsLeft) {   // a valid record: that of "Flat", which holds a pressure
    memcpy(EEPROM.mem + record, EEPROM.mem + PROFILE_VALUES_ADDRESS + 6 * PROFILE_RECORD_SIZE, PROFILE_RECORD_SIZE);
  }
  if (learnedLeft) {
    memcpy(EEPROM.mem + learned, EEPROM.mem + learnedAddress(6, LEARNED_STOP_DELAY), LEARNED_RECORD_SIZE);
  }
  int before = EEPROM.blockOps;
  store.load();
  CHECK(memcmp(EEPROM.mem, wanted, sizeof(wanted)) == 0);
  CHECK(EEPROM.blockOps - before == (settingsLeft ? 1 : 0) + (learnedLeft ? 1 : 0));   // one operation per block

  before = EEPROM.blockOps;
  const Settings again = store.load();
  store.save(again);
  CHECK(EEPROM.blockOps == before);
  CHECK(memcmp(EEPROM.mem, wanted, sizeof(wanted)) == 0);
}

int main() {
  // The slots of the profiles: fixed for ever (the data of the machine are under them). A new profile takes a free number.
  static const struct { const char *id; uint8_t slot; } SLOTS[] = {
    { "current_auto", 0 }, { "adaptive", 1 }, { "manual", 2 }, { "time", 3 }, { "bloom", 5 },
    { "flat", 6 } };
  for (const auto &expected : SLOTS) {
    const uint8_t index = indexOf(expected.id);
    CHECK(profileAt(index).slot == expected.slot);
    CHECK(profileIndexOfSlot(expected.slot) == index);
  }
  CHECK(profileIndexOfSlot(7) == indexOf("current_auto") && profileIndexOfSlot(255) == indexOf("current_auto"));

  memset(EEPROM.mem, 0xFF, sizeof(EEPROM.mem));
  SettingsStore store;
  Settings settings = store.load();   // a blank flash: the AUTO profile, wherever it is in the menu
  CHECK(settings.profile == indexOf("current_auto") && EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] == 0);

  // The choice: the settings of the machine hold the slot
  settings.profile = indexOf("flat");
  store.save(settings);
  CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] == 6);
  CHECK(store.load().profile == indexOf("flat"));
  EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] = 1;   // what a firmware before the slots wrote for "Adaptive" (its index then, which is its slot)
  CHECK(store.load().profile == indexOf("adaptive"));

  // The choice is a profile that is gone ("Const Flow", slot 4, removed on 2026-12-27): the AUTO one with its own values, and the choice written next is its slot
  store.save(settings);
  EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] = 4;
  const Settings gone = store.load();
  CHECK(gone.profile == indexOf("current_auto") && gone.slot() == 0 && gone.volume == profileVolumeMl());
  store.save(gone);
  CHECK(EEPROM.mem[MACHINE_SETTINGS_ADDRESS + MACHINE_PROFILE] == 0);

  // The stop delays: one place per slot (the record of what was learned for the profile), the AUTO one as the others
  store.saveProfileStopDelay(indexOf("flat"), 0.75f);
  store.saveProfileStopDelay(indexOf("adaptive"), 0.5f);
  store.saveProfileStopDelay(indexOf("current_auto"), 0.25f);
  float stored;
  EEPROM.get(learnedAddress(6, LEARNED_STOP_DELAY), stored);
  CHECK(stored == 0.75f);
  EEPROM.get(learnedAddress(1, LEARNED_STOP_DELAY), stored);
  CHECK(stored == 0.5f);
  CHECK(store.loadStopDelay() == 0.25f);
  CHECK(store.loadProfileStopDelay(indexOf("flat")) == 0.75f);
  CHECK(store.loadProfileStopDelay(indexOf("adaptive")) == 0.5f);
  CHECK(store.loadProfileStopDelay(indexOf("current_auto")) == 0.25f);

  // The loss counted from 1 bar: blank = the default, then one value per profile
  CHECK(store.loadBarLoss(indexOf("adaptive")) == DEFAULT_BAR_LOSS_ML);
  store.saveBarLoss(indexOf("adaptive"), 5.2f);
  store.saveBarLoss(indexOf("current_auto"), 99.0f);   // bounded
  CHECK(std::fabs(store.loadBarLoss(indexOf("adaptive")) - 5.2f) < 0.01f);
  CHECK(store.loadBarLoss(indexOf("current_auto")) == BAR_LOSS_MAX_ML);
  CHECK(store.loadBarLoss(indexOf("flat")) == DEFAULT_BAR_LOSS_ML);
  CHECK(store.loadProfileStopDelay(indexOf("adaptive")) == 0.5f);

  checkFreedSlot(true, true);
  checkFreedSlot(true, false);
  checkFreedSlot(false, true);
  checkFreedSlot(false, false);

  if (fails == 0) {
    printf("test_profile_slots: ALL OK\n");
  }
  return fails;
}
