// ProfileFilesXiao.cpp: see ProfileFilesXiao.h

#include "ProfileFilesXiao.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../common/config/Config.h"
#include "../../common/model/Settings.h"
#include "../../hw/platform/xiao_s3/FlashMedium.h"
#include "Flash.h"
#include "SettingsStore.h"

static const char *const TEMP_FILE = "/profile.tmp";
static const char REMOVED[] = "removed\n";
static const size_t REMOVED_LENGTH = sizeof(REMOVED) - 1;
static const char *const OWNERS = "profiles";   // in NVS
static const char *const NAMES = "names";
static_assert(PROFILE_PLACES > PROFILE_SLOTS, "a place at least for the utilities");

ProfileFiles &profileFiles() {
  static ProfileFiles files;
  return files;
}

struct FileName {
  char text[24];
  explicit FileName(uint8_t place) { snprintf(text, sizeof(text), "/profile_%u.json", (unsigned)place); }
};

static bool refuse(ProfileRefusal &why, const char *field, const char *text) {
  why.phase = -1;
  snprintf(why.field, sizeof(why.field), "%s", field);
  snprintf(why.why, sizeof(why.why), "%s", text);
  return false;
}

// ------------------------------------------------------------
// What this machine asks of a profile over the reader, whose rules are those of the converter of the Nano R4: there the profiles were chosen by hand,
// here one of them comes from the network. The defaults of the settings are read from the phases, and must fit in them.
static bool onThisBoard(const ShotProfile &profile, ProfileRefusal &why) {
  if (profile.utility) {
    return true;
  }
  const bool manual = strcmp(profile.id, "manual") == 0;
  if (manual || strcmp(profile.id, "time") == 0) {   // the machine runs these two its own way: until a push, and for the time of the settings
    const ProfilePhase &phase = profile.phases[0];
    if (profile.menu || profile.phaseCount != 1 || phase.targetCount != 0 || !phase.pumpRuns()) {
      return refuse(why, "phases", "this profile has one phase, whose pump runs, without a condition nor the settings of the menu");
    }
    const bool good = manual ? phase.durationSeconds == 0 : phase.durationSeconds >= TIME_MIN_SECONDS && phase.durationSeconds <= TIME_MAX_SECONDS;
    return good || refuse(why, "phases.0.duration", manual ? "\"manual\" runs until a push: 0 is needed" : "\"time\" needs from 1 to 120 s");
  }

  bool volume = false;
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    const ProfileTarget *target = profile.phases[i].find(PROFILE_TARGET_VOLUMETRIC);
    volume = volume || target != nullptr;
    if (target != nullptr && (target->value < 1.0f || target->value > VOLUME_MAX)) {
      return refuse(why, "phases", "the volume in the cup is a setting of the machine: from 1 to 99");
    }
  }
  if (!volume && strcmp(profile.id, PROFILE_AUTO_ID) == 0) {
    return refuse(why, "phases", PROFILE_AUTO_ID " needs a volume in the cup: it is the default of the other profiles");
  }
  if (!profile.menu) {
    return true;
  }
  const ProfileJsonValues values = profileJsonValues(profile);
  if (values.preinfusion > PREINFUSION_AUTO || values.wait > PREINFUSION_WAIT_MAX_SECONDS || values.timeout < PREINFUSION_TIMEOUT_MIN_SECONDS ||
      values.timeout > PREINFUSION_TIMEOUT_MAX_SECONDS) {
    return refuse(why, "menu", "with the settings of the menu: the pre-infusion has 100 ml at most in 5 to 120 s, the wait 30 s at most");
  }
  const float bar = profile.heldPressureBar();
  if (bar > 0.0f && (bar < PRESSURE_TARGET_MIN_BAR || bar > PRESSURE_TARGET_MAX_BAR)) {
    return refuse(why, "menu", "with the settings of the menu: the pressure held is from 1 to 9 bar");
  }
  return true;
}

static void copyName(char *to, size_t size, const char *from) { snprintf(to, size, "%s", from); }

// ------------------------------------------------------------
// The start

