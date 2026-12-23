// PastCoffees.cpp: see PastCoffees.h

#include "PastCoffees.h"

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
  if (next_ == READ_COFFEE) {
    readSelected();
  } else {
    readPrevious();
  }
  return true;
}

void PastCoffees::makeList(int16_t resultSequence) {
  uint8_t newestSequence = 0;
  count_ = journal_.listCoffees(PREVIOUS_COFFEE_MIN_SECONDS, addresses_, newestSequence);

  // From the rest screen, or from the result of an extraction that is not in the list (a false start, "Manual"): the first turn shows
  // the most recent coffee. From a result that IS the most recent one: the coffee before it.
  const bool fromFirst = overResult_ && count_ > 0 && newestSequence == resultSequence;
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
  if (!journal_.readCoffee(addresses_[selected_], line, tenths_, coffee_.curve.count)) {
    drop(selected_);
    return;
  }
  coffee_.grams = line.weighed;
  coffee_.volume = line.cup;
  coffee_.durationSeconds = line.duration;
  next_ = READ_PREVIOUS;
}

void PastCoffees::readPrevious() {
  coffee_.previous.count = 0;
  if (selected_ + 1 < count_) {
    JournalEntry line;
    if (!journal_.readCoffee(addresses_[selected_ + 1], line, previousTenths_, coffee_.previous.count)) {
      drop(selected_ + 1);   // the one before it is tried in the next pass
      return;
    }
  }
  coffee_.changes++;
  next_ = READ_NOTHING;
}

void PastCoffees::drop(uint8_t position) {
  count_--;
  for (uint8_t i = position; i < count_; i++) {
    addresses_[i] = addresses_[i + 1];
  }
  if (count_ == 0) {
    close();
  } else if (selected_ >= count_) {
    selected_ = count_ - 1;
    next_ = READ_COFFEE;
  }
}

void PastCoffees::show(PastCoffee &shown) const {
  shown = coffee_;
  shown.open = open_;
  shown.ready = ready();
  shown.curve.tenths = tenths_;
  shown.previous.tenths = coffee_.previous.count > 0 ? previousTenths_ : nullptr;
}
