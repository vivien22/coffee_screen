// ExtractionJournal.cpp: see ExtractionJournal.h

#include "ExtractionJournal.h"

void ExtractionJournal::prepare() {
  if (writePending_) {
    write();                     // (the previous extraction is normally written long before)
    writePending_ = false;       // if it could not be, the extraction that starts does not wait: that line is lost, with its curve
  }
  journal_.flushCurve();         // the previous curve is in the EEPROM before its buffer is used again
}

void ExtractionJournal::start(uint32_t pressTime, uint8_t tempStart) {
  recorder_.begin(pressTime);    // the flow In and Out is recorded until the journal gets the extraction
  tempStart_ = tempStart;
  waiting_ = true;
  curveIsOfLast_ = true;
}

void ExtractionJournal::forget() {
  waiting_ = false;
  curveIsOfLast_ = false;
  recorder_.stop();
}

void ExtractionJournal::capture(const JournalEntry &entry) {
  entry_ = entry;
  entry_.sequence = 0;            // given by the journal
  entry_.tempStart = tempStart_;
  entry_.cal = 0;                 // set later if the cup weight is entered in CAL
  recorder_.stop();               // the curve ends with the line, not when it is written
  waiting_ = false;
  writePending_ = true;
}

bool ExtractionJournal::write() {
  const Journal::Added added = journal_.add(entry_);
  sequence_ = added.sequence;
  if (!added.written) {
    return false;                // not written: the line still waits (asked again by the StorageScheduler, the same slot and sequence)
  }
  writePending_ = false;
  changed_ = true;

  // Its curve is written by the next passes (stepCurve())
  const uint8_t flags = (uint8_t)((entry_.weighed ? CURVE_FLAG_WEIGHED : 0) | (entry_.pressure ? CURVE_FLAG_PRESSURE : 0) |
                                  CURVE_FLAG_PUMP | CURVE_FLAG_SETPOINT | CURVE_FLAG_HEAT);
  recorder_.appendExtras(flags);
  journal_.beginCurve(sequence_, recorder_.samples(), recorder_.count(), flags);
  return true;
}

void ExtractionJournal::setLastCal(uint8_t weight) {
  if (writePending_) {
    write();   // the line has to be in the journal to receive the weight (no extraction is going on here)
  }
  if (writePending_) {
    entry_.cal = weight;   // the line could not be written: the weight goes with it when it is
    return;
  }
  journal_.setLastCal(weight);
  changed_ = true;
}