void ProfileFiles::begin() {
  flashRead(0);   // makes the flash ready, if nothing has read it yet (FlashXiao.cpp)

  const size_t size = flashMedium().readValue(OWNERS, &owners_, sizeof(owners_));
  recorded_ = size == sizeof(owners_);
  if (!recorded_) {
    owners_ = Owners();
  }
  for (Owner &owner : owners_.of) {   // whatever it holds, a text ends
    owner.id[sizeof(owner.id) - 1] = '\0';
    owner.name[sizeof(owner.name) - 1] = '\0';
  }
  if (flashMedium().readValue(NAMES, &names_, sizeof(names_)) != sizeof(names_)) {
    names_ = KeptNames();
  }
  for (KeptName &line : names_.line) {
    line.name[sizeof(line.name) - 1] = '\0';
  }
  journalUseNames(this);

  char *text = static_cast<char *>(malloc(PROFILE_TEXT_MAX));
  load(text);
  free(text);
}

void ProfileFiles::load(char *text) {
  bool removed[PROFILE_PLACES] = {}, refused[PROFILE_PLACES] = {};
  for (uint8_t place = 0; place < PROFILE_PLACES; place++) {
    places_[place] = Place();
    if (text == nullptr) {
      copyName(places_[place].why, sizeof(places_[place].why), "no memory to read the files");
    } else {
      loadFile(place, text, removed[place]);
    }
    refused[place] = places_[place].why[0] != '\0';
  }
  takeBuiltIns(removed, refused);
  useList();
  settle(refused);
}

void ProfileFiles::loadFile(uint8_t index, char *text, bool &removed) {
  Place &place = places_[index];
  const size_t length = flashMedium().readFile(FileName(index).text, text, PROFILE_TEXT_MAX);
  if (length == 0) {
    return;
  }
  if (length == REMOVED_LENGTH && memcmp(text, REMOVED, REMOVED_LENGTH) == 0 && index != 0) {
    removed = true;
    return;
  }

  // Every other slot is taken: the profile without a slot gets the one of its place, and one that says another is refused
  ProfileSlots slots;
  for (uint8_t slot = 1; slot < PROFILE_SLOTS; slot++) {
    char id[4] = {'#', (char)('0' + slot), '\0'};   // (no id has a '#')
    if (slot != index) {
      slots.give(id, slot);
    }
  }
  ProfileRefusal why;
  bool good = length <= PROFILE_TEXT_MAX ? readProfile(text, length, "", &slots, files_[index], why) : refuse(why, "", "the file is too long");
  const ShotProfile &profile = files_[index].profile();
  if (good && (profile.utility ? index < PROFILE_SLOTS : index != profile.slot)) {
    good = refuse(why, "slot", "it is not the one of this place");
  }
  if (good && idElsewhere(profile.id, index)) {
    good = refuse(why, "id", "another place has this profile");
  }
  good = good && onThisBoard(profile, why);
  if (good) {
    place.profile = &profile;
    place.origin = FROM_FILE;
  } else {
    snprintf(place.why, sizeof(place.why), "%s%s%s", why.field, why.field[0] ? ": " : "", why.why);
  }
}

// The profiles of the firmware, where no file says otherwise
void ProfileFiles::takeBuiltIns(const bool *removed, const bool *refused) {
  uint8_t count;
  const ShotProfile *const *builtIns = builtInProfiles(count);
  uint8_t utilityPlace = PROFILE_SLOTS;
  for (uint8_t i = 0; i < count; i++) {
    const ShotProfile &profile = *builtIns[i];
    const uint8_t index = profile.utility ? utilityPlace++ : profile.slot;
    if (index >= PROFILE_PLACES || removed[index] || places_[index].profile != nullptr || idElsewhere(profile.id, index)) {
      continue;
    }
    // Behind a file that is refused: only if the place was not the one of another profile
    const char *owner = owners_.of[index].id;
    if (refused[index] && owner[0] != '\0' && strcmp(owner, profile.id) != 0) {
      continue;
    }
    places_[index].profile = &profile;
    places_[index].origin = BUILT_IN;
  }
}

bool ProfileFiles::idElsewhere(const char *id, uint8_t place) const {
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    if (i != place && places_[i].profile != nullptr && strcmp(places_[i].profile->id, id) == 0) {
      return true;
    }
  }
  return false;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 'a' - 'A') : c; }

// The order of the menu, as profile_to_header.py: the coffees by their short names, whatever the case, then the utilities
static bool isBefore(const ShotProfile &a, const ShotProfile &b) {
  if (a.utility != b.utility) {
    return b.utility != 0;
  }
  const char *x = a.shortName, *y = b.shortName;
  while (*x && lower(*x) == lower(*y)) {
    x++;
    y++;
  }
  return lower(*x) < lower(*y);
}

