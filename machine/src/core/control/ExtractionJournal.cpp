// ExtractionJournal.cpp: see ExtractionJournal.h

#include "ExtractionJournal.h"
#include <stdio.h>
#include "../../hw/platform/ConsoleOut.h"

void ExtractionJournal::prepare() {
  if (writePending_) {
    write();                     // (the previous extraction is normally written long before)
  }
  journal_.flushCurve();         // the previous curve is in the EEPROM before its buffer is used again
  if (samplesOpen_) {
    consoleStart(false);         // the short wait, as for TARE: the pump is about to start
    tellSamplesOver();           // before the first sample of the extraction that starts
  }
  writePending_ = false;         // if it could not be written, the extraction that starts does not wait: that line is lost, with its curve
}

void ExtractionJournal::start(uint32_t pressTime, uint8_t tempStart) {
  recorder_.begin(pressTime);    // the flow In and Out is recorded until the journal gets the extraction
  samples_.begin(pressTime);
  tempStart_ = tempStart;
  waiting_ = true;
  curveIsOfLast_ = true;
  lastIsKept_ = true;
}

void ExtractionJournal::startUnkept(uint32_t pressTime) {
  recorder_.begin(pressTime);
  waiting_ = false;              // no line will come
  curveIsOfLast_ = true;
  lastIsKept_ = false;
}

void ExtractionJournal::forget() {
  waiting_ = false;
  curveIsOfLast_ = false;
  lastIsKept_ = false;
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
  samplesOpen_ = true;
}

void ExtractionJournal::tellSamplesOver() {
  if (!samplesOpen_) {
    return;   // the journal changed for another reason (CAL)
  }
  samplesOpen_ = false;
  char line[12] = "S DROP";
  if (wentToItsEnd(entry_) && !writePending_) {   // (still pending: a line that could not be written has no number)
    snprintf(line, sizeof(line), "S END %u", (unsigned)sequence_);
  }
  consolePrintWholeLine(line);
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
