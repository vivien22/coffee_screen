/*
  StorageScheduler: the writes to the data flash that can wait, and their order (step 5 of logs/architecture_plan.md).

  A block operation of the data flash (an erase and a program of 1 KB) makes the loop wait some milliseconds: run() does ONE at most
  per pass, and none when the machine says it is not quiet (an extraction, a flush... or the screen animating). By priority:
    1. the line of the last extraction, for the journal;
    2. what was learned (stop delays, barloss, first drop), one value per pass;
    3. the settings, SETTINGS_SAVE_DELAY_MS after the last change, so that a series of changes is written once;
    4. the pieces of the curve of the journal;
    5. (no write) the line "NEWSHOT" for the bridge, which reads the journal again;
    6. the cause of this start (BootLog.h), BOOT_LOG_WRITE_DELAY_MS after it.

  The journal and the learning are in coffee/, which settings/ does not include: they are seen through the two interfaces below.
  The settings that wait are its own (a copy). The writes that cannot wait (before an extraction starts, CAL validated) are done by
  their owners; only saveSettingsNow() is here, to forget what was waiting.

  On the ESP32 this is the storage task.
*/

#pragma once
#include <Arduino.h>
#include "Settings.h"

// The journal of the last extractions, as far as its writes go (coffee/ExtractionJournal.h)
class JournalWrites {
  public:
    virtual bool writePending() const = 0;   // a line waits for write()
    virtual void write() = 0;
    virtual bool curvePending() const = 0;   // pieces of a curve wait for stepCurve()
    virtual void stepCurve() = 0;
    virtual bool takeChanged() = 0;          // true once after the journal changed
  protected:
    ~JournalWrites() {}
};

// What was learned from the extractions, as far as its writes go (coffee/ShotLearning.h)
class LearnedWrites {
  public:
    virtual bool writePending() const = 0;
    virtual void writeNext() = 0;            // ONE block operation
  protected:
    ~LearnedWrites() {}
};

class StorageScheduler {
  public:
    StorageScheduler(SettingsStore &store, JournalWrites &journal, LearnedWrites &learning)
      : store_(store), journal_(journal), learning_(learning) {}

    // The settings are to be written, once they have not changed for SETTINGS_SAVE_DELAY_MS. They are copied: what is being edited
    // afterwards is not saved with them.
    void saveSettings(const Settings &settings);

    // The same, written at once (nothing is written if nothing changed): the extraction that starts must not be delayed by a write
    void saveSettingsNow(const Settings &settings);

    // Once per pass. quiet: nothing that a block operation could delay is going on
    void run(uint32_t now, bool quiet);

  private:
    SettingsStore &store_;
    JournalWrites &journal_;
    LearnedWrites &learning_;

    bool settingsPending_ = false;    // settings changed (pendingSettings_) and not written yet
    Settings pendingSettings_ = {};   // as they were at the last change
    uint32_t settingsChangedAt_ = 0;
};
