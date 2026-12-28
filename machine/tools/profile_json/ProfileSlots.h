/*
  ProfileSlots: which profile each slot of the data flash belongs to. The settings and the learned stop delay are kept under the slot of a
  profile (common/model/Settings.h), so its slot never changes as long as it is there. The slot of a removed profile is free for another
  one (decided by the owner 2026-12-28; "never again" before). Two things then fall on whoever keeps the profiles on the board:
  - the values kept under the slot are blanked BEFORE remove(), or the next profile would start from those of the removed one;
  - each line of the journal keeps the name of its profile, not only the slot, or the old coffees would take the name of the new one.
  A removed profile that comes back is a new one: it gets a free slot and its own defaults.

  Only the coffees are here: a utility ("Clean") has no slot. Slot 0 is the one of "current_auto" from the start.
  Plain data in RAM, filled with give() at the start from the profiles found on the board.
*/

#pragma once
#include <stdint.h>
#include <string.h>
#include "../../src/common/model/Settings.h"   // PROFILE_SLOTS

#define PROFILE_ID_SIZE     32      // of the "id" of a JSON, its final 0 included
#define PROFILE_AUTO_ID     "current_auto"
static const uint8_t PROFILE_NO_SLOT = 0xFF;

enum ProfileSlotAnswer : uint8_t {
  PROFILE_SLOT_OK,        // its own, or a free one
  PROFILE_SLOT_CHANGED,   // the profile has another one
  PROFILE_SLOT_TAKEN      // it belongs to another profile, or there is no such slot
};

class ProfileSlots {
public:
  ProfileSlots() {
    memset(owners_, 0, sizeof(owners_));
    strcpy(owners_[0], PROFILE_AUTO_ID);
  }

  ProfileSlotAnswer check(const char *id, uint8_t slot) const {
    const uint8_t own = slotOf(id);
    if (own != PROFILE_NO_SLOT) {
      return own == slot ? PROFILE_SLOT_OK : PROFILE_SLOT_CHANGED;
    }
    return slot < PROFILE_SLOTS && owners_[slot][0] == 0 ? PROFILE_SLOT_OK : PROFILE_SLOT_TAKEN;
  }

  // The slot belongs to this profile until remove(). false, and nothing changes, if check() refuses it or if the id is not one
  bool give(const char *id, uint8_t slot) {
    if (id[0] == 0 || strlen(id) >= PROFILE_ID_SIZE || slot >= PROFILE_SLOTS || check(id, slot) != PROFILE_SLOT_OK) {
      return false;
    }
    strcpy(owners_[slot], id);
    return true;
  }

  // The profile is no more: its slot is free (its values must be blanked before, see above). false, and nothing changes, if it has none,
  // or for "current_auto", which always stays
  bool remove(const char *id) {
    const uint8_t slot = slotOf(id);
    if (slot == PROFILE_NO_SLOT || slot == 0) {
      return false;
    }
    owners_[slot][0] = 0;
    return true;
  }

  // The slot of a profile, PROFILE_NO_SLOT if it has none
  uint8_t slotOf(const char *id) const {
    for (uint8_t slot = 0; slot < PROFILE_SLOTS && id[0] != 0; slot++) {
      if (strcmp(owners_[slot], id) == 0) {
        return slot;
      }
    }
    return PROFILE_NO_SLOT;
  }

  // The one for a new profile: the lowest that is free. PROFILE_NO_SLOT when there is none left
  uint8_t nextFree() const {
    for (uint8_t slot = 1; slot < PROFILE_SLOTS; slot++) {
      if (owners_[slot][0] == 0) {
        return slot;
      }
    }
    return PROFILE_NO_SLOT;
  }

  // The id of the profile a slot belongs to, "" if it is free
  const char *ownerOf(uint8_t slot) const { return slot < PROFILE_SLOTS ? owners_[slot] : ""; }

private:
  char owners_[PROFILE_SLOTS][PROFILE_ID_SIZE];
};
