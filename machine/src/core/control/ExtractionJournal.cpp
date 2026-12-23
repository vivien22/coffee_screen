// ExtractionJournal.cpp: see ExtractionJournal.h

#include "ExtractionJournal.h"
#include "../storage/Flash.h"

void ExtractionJournal::prepare() {
  previousRead_ = true;          // the result on the screen is over: nothing is read for it by the write() below, the pump waits
  if (writePending_) {
    write();                     // (the previous extraction is normally written long before)
    if (writePending_) {
      writePending_ = false;     // it could not be written, and the extraction that starts does not wait: that line is lost,
      tail_ = false;             // with its curve (it would go under the sequence of another line)
      recorder_.stop();
    }
  }
  if (tail_) {
    closeCurve();                // the curve still recorded ends here
  }
  journal_.flushCurve();         // the previous curve is in the EEPROM before its buffer is used again
}

void ExtractionJournal::start(uint32_t pressTime, uint8_t tempStart) {
  recorder_.begin(pressTime);    // the flow In and Out is recorded until the journal gets the extraction
  tempStart_ = tempStart;
  waiting_ = true;
  curveIsOfLast_ = true;
  previousCount_ = 0;            // another extraction, another previous one: looked for after its stop
  previousRead_ = false;
}

void ExtractionJournal::forget() {
  waiting_ = false;
  curveIsOfLast_ = false;
  previousCount_ = 0;
  recorder_.stop();
}

bool ExtractionJournal::readPrevious() {
  if (previousRead_ || !pressureCurve().makesLine()) {
    return false;
  }
  previousRead_ = true;
  if (!journal_.readLastPressures(PREVIOUS_COFFEE_MIN_SECONDS, previous_, previousCount_)) {
    previousCount_ = 0;
  }
  return true;
}

void ExtractionJournal::capture(const JournalEntry &entry) {
  entry_ = entry;
  entry_.sequence = 0;            // given by the journal
  entry_.tempStart = tempStart_;
  entry_.cal = 0;                 // set later if the cup weight is entered in CAL
  if (!JOURNAL_CURVE_TAIL) {
    recorder_.stop();             // the curve ends with the line, not when it is written
  }
  tail_ = recorder_.recording();
  waiting_ = false;
  writePending_ = true;
}

void ExtractionJournal::write() {
  readPrevious();                // before this extraction is in the journal itself: it would be its own previous one (normally read long before)
  sequence_ = journal_.add(entry_);
  if (flashWriteFailed()) {
    return;                      // not written: the line still waits (asked again by the StorageScheduler, the same slot and sequence)
  }
  writePending_ = false;
  changed_ = true;
  if (!tail_) {
    closeCurve();                // written by the next passes (stepCurve())
  }
}

void ExtractionJournal::closeCurve() {
  tail_ = false;
  changed_ = true;               // told again once the curve is in the flash
  recorder_.stop();
  recorder_.appendExtras(entry_.weighed, entry_.pressure, true, true, true);
  journal_.beginCurve(sequence_, recorder_.samples(), recorder_.count(), entry_.weighed, entry_.pressure, true, true, true);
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