void ProfileFiles::useList() {
  count_ = 0;
  for (const Place &place : places_) {
    if (place.profile == nullptr) {
      continue;
    }
    uint8_t at = count_++;
    for (; at > 0 && isBefore(*place.profile, *list_[at - 1]); at--) {
      list_[at] = list_[at - 1];
    }
    list_[at] = place.profile;
  }
  profileUseList(list_, count_);   // (never refused: "current_auto" is in place 0, from a file or from the firmware)
}

// The record follows what was found: a firmware with other profiles, a file system that was lost, a change cut before its end
void ProfileFiles::settle(const bool *refused) {
  bool changed = !recorded_;
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    const ShotProfile *profile = places_[i].profile;
    if (profile == nullptr && refused[i]) {
      continue;   // still the place of the one whose file cannot be read
    }
    Owner now = {};
    if (profile != nullptr) {
      copyName(now.id, sizeof(now.id), profile->id);
      copyName(now.name, sizeof(now.name), profile->shortName);
    }
    Owner &owner = owners_.of[i];
    if (memcmp(owner.id, now.id, sizeof(now.id)) == 0 && memcmp(owner.name, now.name, sizeof(now.name)) == 0) {
      continue;
    }
    if (recorded_ && !changeHands(i, owner, now)) {
      continue;   // the flash refused: the same again at the next start
    }
    owner = now;
    changed = true;
  }
  if (changed) {
    recorded_ = flashMedium().writeValue(OWNERS, &owners_, sizeof(owners_)) || recorded_;
  }
}

// ------------------------------------------------------------
// A place that goes from a profile to another one (or to none), or a profile that is renamed

bool ProfileFiles::changeHands(uint8_t place, const Owner &from, const Owner &to) {
  if (place >= PROFILE_SLOTS || from.id[0] == '\0') {
    return true;   // nothing is kept of a utility; nothing was there, and the values of a slot without a profile are blank (SettingsStore::load())
  }
  if (!keepNames(place, from.name)) {
    return false;
  }
  return strcmp(from.id, to.id) == 0 || SettingsStore().forgetProfile(place);
}

static uint16_t markOf(const JournalEntry &entry) {   // what no one changes afterwards (the weight of CAL is added to a line)
  return (uint16_t)(entry.inTenths * 31u + entry.outTenths * 7u + entry.duration);
}

const char *ProfileFiles::nameOf(const JournalEntry &entry) const {
  for (const KeptName &line : names_.line) {
    if (line.used && line.sequence == entry.sequence && line.mark == markOf(entry)) {
      return line.name;
    }
  }
  return nullptr;
}

// The lines of this slot take the name for good. A line that has one keeps it: it is older than this change. Those of lines that left the journal go
bool ProfileFiles::keepNames(uint8_t slot, const char *name) {
  static KeptNames kept;
  kept = KeptNames();
  const Journal journal;
  uint8_t count = 0;
  JournalEntry entry;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    if (!journal.read(age, entry)) {
      continue;
    }
    const char *before = nameOf(entry);
    if (before == nullptr && entry.profile != slot) {
      continue;
    }
    KeptName &line = kept.line[count++];
    line.used = 1;
    line.sequence = entry.sequence;
    line.mark = markOf(entry);
    copyName(line.name, sizeof(line.name), before != nullptr ? before : name);
  }
  if (memcmp(&kept, &names_, sizeof(kept)) == 0) {
    return true;
  }
  if (!flashMedium().writeValue(NAMES, &kept, sizeof(kept))) {
    return false;
  }
  names_ = kept;
  return true;
}

// ------------------------------------------------------------
// A change, in the task

size_t ProfileFiles::readText(uint8_t index, char *text) const {
  const size_t length = flashMedium().readFile(FileName(index).text, text, PROFILE_TEXT_MAX);
  return length <= PROFILE_TEXT_MAX ? length : 0;
}

