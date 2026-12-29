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
static const char REMOVED[] = "removed ";   // then the ids that stay away, one or two, each followed by a space or the end of the line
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

// (Asked of the phases: profileJsonValues() gives 101 ml for "Auto" too)
static bool pumpedOver(const ShotProfile &profile, float ml) {
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    const ProfileTarget *target = profile.phases[i].kind == PROFILE_KIND_PREINFUSION ? profile.phases[i].find(PROFILE_TARGET_PUMPED) : nullptr;
    if (target != nullptr && target->value > ml) {
      return true;
    }
  }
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

  bool volume = false, brews = false;
  for (uint8_t i = 0; i < profile.phaseCount; i++) {
    const ProfileTarget *target = profile.phases[i].find(PROFILE_TARGET_VOLUMETRIC);
    volume = volume || target != nullptr;
    brews = brews || profile.phases[i].kind == PROFILE_KIND_BREW;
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
  if (!brews) {   // makeMenuProfile() would leave none
    return refuse(why, "menu", "with the settings of the menu: the pre-infusion can be switched off, a phase \"brew\" is needed");
  }
  const ProfileJsonValues values = profileJsonValues(profile);
  if (pumpedOver(profile, PREINFUSION_MAX_ML) || values.wait > PREINFUSION_WAIT_MAX_SECONDS || values.timeout < PREINFUSION_TIMEOUT_MIN_SECONDS ||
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

// The profile the firmware has for this place, or null
static const ShotProfile *builtInOf(uint8_t place) {
  uint8_t count;
  const ShotProfile *const *builtIns = builtInProfiles(count);
  uint8_t utilityPlace = PROFILE_SLOTS;
  for (uint8_t i = 0; i < count; i++) {
    if ((builtIns[i]->utility ? utilityPlace++ : builtIns[i]->slot) == place) {
      return builtIns[i];
    }
  }
  return nullptr;
}

// Is this id in the text of a removal? (each id has a space before it, a space or the end of the line after it)
static bool isRemoved(const char *text, size_t length, const char *id) {
  const size_t idLength = strlen(id);
  for (size_t at = sizeof(REMOVED) - 1; at + idLength < length; at++) {
    if (text[at - 1] == ' ' && memcmp(text + at, id, idLength) == 0 && (text[at + idLength] == ' ' || text[at + idLength] == '\n')) {
      return true;
    }
  }
  return false;
}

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
  bool removed[PROFILE_PLACES] = {};
  for (uint8_t place = 0; place < PROFILE_PLACES; place++) {
    places_[place] = Place();
    if (text == nullptr) {
      copyName(places_[place].why, sizeof(places_[place].why), "no memory to read the files");
    } else {
      loadFile(place, text, removed[place]);
    }
  }
  takeBuiltIns(removed);
  useList();
  settle();
}

// Nothing was read of this place: there is no file, and all is well, or it is lost
void ProfileFiles::explainAbsence(uint8_t index) {
  char *why = places_[index].why;
  const size_t size = sizeof(places_[index].why);
  const char *problem = flashMedium().filesProblem();
  if (flashMedium().fileExists(FileName(index).text)) {
    copyName(why, size, "the file cannot be read");
  } else if (owners_.of[index].fromFile) {
    snprintf(why, size, "its file is gone%s%s", problem[0] ? ": " : "", problem);
  }
}

void ProfileFiles::loadFile(uint8_t index, char *text, bool &removed) {
  Place &place = places_[index];
  const size_t length = flashMedium().readFile(FileName(index).text, text, PROFILE_TEXT_MAX);
  if (length == 0) {
    explainAbsence(index);
    return;
  }
  if (length >= sizeof(REMOVED) && length <= sizeof(mark_) && memcmp(text, REMOVED, sizeof(REMOVED) - 1) == 0 && index != 0) {
    const ShotProfile *builtIn = builtInOf(index);
    removed = builtIn != nullptr && isRemoved(text, length, builtIn->id);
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
void ProfileFiles::takeBuiltIns(const bool *removed) {
  for (uint8_t index = 0; index < PROFILE_PLACES; index++) {
    const ShotProfile *profile = builtInOf(index);
    if (profile == nullptr || removed[index] || places_[index].profile != nullptr || idElsewhere(profile->id, index)) {
      continue;
    }
    if (isKept(index) && strcmp(owners_.of[index].id, profile->id) != 0) {
      continue;   // the place of another one, whose file cannot be used
    }
    places_[index].profile = profile;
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
  uint16_t kept = 0;
  for (uint8_t slot = 0; slot < PROFILE_SLOTS; slot++) {
    kept |= isKept(slot) ? (uint16_t)(1u << slot) : 0;
  }
  profileUseList(list_, count_, kept);   // (never refused: "current_auto" is in place 0, from a file or from the firmware)
}

// The record follows what was found: a firmware with other profiles, a change cut before its end
void ProfileFiles::settle() {
  bool changed = !recorded_;
  for (uint8_t i = 0; i < PROFILE_PLACES; i++) {
    const ShotProfile *profile = places_[i].profile;
    if (isKept(i)) {
      continue;
    }
    Owner now = {};
    if (profile != nullptr) {
      copyName(now.id, sizeof(now.id), profile->id);
      copyName(now.name, sizeof(now.name), profile->shortName);
      // (its file cannot be used, the one of the firmware is there meanwhile: it is still expected)
      now.fromFile = places_[i].origin == FROM_FILE || (places_[i].why[0] != '\0' && owners_.of[i].fromFile);
    }
    Owner &owner = owners_.of[i];
    if (memcmp(&owner, &now, sizeof(now)) == 0) {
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

bool ProfileFiles::changesHands(uint8_t place, const Owner &from, const Owner &to) {
  return place < PROFILE_SLOTS && from.id[0] != '\0' && strcmp(from.id, to.id) != 0;
}

bool ProfileFiles::changeHands(uint8_t place, const Owner &from, const Owner &to) {
  if (place >= PROFILE_SLOTS || from.id[0] == '\0') {
    return true;   // nothing is kept of a utility; nothing was there, and the values of a slot without a profile are blank (SettingsStore::load())
  }
  if (strcmp(from.name, to.name) != 0 || changesHands(place, from, to)) {
    if (!keepNames(place, from.name)) {
      return false;
    }
  }
  return !changesHands(place, from, to) || SettingsStore().forgetProfile(place);
}

static uint16_t markOf(const JournalEntry &entry) {   // what no one changes afterwards (the weight of CAL is added to a line)
  return (uint16_t)(entry.inTenths * 31u + entry.outTenths * 7u + entry.duration);
}

// Also the lines of a profile whose file cannot be used: no profile has their slot now
const char *ProfileFiles::nameOf(const JournalEntry &entry) const {
  const char *kept = keptNameOf(entry);
  return kept == nullptr && entry.profile < PROFILE_SLOTS && isKept(entry.profile) ? owners_.of[entry.profile].name : kept;
}

const char *ProfileFiles::keptNameOf(const JournalEntry &entry) const {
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
    const char *before = keptNameOf(entry);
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
    const bool taken = places_[slot].profile != nullptr || isKept(slot);   // (a file nobody can say anything of, its owner included, keeps nothing)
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
      } else if (places_[i].profile == nullptr && !isKept(i)) {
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
    if (strcmp(ownerOf(i), id) == 0 && (places_[i].profile != nullptr || isKept(i))) {
      // The profile the firmware has behind it stays away too: it was removed before, or it was never seen
      const ShotProfile *builtIn = builtInOf(i);
      const bool two = builtIn != nullptr && strcmp(builtIn->id, id) != 0;
      snprintf(mark_, sizeof(mark_), "%s%s%s%s\n", REMOVED, id, two ? " " : "", two ? builtIn->id : "");
      next_.place = i;
      next_.removal = true;
      next_.text = mark_;
      next_.length = strlen(mark_);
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
  const FileTry files;   // (the web server is waiting for this change: it uses no file meanwhile)
  if (!files.mine()) {
    return "the file system is in use, the profiles are as they were";
  }
  const uint8_t index = next_.place;
  const Owner before = owners_.of[index];
  Owner after = {};
  if (!next_.removal) {
    copyName(after.id, sizeof(after.id), next_.profile.profile().id);
    copyName(after.name, sizeof(after.name), next_.profile.profile().shortName);
    after.fromFile = 1;
  }

  const bool blanked = changesHands(index, before, after);
  const SettingsStore store;
  const SettingsStore::SlotRecords records = store.slotRecords(blanked ? index : 0);
  const bool ready = changeHands(index, before, after);
  if (!ready || !flashMedium().renameFile(TEMP_FILE, FileName(index).text)) {
    if (blanked) {
      store.restoreSlot(index, records);
    }
    return ready ? "the flash refused the file, the profiles are as they were" : "the flash refused a write, the profiles are as they were";
  }

  // The change is done. The record after it: a record that is ahead would keep the place of a file that never came. Refused: the next start finds the difference
  if (memcmp(&before, &after, sizeof(before)) != 0) {
    owners_.of[index] = after;
    flashMedium().writeValue(OWNERS, &owners_, sizeof(owners_));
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
