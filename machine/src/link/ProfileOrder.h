/*
  ProfileOrder: a profile checked by ProfileFiles (storage/ProfileFilesXiao.h) goes to its file, then to the main loop, from the task of the web server.

  Each piece of the file waits for the FlashGate, and the main loop takes the profile only when nothing uses them (app/CoffeeMachine.cpp, changeProfile()).
  After PROFILE_ORDER_MS without that, it is given up: the file apart is of no use to anyone, the machine never hears of it. The loop is never waited for
  by anything but this task, except once it has begun: that is one short step.
  No Arduino here: test/test_xiao_profiles.cpp.
*/

#pragma once
#include <stdint.h>
#include "../core/storage/ProfileFilesXiao.h"
#include "FlashGate.h"

enum ProfileOrderEnd : uint8_t { PROFILE_IN_PLACE, PROFILE_MACHINE_IN_USE, PROFILE_NOT_WRITTEN };

static const uint32_t PROFILE_ORDER_MS = 5000;   // longer than PROFILE_CHANGE_IDLE_MS (Tuning.h), which counts from the last gesture

// After files.check() or files.checkRemoval(). rest(): some ms, for the other tasks
inline ProfileOrderEnd carryProfileOrder(ProfileFiles &files, const FlashGate &gate, uint32_t (*now)(), void (*rest)()) {
  const uint32_t start = now();
  for (ProfileFiles::Piece piece = ProfileFiles::PIECE_MORE; piece != ProfileFiles::PIECE_DONE;) {
    while (!gate.open()) {
      if (now() - start >= PROFILE_ORDER_MS) {
        return PROFILE_MACHINE_IN_USE;
      }
      rest();
    }
    piece = files.writePiece();
    if (piece == ProfileFiles::PIECE_FAILED) {
      return PROFILE_NOT_WRITTEN;
    }
  }

  files.post();
  while (!files.over()) {
    if (now() - start >= PROFILE_ORDER_MS && files.cancel()) {
      return PROFILE_MACHINE_IN_USE;
    }
    rest();
  }
  return files.failure() == nullptr ? PROFILE_IN_PLACE : PROFILE_NOT_WRITTEN;
}
