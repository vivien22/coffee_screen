/*
  ProfileReader: the text of a JSON file (one of docs/profiles, or of a GaggiMate) -> the ShotProfile the machine runs, or a refusal that
  says which phase, which field and why. For the ESP32, where the profiles are files read at run time: the firmware is then the authority
  (docs/ARCHITECTURE.md section 7). It has the rules, the limits, the defaults and the conversions of tools/profile_to_header.py, whose
  header describes the format; test/test_profile_json.cpp compares the two.

  Not used by the Nano R4, and out of its build: tools/ is left out by build_src_filter, and by custom_version_paths too, so that a change here
  does not make the R4 look out of date. At the port the .h and .cpp of this folder go to src/common/model/ (they include model/ and
  the standard library only, which is what tools/check_layers.sh allows there). No file, no network, no task here.

  Stricter than the converter on purpose, because the text may come from the network: the size of the text, of the label and of the names, the
  depth of the JSON, a number that a float cannot hold, a control character in a name, NaN and Infinity (not JSON, Python takes them).
*/

#pragma once
#include <stddef.h>
#include <stdint.h>
#include "../../src/common/model/ShotProfile.h"
#include "ProfileSlots.h"

#define PROFILE_TEXT_MAX         16384   // bytes of a JSON file; the longest of docs/profiles has 4132, notes included
#define PROFILE_LABEL_SIZE       64      // the final 0 included, as for the others
#define PROFILE_SHORT_NAME_SIZE  12      // the 11 characters the profile screen shows
#define PROFILE_PHASE_NAME_SIZE  48

// A ShotProfile with the memory of its own names, which it only points to. A copy points to its own ones.
// The copy of the ShotProfile that ExtractionController makes still points here: do not write this object during an extraction.
class OwnedProfile {
public:
  OwnedProfile() { clear(); }
  OwnedProfile(const OwnedProfile &other) { *this = other; }
  OwnedProfile &operator=(const OwnedProfile &other);

  // Empty (no phase) until readProfile() has filled it
  const ShotProfile &profile() const { return profile_; }

private:
  friend struct ProfileReader;
  void clear();
  void pointToNames();

  ShotProfile profile_;
  char id_[PROFILE_ID_SIZE];
  char label_[PROFILE_LABEL_SIZE];
  char shortName_[PROFILE_SHORT_NAME_SIZE];
  char phaseNames_[PROFILE_MAX_PHASES][PROFILE_PHASE_NAME_SIZE];
};

struct ProfileRefusal {
  int8_t phase;     // from 0, as in the JSON; -1 = not in a phase
  char field[40];   // the path of the field, the one the profile editor of the page uses: "phases.2.pump.pressure", "slot"; "" = the whole text
  char why[160];    // plain ASCII, never a piece of the file
};

// fileName: gives the id of a profile without one, with or without its ".json".
// slots: the owners of the slots. The slot of the file must follow their rule; a file without one (a GaggiMate file) gets the slot the
//   profile has (its file is replaced), else the lowest free one. The caller gives it (ProfileSlots::give()) once the file is kept.
//   0 = nothing known: a slot is needed, as for the converter.
// true: `into` is the profile. false: `why` is filled and `into` is empty.
bool readProfile(const char *text, size_t length, const char *fileName, const ProfileSlots *slots, OwnedProfile &into, ProfileRefusal &why);
