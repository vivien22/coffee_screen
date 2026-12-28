// ShotLearning.cpp: the values learned from the extractions (stop delays, barloss, first drop), kept, given and written.

#include "ShotLearning.h"
#include "../volume/LossCalibration.h"
#include "../../common/model/ShotProfile.h"
#include <string.h>

void ShotLearning::begin(uint8_t profile) {
  prepare(profile);   // nothing waits yet: only the values of the profile are read
  cup_.setScaleStopDelaySeconds(store_.loadScaleStopDelay());
  publish();
}

// The delay (and the loss from 1 bar, the first drop) of the last extraction, not written yet: written before those of another profile
// are read, else they would be lost (the pump does not run yet).
void ShotLearning::prepare(uint8_t profile) {
  calibrationOffered_ = false;
  flushProfile();
  takeValues(profile);
}

void ShotLearning::profilesChanged(uint8_t profile) {
  stopDelayPending_ = barLossPending_ = firstDropPending_ = false;   // what flushProfile() could not write may be of a profile that is gone
  takeValues(profile);   // (the last extraction is not offered to CAL again: calibrationOffered_ stays)
}

void ShotLearning::takeValues(uint8_t profile) {
  profile_ = profile;
  barLoss_ = store_.loadBarLoss(profile_);
  cup_.setBarLossMl(barLoss_);
  loadFirstDrop();
  cup_.setStopDelaySeconds(store_.loadProfileStopDelay(profile_));   // each profile has its own
  publish();
}

// The delay of the stop before the target was learned: kept for the next extractions (written by writeNext())
void ShotLearning::update() {
  bool learned = false;
  if (cup_.stopDelayLearned()) {
    stopDelayPending_ = true;
    learned = true;
  }
  if (cup_.scaleStopDelayLearned()) {
    scaleStopDelayPending_ = true;   // the same, learned on the weight of the scale
    learned = true;
  }
  if (learned) {
    publish();
  }
}

// Once its water after the stop is counted (its volume is final), and once only
bool ShotLearning::calibrationDue() {
  if (extraction_.calibratable() && !extraction_.settlePending() && !calibrationOffered_) {
    calibrationOffered_ = true;
    return true;
  }
  return false;
}

// Counted from 1 bar: the weight corrects the loss of that count, and the loss since the start stays as it is
void ShotLearning::learnFromCal(bool weightEntered, float cupG) {
  const float before = barLoss_;
  if (weightEntered) {
    barLoss_ = LossCalibration::byCup(barLoss_, extraction_.netVolumeMl() - cup_.pressureOffsetMl(), cupG);
  }
  keepBarLoss(before);
  if (weightEntered) {
    learnFirstDrop(false);
  }
  publish();
}

void ShotLearning::learnFromWeight(float grams) {
  const float before = barLoss_;
  LossCalibration::byWeight(barLoss_, extraction_.netVolumeMl() - cup_.pressureOffsetMl(), grams);
  keepBarLoss(before);
  learnFirstDrop(true);
  publish();
}

void ShotLearning::keepBarLoss(float before) {
  barLoss_ = (int)(constrain(barLoss_, 0.0f, BAR_LOSS_MAX_ML) * 10.0f + 0.5f) / 10.0f;   // tenths, as it is kept
  if (barLoss_ != before) {
    cup_.setBarLossMl(barLoss_);
    barLossPending_ = true;
  }
}

// Everything that waits, in ONE block operation of the data flash (the learned values are in the same block, storage/FlashMap.h).
// What could not be written (storage/Flash.h) still waits: the scheduler asks again.
bool ShotLearning::writeNext() {
  if (!writeWaiting(true)) {
    return false;
  }
  stopDelayPending_ = barLossPending_ = firstDropPending_ = scaleStopDelayPending_ = false;
  publish();   // what was written is read back from the data flash, which rounds it
  return true;
}

// The values of the last extraction that were not written yet: before another profile's are read or written (nothing runs: the pump is
// off). One try: a value that cannot be written here is dropped, since what waits belongs to profile_, which is about to change.
bool ShotLearning::flushProfile() {
  bool written = true;
  if (stopDelayPending_ || barLossPending_ || firstDropPending_) {
    written = writeWaiting(false);
    stopDelayPending_ = barLossPending_ = firstDropPending_ = false;
  }
  return written;
}