bool ProfileFiles::check(const char *text, size_t length, ProfileRefusal &why) {
  ProfileSlots slots;
  for (uint8_t slot = 1; slot < PROFILE_SLOTS; slot++) {
    const char *owner = ownerOf(slot);
    char id[4] = {'#', (char)('0' + slot), '\0'};
    const bool taken = places_[slot].profile != nullptr || places_[slot].why[0] != '\0';   // (a file that cannot be read keeps its place)
    if (taken) {
      slots.give(owner[0] != '\0' ? owner : id, slot);
    }
  }
  if (!readProfile(text, length, "", &slots, next_.profile, why)) {
    return false;
  }
  const ShotProfile &profile = next_.profile.profile();
  if (!onThisBoard(profile, why)) {
    return false;
  }

  uint8_t place = profile.slot;
  if (profile.utility) {   // its own place, else the first free one
    uint8_t free = PROFILE_PLACES;
    place = PROFILE_PLACES;
    for (uint8_t i = PROFILE_PLACES; i-- > PROFILE_SLOTS;) {
      if (strcmp(ownerOf(i), profile.id) == 0) {
        place = i;
      } else if (places_[i].profile == nullptr && places_[i].why[0] == '\0') {
        free = i;
      }
    }
    place = place < PROFILE_PLACES ? place : free;
    if (place == PROFILE_PLACES) {
      return refuse(why, "utility", "no place is left for another utility: remove one first");
    }
  }
  if (idElsewhere(profile.id, place)) {
    return refuse(why, "id", "a coffee cannot become a utility, nor a utility a coffee: remove the profile first");
  }
  next_.place = place;
  next_.removal = false;
  next_.text = text;
  next_.length = length;
  next_.written = 0;
  return true;
}

bool ProfileFiles::checkRemoval(const char *id, ProfileRefusal &why) {
  if (strcmp(id, PROFILE_AUTO_ID) == 0) {
    return refuse(why, "id", PROFILE_AUTO_ID " always stays");
  }
  for (uint8_t i = 1; i < PROFILE_PLACES && id[0] != '\0'; i++) {
    if (strcmp(ownerOf(i), id) == 0 && (places_[i].profile != nullptr || places_[i].why[0] != '\0')) {
      next_.place = i;
      next_.removal = true;
      next_.text = REMOVED;
      next_.length = REMOVED_LENGTH;
      next_.written = 0;
      return true;
    }
  }
  return refuse(why, "id", "no profile of the machine has this id");
}

ProfileFiles::Piece ProfileFiles::writePiece() {
  if (next_.written == next_.length) {
    return isWhole() ? PIECE_DONE : PIECE_FAILED;
  }
  const size_t left = next_.length - next_.written;
  const size_t size = left < PIECE_BYTES ? left : PIECE_BYTES;
  const char *piece = next_.text + next_.written;
  const bool written = next_.written == 0 ? flashMedium().writeFile(TEMP_FILE, piece, size) : flashMedium().appendFile(TEMP_FILE, piece, size);
  next_.written += size;
  return written ? PIECE_MORE : PIECE_FAILED;
}

// LittleFS tells no error for the last bytes of a file (FlashMedium.h): it is read back
bool ProfileFiles::isWhole() const {
  char *back = static_cast<char *>(malloc(PROFILE_TEXT_MAX));
  const bool whole = back != nullptr && flashMedium().readFile(TEMP_FILE, back, PROFILE_TEXT_MAX) == next_.length && memcmp(back, next_.text, next_.length) == 0;
  free(back);
  return whole;
}

// ------------------------------------------------------------
// The same change, in the main loop

bool ProfileFiles::applyChange() {
  State expected = POSTED;
  if (!state_.compare_exchange_strong(expected, APPLYING)) {
    return false;   // given up meanwhile
  }
  failure_ = apply();
  const bool applied = failure_ == nullptr;
  state_.store(IDLE);   // last: from here the task reads the places again
  return applied;
}

const char *ProfileFiles::apply() {
  const uint8_t index = next_.place;
  const Owner before = owners_.of[index];
  Owner after = {};
  if (!next_.removal) {
    copyName(after.id, sizeof(after.id), next_.profile.profile().id);
    copyName(after.name, sizeof(after.name), next_.profile.profile().shortName);
  }

  if (memcmp(&before, &after, sizeof(before)) != 0) {
    if (!changeHands(index, before, after)) {
      return "the flash refused a write, the profiles are as they were";
    }
    owners_.of[index] = after;
    if (!flashMedium().writeValue(OWNERS, &owners_, sizeof(owners_))) {
      owners_.of[index] = before;
      return "the flash refused a write, the profiles are as they were";
    }
  }
  if (!flashMedium().renameFile(TEMP_FILE, FileName(index).text)) {
    owners_.of[index] = before;
    flashMedium().writeValue(OWNERS, &owners_, sizeof(owners_));   // (refused too: the next start finds the difference)
    return "the flash refused the file, the profiles are as they were";
  }

  Place &place = places_[index];
  place = Place();
  if (!next_.removal) {
    files_[index] = next_.profile;
    place.profile = &files_[index].profile();
    place.origin = FROM_FILE;
  }
  useList();
  return nullptr;
}
