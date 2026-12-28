/*
  StorageScheduler: the writes to the data flash that can wait, and their order.

  A block operation of the data flash (an erase and a program of 1 KB) makes the loop wait some milliseconds: run() does ONE at most
  per pass, and none when the machine says it is not quiet (an extraction, a flush... or the screen animating). By priority:
    1. the line of the last extraction, for the journal;
    2. what was learned (stop delays, barloss, first drop), all in one block operation;
    3. the pressure of the OPV ("c opv [count] save"), then its line "CAL OPV stored": said once it is in the flash (else an ERR line);
    4. the settings, SETTINGS_SAVE_DELAY_MS after the last change, so that a series of changes is written once;
    5. the pieces of the curve of the journal;
    6. (no write) the end of the samples of an extraction, then the journal that changed, told to whoever keeps a copy
       (model/MachineEvents.h: the lines "S END <n>" / "S DROP" and "NEWSHOT" for the bridge, which reads the journal again);
    7. the cause of this start (BootLog.h), BOOT_LOG_WRITE_DELAY_MS after it.

  The journal and the learning are in control/, which storage/ does not include: they are seen through the two interfaces below.
  The settings are the machine's, those in force (a reference): what is being edited is not in them. The writes that cannot wait (before an extraction starts, CAL validated) are done by
  their owners; only saveSettingsNow() is here, to forget what was waiting.

  A block that could not be written (storage/Flash.h, FlashResult) is not lost: its owner keeps it pending, and run() asks
  again FLASH_RETRY_MS later, as long as it takes.

  Before a restart (the ON/OFF switch on the ESP32, MachineControl::checkMachineSwitch()), drain() takes the place of run(): the same writes in
  the same order, one per pass, without the two delays of 4 and 7. The caller bounds the time it takes.

  On the ESP32 it stays a step of the control, not a task of its own: a write of the flash stalls both cores there, so the same quiet
  moments are needed whoever writes.
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/MachineEvents.h"
#include "SettingsStore.h"

// The journal of the last extractions, as far as its writes go (control/ExtractionJournal.h)
class JournalWrites {
  public:
    virtual bool writePending() const = 0;   // a line waits for write()
    virtual bool write() = 0;                // (the three writes below return false when a block could not be written)
    virtual bool curvePending() const = 0;   // pieces of a curve wait for stepCurve()
    virtual bool stepCurve() = 0;
    virtual bool takeChanged() = 0;          // true once after the journal changed
    virtual void tellSamplesOver(bool idle) = 0;   // the samples of the extraction are over, told once. idle: see MachineEvents.h
  protected:
    ~JournalWrites() {}
};

// What was learned from the extractions, as far as its writes go (control/ShotLearning.h)
class LearnedWrites {
  public:
    virtual bool writePending() const = 0;
    virtual bool writeNext() = 0;            // ONE block operation; false: it could not be written
  protected:
    ~LearnedWrites() {}
};

class StorageScheduler {
  public:
    // settings: those in force, which only change when they are validated. events: who is told that the journal has changed
    StorageScheduler(SettingsStore &store, const Settings &settings, JournalWrites &journal, LearnedWrites &learning, MachineEvents &events)
      : store_(store), settings_(settings), journal_(journal), learning_(learning), events_(events) {}

    // The settings are to be written, once they have not changed for SETTINGS_SAVE_DELAY_MS
    void saveSettings();

    // The same, written at once (nothing is written if nothing changed): the extraction that starts must not be delayed by a write.
    // false: a block could not be written, they wait for run()
    bool saveSettingsNow();

    // The pressure of the OPV just measured (bar) is to be written
    void saveOpvPressure(float bar);

    // Once per pass. quiet: nothing that a block operation could delay is going on
    void run(uint32_t now, bool quiet);

    // In place of run(), in each pass before a restart, when nothing that a block operation could delay is going on. false: nothing is left
    bool drain(uint32_t now) { return step(now, true); }

  private:
    friend struct StorageSchedulerTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    // The first thing of the list that waits, if any. atOnce: without the delays of the settings and of the cause of the start.
    // false: nothing to do now (a block that could not be written still counts as something, while its next try is waited for)
    bool step(uint32_t now, bool atOnce);

    SettingsStore &store_;
    const Settings &settings_;
    JournalWrites &journal_;
    LearnedWrites &learning_;
    MachineEvents &events_;

    bool settingsPending_ = false;    // settings changed and not written yet
    uint32_t settingsChangedAt_ = 0;
    bool opvPending_ = false;         // a pressure of the OPV waits to be written
    float opvBar_ = 0.0f;
    bool retryWait_ = false;          // a block could not be written at failedAt_: nothing is asked before FLASH_RETRY_MS
    uint32_t failedAt_ = 0;
};
