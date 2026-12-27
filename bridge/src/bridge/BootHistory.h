// Why the last 20 starts happened, kept apart from the event log: that one is a ring of all events, which other lines push out, and a power
// cut clears it. No Arduino in it: tested on the PC (test/test_boot_history.cpp). The caller keeps the whole object as one block in flash.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// What the run tells the next start, in the memory that survives a software reset or a crash (RTC_NOINIT_ATTR): how long it has lasted,
// and whether it ends because loopWatchTask() restarts it. The memory is random after a power cut: each value is read only if its
// check word agrees.
struct RunTrace {
  static const uint32_t UNKNOWN = 0xFFFFFFFFu;
  static const uint32_t FROZEN = 0xF2023E17u;

  uint32_t seconds;
  uint32_t secondsCheck;   // ~seconds
  uint32_t frozen;         // FROZEN: the restart is the one of a frozen loop

  void running(uint32_t s) {
    seconds = s;
    secondsCheck = ~s;
  }
  // At a start: what the previous run left, then forgotten (a run that ends before its first running() is of unknown length).
  // kept: false after a power on.
  void take(bool kept, uint32_t &lasted, bool &wasFrozen) {
    lasted = kept && secondsCheck == ~seconds ? seconds : UNKNOWN;
    wasFrozen = kept && frozen == FROZEN;
    secondsCheck = seconds;
    frozen = 0;
  }
};

class BootHistory {
  public:
    static const size_t KEPT = 20;
    static const size_t VERSION_SIZE = 40;
    static const size_t LINE_SIZE = 192;

    struct Entry {
      uint32_t number;              // of the start, from 1, counted across power cuts
      uint32_t previousSeconds;     // how long the run before it lasted, RunTrace::UNKNOWN if not known
      uint32_t date;                // seconds since 1970 at this start, 0 if the clock was not set
      uint8_t reason;               // esp_reset_reason()
      uint8_t frozen;               // 1: the bridge restarted itself, its loop was frozen
      char version[VERSION_SIZE];   // of the bridge that started
    };

    BootHistory() { clear(); }

    void clear() {
      memset(this, 0, sizeof(*this));
      magic_ = MAGIC;
    }

    // block: what was kept, `bytes` long. Anything that is not a whole history of this layout leaves an empty one (and returns false).
    bool load(const void *block, size_t bytes) {
      clear();
      if (block == nullptr || bytes != sizeof(*this)) {
        return false;
      }
      memcpy(this, block, sizeof(*this));
      if (magic_ != MAGIC || count_ > KEPT) {
        clear();
        return false;
      }
      for (size_t i = 0; i < KEPT; i++) {
        entries_[i].version[VERSION_SIZE - 1] = '\0';
      }
      return true;
    }

    // entry.number is given here; the oldest of KEPT is dropped
    void add(Entry entry, const char *version) {
      entry.number = count_ == 0 ? 1 : get(count_ - 1).number + 1;
      snprintf(entry.version, sizeof(entry.version), "%s", version);
      if (count_ == KEPT) {
        memmove(entries_, entries_ + 1, (KEPT - 1) * sizeof(Entry));
        count_--;
      }
      entries_[count_++] = entry;
    }

    size_t size() const { return count_; }
    const Entry &get(size_t index) const { return entries_[index]; }   // 0 is the oldest kept

    // One line, without its end. reasonName: of esp_reset_reason(). utc: the date as text, empty if not known.
    static void format(char *line, size_t size, const Entry &entry, const char *reasonName, const char *utc) {
      char lasted[32];
      const uint32_t s = entry.previousSeconds;
      if (s == RunTrace::UNKNOWN) {
        snprintf(lasted, sizeof(lasted), "unknown");
      } else if (s >= 86400) {
        snprintf(lasted, sizeof(lasted), "%lud %luh", (unsigned long)(s / 86400), (unsigned long)(s / 3600 % 24));
      } else if (s >= 3600) {
        snprintf(lasted, sizeof(lasted), "%luh %lum", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
      } else {
        snprintf(lasted, sizeof(lasted), "%lum %lus", (unsigned long)(s / 60), (unsigned long)(s % 60));
      }
      snprintf(line, size, "start %lu  %s | previous run %s%s%s | version %s", (unsigned long)entry.number,
               entry.frozen ? "restart by the bridge: loop frozen" : reasonName, lasted, utc[0] ? " | " : "", utc, entry.version);
    }

  private:
    static const uint32_t MAGIC = 0xB0075701u;   // to change with the layout

    uint32_t magic_;
    uint32_t count_;
    Entry entries_[KEPT];
};
