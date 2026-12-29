// ExtractionJournal.cpp: see ExtractionJournal.h

#include "ExtractionJournal.h"
#include "VerdictRule.h"

void ExtractionJournal::prepare() {
  if (writePending_) {
    write();                     // (the previous extraction is normally written long before; on the ESP32 it never waits for the web server: JournalXiao.h)
  }
  journal_.flushCurve();         // (the Nano R4: the previous curve is in the EEPROM before its buffer is used again. The ESP32: a line still in RAM)
  tellSamplesOver(false);        // before the first sample of the extraction that starts; the pump is about to start, as for the tare
  writePending_ = false;         // if it could not be written, the extraction that starts does not wait: that line is lost, with its curve
}

void ExtractionJournal::start(uint32_t pressTime, uint8_t tempStart) {
  begin(pressTime);              // the flow In and Out is recorded until the journal gets the extraction
  samples_.begin(pressTime);
  tempStart_ = tempStart;
  waiting_ = true;
  last_ = LAST_KEPT;
}

void ExtractionJournal::startUnkept(uint32_t pressTime) {
  begin(pressTime);
  waiting_ = false;              // no line will come
  last_ = LAST_SCREEN_ONLY;
}

void ExtractionJournal::forget() {
  waiting_ = false;
  last_ = LAST_NONE;
  verdict_ = Verdict();
  recorder_.stop();
}

void ExtractionJournal::capture(const JournalEntry &entry) {
  entry_ = entry;
  entry_.sequence = 0;            // given by the journal
  entry_.tempStart = tempStart_;
  entry_.cal = 0;                 // set later if the cup weight is entered in CAL
  recorder_.stop();               // the curve ends with the line, not when it is written
  verdict_ = verdictOf(entry_, recorder_.pressures(), recorder_.setpoints(), recorder_.pumps(), recorder_.count());   // (before write() moves the values)
  waiting_ = false;
  writePending_ = true;
  samplesOpen_ = true;
}

void ExtractionJournal::tellSamplesOver(bool idle) {
  if (!samplesOpen_) {
    return;   // the journal changed for another reason (CAL)
  }
  samplesOpen_ = false;
  const bool kept = wentToItsEnd(entry_) && !writePending_;   // (still pending: a line that could not be written has no number)
  events_.samplesOver(kept, sequence_, idle);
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
