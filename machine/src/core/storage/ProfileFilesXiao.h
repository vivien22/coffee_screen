/*
  ProfileFiles: the profiles of the ESP32, JSON files in LittleFS over those of the firmware. NOT TRIED ON A BOARD YET.

  PLACES. A profile has a fixed place: the coffee of slot 5 is "/profile_5.json", the utilities ("Clean") are "/profile_9.json" and up. No list of files to
  keep, nothing to search. What a place holds, at the start:
    - no file: the profile of the firmware for that place, if it has one.
    - a good file: its profile.
    - the text "removed", then ids: nothing. That is how a profile of the firmware stays away; another one that a later firmware has for this place comes in.
    - a file that cannot be used: refused (by the reader, model/ProfileReader.h, or by onThisBoard()), damaged, or GONE although the record below knows it (a
      file system that was formatted). The profile of the firmware if it is the same one (its id), else nothing, and the place is KEPT for its profile: its
      settings, what it learned and its name in the journal stay, until it is sent again or removed. The reason is in Place::why, for the log and the page.
  So there is always a list, with "current_auto" in it, and the start never stops.

  SLOTS (decided by the owner 2026-12-28): the slot of a profile never changes, the one of a removed profile is free for another. Who has each place is
  RECORDED in NVS (id, short name, whether it came from a file). Where the record and the profiles do not agree, the slot has changed hands: its lines of the journal keep the name they
  had (JournalNames, in NVS too), then its settings and what was learned for it are blanked, then the record follows.

  A CHANGE goes from the web server to the main loop, and stays one at a time:

      the task: check() ──> writePiece() until it is done (a file apart, read back) ──> post() ──> taken(), or cancel()
      the loop:                                                        changeWaits() ──> applyChange(): the names, the values, the RENAME, the record

  The rename is the step that decides. A power cut before it leaves the old profile, after it the new one, never a part of a file; what was left undone
  of the rest is done at the next start, by the comparison above (the old profile may then have lost its settings, never got those of another).
  The profiles in RAM are written by the loop alone, while the task waits for its answer: the task may read them the rest of the time.
*/

#pragma once
#include <atomic>
#include "../../common/model/ProfileKeeper.h"
#include "../../common/model/ProfileReader.h"
#include "Journal.h"

class ProfileFiles : public ProfileKeeper, public JournalNames {
  public:
    enum Origin : uint8_t { EMPTY, BUILT_IN, FROM_FILE };
    struct Place {
      const ShotProfile *profile = nullptr;   // null: no profile there
      Origin origin = EMPTY;
      char why[sizeof(ProfileRefusal::field) + sizeof(ProfileRefusal::why) + 4] = "";   // what is wrong with the file, "" = nothing (or no file)
    };

    // ----- The setup, then the main loop (ProfileKeeper) -----
    void begin() override;
    bool changeWaits() const override { return state_.load() == POSTED; }
    bool applyChange() override;
    const char *nameOf(const JournalEntry &entry) const override;   // (JournalNames)

    // ----- The task (one only) -----
    const Place &place(uint8_t index) const { return places_[index]; }   // from 0 to PROFILE_PLACES - 1
    const char *ownerOf(uint8_t index) const { return owners_.of[index].id; }   // also of a place whose file is refused: it is still the one of that id
    // The text of a file, also of one that is refused, `text` having room for PROFILE_TEXT_MAX bytes; 0: no file, or none that can be read
    size_t readText(uint8_t index, char *text) const;

    // A profile to keep: read and checked, nothing is written. text stays where it is until the change is over. false: `why` says it
    bool check(const char *text, size_t length, ProfileRefusal &why);
    // A profile to remove. false: there is none with this id, or it always stays ("current_auto")
    bool checkRemoval(const char *id, ProfileRefusal &why);
    const char *checkedId() const { return next_.profile.profile().id; }   // (of check())

    // The next PIECE_BYTES of the file at most, then its reading back. The task asks before EACH call whether the flash may be written now
    enum Piece : uint8_t { PIECE_MORE, PIECE_DONE, PIECE_FAILED };
    static const size_t PIECE_BYTES = 4096;
    Piece writePiece();

    void post() { state_.store(POSTED); }
    // The loop has not begun: true, and it never will
    bool cancel() {
      State expected = POSTED;
      return state_.compare_exchange_strong(expected, IDLE);
    }
    bool over() const { return state_.load() == IDLE; }
    const char *failure() const { return failure_; }   // once over(): null = the profile is in place

  private:
    enum State : uint8_t { IDLE, POSTED, APPLYING };

    // Who has each place, as it is in NVS
    struct Owner {
      char id[PROFILE_ID_SIZE];
      char name[PROFILE_SHORT_NAME_SIZE];
      uint8_t fromFile;   // 1: its file must be there; 0: the one of the firmware
    };
    struct Owners {
      Owner of[PROFILE_PLACES];
    };

    // The lines of the journal that keep their name. A line is known by its number and by what it measured: the numbers come back after 256 coffees
    struct KeptName {
      uint8_t used;
      uint8_t sequence;
      uint16_t mark;
      char name[PROFILE_SHORT_NAME_SIZE];
    };
    struct KeptNames {
      KeptName line[JOURNAL_COUNT];
    };

    struct Change {
      uint8_t place = 0;
      bool removal = false;
      const char *text = nullptr;
      size_t length = 0;
      size_t written = 0;
      OwnedProfile profile;
    };

    void load(char *text);
    void loadFile(uint8_t place, char *text, bool &removed);
    void explainAbsence(uint8_t place);
    void takeBuiltIns(const bool *removed);
    void useList();
    void settle();
    bool isKept(uint8_t place) const { return places_[place].profile == nullptr && places_[place].why[0] != '\0' && owners_.of[place].id[0] != '\0'; }
    const char *keptNameOf(const JournalEntry &entry) const;
    static bool changesHands(uint8_t place, const Owner &from, const Owner &to);
    bool changeHands(uint8_t place, const Owner &from, const Owner &to);
    bool keepNames(uint8_t slot, const char *name);
    bool idElsewhere(const char *id, uint8_t place) const;
    bool isWhole() const;
    const char *apply();

    Place places_[PROFILE_PLACES];
    OwnedProfile files_[PROFILE_PLACES];           // those read from a file
    const ShotProfile *list_[PROFILE_PLACES];      // in the order of the menu
    uint8_t count_ = 0;
    Owners owners_ = {};
    bool recorded_ = false;                        // owners_ was found in NVS: not the first start with these files
    KeptNames names_ = {};
    Change next_;
    char mark_[2 * PROFILE_ID_SIZE + 16];          // the text of a removal
    std::atomic<State> state_{IDLE};
    const char *failure_ = nullptr;
};

ProfileFiles &profileFiles();
