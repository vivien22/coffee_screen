// PastCoffees.cpp: see PastCoffees.h

#include "PastCoffees.h"
#include "VerdictRule.h"

void PastCoffees::turn(int16_t older, bool overResult, uint32_t now) {
  turnedAt_ = now;
  if (!open_) {
    if (older <= 0) {
      return;
    }
    open_ = true;
    next_ = READ_LIST;
    overResult_ = overResult;
    turned_ = 0;
  }

  if (next_ == READ_LIST) {   // where the turns lead is known with the list
    turned_ = constrain(turned_ + older, -JOURNAL_COUNT, JOURNAL_COUNT);
    if (turned_ <= 0) {
      close();
    }
    return;
  }

  const int16_t wanted = selected_ + older;
  if (wanted < 0) {
    close();   // past the most recent one: back to the rest screen
    return;
  }
  const uint8_t selected = (uint8_t)min(wanted, (int16_t)(count_ - 1));
  if (selected != selected_) {
    selected_ = selected;
    next_ = READ_COFFEE;
  }
}

bool PastCoffees::step(uint32_t now, int16_t resultSequence) {
  if (!open_ || next_ == READ_NOTHING) {
    return false;
  }
  if (next_ == READ_LIST) {
    makeList(resultSequence);
    return true;
  }
  if ((uint32_t)(now - turnedAt_) < PAST_COFFEE_SETTLE_MS) {
    return false;   // the user is still turning
  }
  const JournalReading reading;
  if (!reading.ready()) {
    return false;   // in the next pass: a coffee that cannot be read now is not one that is gone
  }
  readSelected();
  return true;
}

void PastCoffees::makeList(int16_t resultSequence) {
  count_ = journal_.listCoffees(PAST_COFFEE_MIN_SECONDS, sequences_);

  // From the rest screen, or from the result of an extraction that is not in the list (stopped by hand, "Manual"): the first turn
  // shows the most recent coffee. From a result that IS the most recent one: the coffee before it.
  const bool fromFirst = overResult_ && count_ > 0 && sequences_[0] == resultSequence;
  const int16_t wanted = fromFirst ? turned_ : (int16_t)(turned_ - 1);
  const int16_t oldest = (int16_t)count_ - 1;
  selected_ = (uint8_t)max(min(wanted, oldest), (int16_t)0);

  if (count_ == 0 || (fromFirst && selected_ == 0)) {
    close();   // nothing to show, or nothing before the result: the screen stays as it is
    return;
  }
  next_ = READ_COFFEE;
}

void PastCoffees::readSelected() {
  JournalEntry line;
  uint8_t pumps[CURVE_SAMPLES];   // for the verdict only: not kept
  uint8_t flags = 0;
  coffee_.curve.version = newCurveVersion();   // the buffers are written over, even by a reading that fails
  coffee_.curve.recording = coffee_.curve.version;
  if (!journal_.readCoffee(sequences_[selected_], line, tenths_, setpoints_, coffee_.curve.count, pumps, &flags)) {
    dropSelected();   // the one before it is tried in the next pass
    return;
  }
  coffee_.curve.total = coffee_.curve.count;   // whole: nothing is still to come
  coffee_.number = line.sequence;
  coffee_.profile = line.profile;
  coffee_.name = journalKeptName(line);
  coffee_.grams = line.weighed;
  coffee_.endedOnTime = coffeeEndedOnTime(line.reason, line.phase);
  coffee_.volumeTenths = line.cupTenths;
  coffee_.durationSeconds = line.duration;
  const bool judged = (flags & CURVE_FLAG_PUMP) && (flags & CURVE_FLAG_SETPOINT);   // (as the page: a curve of before they were kept has no verdict)
  coffee_.verdict = judged ? verdictOf(line, tenths_, setpoints_, pumps, coffee_.curve.count) : Verdict();
  coffee_.changes++;
  next_ = READ_NOTHING;
}

void PastCoffees::dropSelected() {
  count_--;
  for (uint8_t i = selected_; i < count_; i++) {
    sequences_[i] = sequences_[i + 1];
  }
  if (count_ == 0) {
    close();
  } else if (selected_ >= count_) {
    selected_ = count_ - 1;
  }
}

void PastCoffees::show(PastCoffee &shown) const {
  shown = coffee_;
  shown.open = open_;
  shown.ready = ready();
  shown.curve.tenths = tenths_;
  shown.curve.setpoints = setpoints_;
}
