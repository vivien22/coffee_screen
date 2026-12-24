// journal_text: the coffees of a journal as the machine prints it (the answer to the letter j: what the bridge, the app and the captures of
// the repository hold), put back in the layout the firmware keeps them in (core/storage/Journal.h).
//
// The firmware writes that text and never reads it, so there is no reader of its own to use. Each curve read here is printed again by the
// firmware (CurveText) and must give the same line: a curve misread is refused, not replayed.

#pragma once
#include <string>
#include <vector>
#include "src/core/storage/Journal.h"

struct RecordedCoffee {
  JournalEntry entry;
  std::string line;               // as printed
  std::vector<uint8_t> samples;   // In and Out of each sample, then the series of the flags (curveSeriesStart())
  uint16_t count;
  uint8_t flags;                  // CURVE_FLAG_...

  // One value of a sample; 0 when the curve has not that series
  int value(uint8_t series, uint16_t sample) const {
    return (flags & CURVE_SERIES_FLAG[series]) ? samples[curveSeriesStart(count, flags, series) + sample] : 0;
  }
};

// The coffees that have a curve, in the order of the text. `refused` counts the curves that are cut, damaged or of another period.
std::vector<RecordedCoffee> readJournalText(const std::string &text, int &refused);
