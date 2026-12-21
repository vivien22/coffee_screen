/*
  ShotLearning: what the machine learns from its extractions, outside the settings (step 4b of logs/architecture_plan.md).

  It owns the values learned per profile that live in their own places of the data flash, not in Settings:
    - the stop delay of the flow sensors (one per profile) and the one of the scale (shared), learned by the extraction itself;
    - the loss counted from 1 bar (barloss, volume/FlowVolume.h), corrected by a cup weighed by the scale or entered in CAL;
    - the first drop (volume/FirstDrop.h), learned from the same weights.
  It knows the profile of the last extraction (profile()): its values are kept here, given to the extraction before the start, and
  written once learned. The writes wait for the StorageScheduler (storage/), which asks writePending() and lets writeNext() do ONE block
  operation of the data flash in a quiet pass; flushProfile() writes those of the profile at once (nothing runs) before another
  profile's are read or written.

  What stays in the machine: the loss of the settings (Settings::loss, owned by the editor, corrected by the same weights through
  volume/LossCalibration), the journal (the CAL weight goes into its line), the screen (CAL offered, closed).

  On the ESP32 this belongs with the control (it reads the extraction) and hands its writes to the storage task.
*/

#pragma once
#include <Arduino.h>

#include "../config/Config.h"
#include "ExtractionController.h"
#include "../volume/CupCounter.h"
#include "../storage/SettingsStore.h"
#include "../storage/StorageScheduler.h"

class ShotLearning : public LearnedWrites {
  public:
    ShotLearning(ExtractionController &extraction, CupCounter &cup, SettingsStore &store) : extraction_(extraction), cup_(cup), store_(store) {}

    // In begin() of the machine: the values of the profile chosen, and the stop delay of the scale, given to the extraction
    void begin(uint8_t profile);

    // An extraction of this profile is about to start (the pump is off): the values learned by the last one and not written yet are
    // written first, then those of this profile are given to the extraction. The last extraction can no longer be calibrated.
    void prepare(uint8_t profile);

    // After the update of the extraction, in every pass: the stop delays it has just learned are to be written
    void update();

    // An extraction that ended normally can be used to calibrate the loss, once: true in the pass where it becomes possible
    bool calibrationDue();

    // Counted from 1 bar (CupCounter::countedFromPressure()): the weight of the cup corrects barloss and teaches the first
    // drop. learnFromCal(): CAL validated (weightEntered false: the estimate was kept, nothing is learned); learnFromWeight(): weighed.
    void learnFromCal(bool weightEntered, float cupG);
    void learnFromWeight(float grams);

    // The writes to the data flash (storage/StorageScheduler.h): something waits; ONE block operation for the first one that waits
    // (stop delay, barloss, first drop, stop delay of the scale)
    bool writePending() const override { return stopDelayPending_ || barLossPending_ || firstDropPending_ || scaleStopDelayPending_; }
    void writeNext() override;
    void flushProfile();   // those of profile() at once (the stop delay of the scale is not one of them)

    uint8_t profile() const { return profile_; }   // the profile of the last extraction (journal)

    // What the console reads and sets (console/ConsoleCommands.h, through the machine). Nothing is written by the reads: a value learned
    // and not written yet is read where it waits.
    float flowStopDelay(uint8_t profile);
    float barLoss(uint8_t profile);
    void firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl);
    static bool usesFirstDrop(const Settings &view, uint8_t profile);
    void setLearnedValue(const char *name, uint8_t profile, float value);

  private:
    friend struct ShotLearningTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    void keepBarLoss(float before);   // barLoss_ corrected: bounded, given to the extraction, to be written
    void loadFirstDrop();
    void saveFirstDrop();
    void learnFirstDrop(bool weighed);

    ExtractionController &extraction_;
    CupCounter &cup_;   // the stop delays, barloss and the first drop are learned on the sources of the volume
    SettingsStore &store_;

    uint8_t profile_ = 0;                  // the profile of the last extraction (its values are the ones kept here)
    float barLoss_ = DEFAULT_BAR_LOSS_ML;  // the loss counted from 1 bar of profile_ (volume/FlowVolume.h)
    bool stopDelayPending_ = false;        // the learned stop delay of profile_ is to be written
    bool scaleStopDelayPending_ = false;   // the same for the one learned on the scale
    bool barLossPending_ = false;          // barLoss_ corrected, and not written yet
    bool firstDropPending_ = false;        // the first drop of profile_ was learned, not written yet (volume/FirstDrop.h)
    bool calibrationOffered_ = false;      // the last extraction was used to calibrate (CAL offered, or weighed)
};