// What waits for profile_ (and the stop delay of the scale, withScale), given to the store in one call
bool ShotLearning::writeWaiting(bool withScale) {
  LearnedUpdate update = {};
  update.stopDelay = stopDelayPending_;
  update.stopDelaySeconds = cup_.flowStopDelaySeconds();   // each profile has its own
  update.barLoss = barLossPending_;
  update.barLossMl = barLoss_;
  update.firstDrop = firstDropPending_;
  update.dropDelaySeconds = cup_.firstDrop().delaySeconds();
  update.dropTypicalMl = cup_.firstDrop().typicalMl();
  update.scaleStopDelay = withScale && scaleStopDelayPending_;
  update.scaleStopDelaySeconds = cup_.scaleStopDelaySeconds();
  return store_.saveLearned(profile_, update);
}

// The first drop learned for the profile of the extraction (volume/FirstDrop.h): given to the extraction, written once learned
void ShotLearning::loadFirstDrop() {
  float delaySeconds, typicalMl;
  store_.loadFirstDrop(profile_, delaySeconds, typicalMl);
  cup_.firstDrop().setLearned(delaySeconds, typicalMl);
}

// The extraction counted from 1 bar has its weight (weighed: by the scale; else entered in CAL): what it teaches of the first drop,
// after barloss was corrected with the correction this extraction had
void ShotLearning::learnFirstDrop(bool weighed) {
  if (cup_.firstDropUsed() && cup_.firstDrop().learn(weighed)) {
    firstDropPending_ = true;
  }
}

// ------------------------------------------------------------
// What the console reads (learned(), model/LearnedValues.h) and sets (through model/ConsoleRequests.h, which MachineControl answers).

// Every value the console lists, for every profile of the menu. Called when one may have changed, not on every pass: it reads the
// data flash for the profiles other than the last extraction's (reads only, no block operation).
void ShotLearning::publish() {
  const uint8_t count = profileCount() < PROFILE_SLOTS ? profileCount() : PROFILE_SLOTS;
  for (uint8_t i = 0; i < count; i++) {
    LearnedValues::OfProfile &values = learned_.profile[i];
    values.flowStop = flowStopDelay(i);
    values.barLoss = barLoss(i);
    firstDropValues(i, values.dropDelay, values.dropVolume);
  }
  learned_.scaleStop = cup_.scaleStopDelaySeconds();
}

// The stop delay of the flow meters of a profile. Nothing is written here (the pump may run): a delay learned and not written yet is
// read where it waits.
float ShotLearning::flowStopDelay(uint8_t profile) {
  const bool delayWaits = stopDelayPending_ && profile == profile_;
  return delayWaits ? cup_.flowStopDelaySeconds() : store_.loadProfileStopDelay(profile);
}

// The loss counted from 1 bar of a profile
float ShotLearning::barLoss(uint8_t profile) {
  return profile == profile_ ? barLoss_ : store_.loadBarLoss(profile);
}

// The values of a profile as they are now: the last extraction's are read where they are (learned and maybe not written yet)
void ShotLearning::firstDropValues(uint8_t profile, float &delaySeconds, float &typicalMl) {
  if (firstDropPending_ && profile == profile_) {
    delaySeconds = cup_.firstDrop().delaySeconds();
    typicalMl = cup_.firstDrop().typicalMl();
  } else {
    store_.loadFirstDrop(profile, delaySeconds, typicalMl);
  }
}

// A learned value set from the console: given to the extraction and written to its own place (one block operation).
bool ShotLearning::setLearnedValue(const char *name, uint8_t profile, float value) {
  bool written = true;   // the values that waited too: what is lost of them is not "saved" either
  if (strcmp(name, "barloss") == 0) {
    // The loss counted from 1 bar of that profile (the one of the last extraction is not written over it)
    written = flushProfile();
    if (profile == profile_) {
      barLoss_ = value;
      cup_.setBarLossMl(value);
    }
    written = store_.saveBarLoss(profile, value) && written;
  } else if (strncmp(name, "drop", 4) == 0) {
    // One of the two values of the first drop of that profile; 0 forgets it
    written = flushProfile();
    float delaySeconds, typicalMl;
    store_.loadFirstDrop(profile, delaySeconds, typicalMl);
    (strcmp(name, "dropdelay") == 0 ? delaySeconds : typicalMl) = value > 0.0f ? value : -1.0f;
    written = store_.saveFirstDrop(profile, delaySeconds, typicalMl) && written;
    if (profile == profile_) {
      cup_.firstDrop().setLearned(delaySeconds, typicalMl);
    }
  } else if (strcmp(name, "flowstop") == 0) {
    // The delay of that profile; the last extraction's is not written over it
    written = flushProfile();
    if (profile == profile_) {
      cup_.setStopDelaySeconds(value);
    }
    written = store_.saveProfileStopDelay(profile, value) && written;
  } else {
    cup_.setScaleStopDelaySeconds(value);
    written = store_.saveScaleStopDelay(value);
  }
  publish();
  return written;
}
