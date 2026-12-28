/*
  ProfileSlots: which profile each slot of the data flash belongs to, for ever. The settings, the learned stop delay and the journal are
  kept under the slot of a profile (common/model/Settings.h), so a slot never changes and is never given to another profile, not even
  once its own is removed (decided by the owner 2026-12-24). A removed profile that comes back finds its slot again.

  Only the coffees are here: a utility ("Clean") has no slot. Slot 0 is the one of "current_auto" from the start.
  Plain data in RAM: whoever keeps the profiles on the board saves the owners too, those of the removed profiles included, and gives them back
  with give() at the start.
*/

#pragma once
#include <stdint.h>
#include <string.h>
#include "../../src/common/model/Settings.h"   // PROFILE_SLOTS

#define PROFILE_ID_SIZE     32      // of the "id" of a JSON, its final 0 included
#define PROFILE_AUTO_ID     "current_auto"
static const uint8_t PROFILE_NO_SLOT = 0xFF;

enum ProfileSlotAnswer : uint8_t {
  PROFILE_SLOT_OK,        // its own, or one that nobody ever had
  PROFILE_SLOT_CHANGED,   // the profile has another one
  PROFILE_SLOT_TAKEN      // it belongs to another profile, there or removed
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

  // The slot belongs to this profile from now on. false, and nothing changes, if check() refuses it or if the id is not one
  bool give(const char *id, uint8_t slot) {
    if (id[0] == 0 || strlen(id) >= PROFILE_ID_SIZE || slot >= PROFILE_SLOTS || check(id, slot) != PROFILE_SLOT_OK) {
      return false;
    }
    strcpy(owners_[slot], id);
    return true;
  }

  // The slot of a profile, PROFILE_NO_SLOT if it never had one
  uint8_t slotOf(const char *id) const {
    for (uint8_t slot = 0; slot < PROFILE_SLOTS && id[0] != 0; slot++) {
      if (strcmp(owners_[slot], id) == 0) {
        return slot;
      }
    }
    return PROFILE_NO_SLOT;
  }

  // The next one for a new profile: after the highest ever given, as the page does (nextSlot() of journal_viewer.html). Never a hole: it may be
  // the slot of a profile removed before the owners were kept. PROFILE_NO_SLOT when there is none left
  uint8_t nextFree() const {
    uint8_t next = PROFILE_SLOTS;
    while (owners_[next - 1][0] == 0) {   // (slot 0 always has its owner)
      next--;
    }
    return next < PROFILE_SLOTS ? next : PROFILE_NO_SLOT;
  }

  // The id of the profile a slot belongs to, "" if nobody ever had it: what is to be saved
  const char *ownerOf(uint8_t slot) const { return slot < PROFILE_SLOTS ? owners_[slot] : ""; }

private:
  char owners_[PROFILE_SLOTS][PROFILE_ID_SIZE];
};
