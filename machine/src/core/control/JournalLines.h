/*
  JournalLines: the two places that make a line of the journal (storage/Journal.h), side by side, so that what a line holds is read
  in one file. Pure functions: the machine gives the values, nothing is read from a module here.

  The sequence, the temperature at the start and the cal field are not set here: the journal sets them (ExtractionJournal::capture()).
  The values of the two lines differ on purpose: the overpressure line says what stopped and keeps no curve, so its profile, pressure,
  volumes, cup, delay100 and slowPass are 0.
*/

#pragma once
#include <Arduino.h>
#include "../storage/Journal.h"
#include "../../common/model/Settings.h"

// The settings an extraction started with, as its line gives them. Kept at the start: the line is made some seconds after the stop
// (STOP_SETTLE_MS, SCALE_SETTLE_MS), and the settings can be changed meanwhile for the next one.
struct StartSettings {
  uint8_t target = 0;        // ml
  uint8_t preinfusion = 0;   // ml (PREINFUSION_AUTO: "Auto"), 0 for a profile that does not take the one of the menu
  uint8_t wait = 0;          // s

  StartSettings() {}
  explicit StartSettings(const Settings &settings) :
    target((uint8_t)settings.volume), preinfusion((uint8_t)settings.usedPreinfusion()), wait((uint8_t)settings.usedWait()) {}
};

// What the line of an extraction that ended the usual way is made of
struct ExtractionLineValues {
  uint8_t reason;          // EndReason
  bool weighed;            // started on the weight of the scale
  uint8_t phase;           // ExtractionState it ended in
  uint8_t profileSlot;     // ShotProfile::slot
  bool pressureRead;       // the transducer was read
  uint8_t durationSeconds;
  float inMl, outMl;       // the water counted by the sensors
  float lossMl;
  uint16_t cupTenths;      // the final volume, or the weight of a weighed one
  float stopDelaySeconds;  // the learned delay of the stop
  uint8_t tempEnd;         // the temperature shown now
  uint32_t slowPassUs;     // the longest pass with the pump running
};

inline JournalEntry extractionLine(const StartSettings &started, const ExtractionLineValues &v) {
  JournalEntry entry = {};   // the sequence, the temperature at the start and the weight are set by the journal
  entry.reason = v.reason;
  entry.weighed = v.weighed;
  entry.phase = v.phase;
  entry.target = started.target;
  entry.preinfusion = started.preinfusion;
  entry.wait = started.wait;
  entry.profile = v.profileSlot;
  entry.pressure = v.pressureRead;
  entry.duration = v.durationSeconds;   // 120 s at most (DURATION_MAX)
  entry.inTenths = (uint16_t)(v.inMl * 10.0f + 0.5f);
  entry.outTenths = (uint16_t)(v.outMl * 10.0f + 0.5f);
  entry.loss = (uint8_t)constrain(v.lossMl + 0.5f, 0.0f, 255.0f);
  entry.cupTenths = v.cupTenths;
  // One byte: 2.55 s at most. The delay of the flow never gets there (STOP_DELAY_MAX_S), the one of the scale can
  // (SCALE_STOP_DELAY_MAX_S): bounded, a cast alone would wrap it (3.00 s read as 0.44)
  entry.delay100 = (uint8_t)constrain(v.stopDelaySeconds * 100.0f + 0.5f, 0.0f, 255.0f);
  entry.tempEnd = v.tempEnd;
  const uint32_t slowSteps = v.slowPassUs / (SLOW_PASS_STEP_MS * 1000UL);
  entry.slowPass = (uint8_t)(slowSteps < SLOW_PASS_MAX_STEPS ? slowSteps : SLOW_PASS_MAX_STEPS);   // (6 bits)
  return entry;
}

// The line of an overpressure stop that no AUTO extraction records (MANUAL, flush, warm up, cooldown, nothing running): the phase it
// stopped in, the settings in use, no curve worth keeping
inline JournalEntry overpressureLine(const Settings &settings, uint8_t stoppedPhase, uint8_t durationSeconds, float lossMl,
                                     uint8_t temperature) {
  JournalEntry entry = {};
  entry.reason = END_OVERPRESSURE;
  entry.weighed = 0;
  entry.phase = stoppedPhase;
  entry.target = settings.volume;
  entry.preinfusion = settings.usedPreinfusion();
  entry.wait = settings.usedWait();
  entry.profile = 0;
  entry.pressure = 0;   // no curve worth keeping: the line says what stopped
  entry.duration = durationSeconds;
  entry.inTenths = 0;
  entry.outTenths = 0;
  entry.loss = (uint8_t)constrain(lossMl + 0.5f, 0.0f, 255.0f);
  entry.cupTenths = 0;
  entry.delay100 = 0;
  entry.tempEnd = temperature;
  entry.slowPass = 0;
  return entry;
}
