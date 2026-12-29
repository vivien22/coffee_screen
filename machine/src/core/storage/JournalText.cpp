// JournalText.cpp: see JournalText.h

#include "JournalText.h"
#include "JournalFormat.h"
#include "../../hw/platform/Platform.h"
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO_STUB
static const char NEWLINE[] = "\n";     // as consolePrintln()
#else
static const char NEWLINE[] = "\r\n";
#endif

// The lists of a CURVE line, in their order: In, Out, then the series the record has, in its order (storage/Journal.h)
enum CurveColumn : uint8_t { COLUMN_HEADER, COLUMN_IN, COLUMN_OUT, COLUMN_SERIES, COLUMNS_END = COLUMN_SERIES + CURVE_SERIES };
static const char *const SERIES_LABELS[] = {" | pressure ", " | weight ", " | pump ", " | setpoint ", " | temp ", " | heat "};
static_assert(sizeof(SERIES_LABELS) / sizeof(SERIES_LABELS[0]) == CURVE_SERIES, "a label for every series");

void CurveText::begin(uint8_t sequence, uint16_t count, const uint8_t *samples, uint8_t flags) {
  sequence_ = sequence;
  count_ = count;
  samples_ = samples;
  flags_ = flags;
  column_ = COLUMN_HEADER;
  index_ = 0;
}

// "CURVE #12 500 ms 5 | in 0,32,... | out 0,4,... [| pressure ...] [| weight ...] [| pump ...] [| setpoint ...] [| temp ... | heat ...]" and the newline. The numbers: In and
// Out in tenths of ml, the pressure at the end of each sample in tenths of bar, the change of the weight during each sample in tenths
// of g, the level of the pump at the end of each sample in %, the setpoint of the pressure at the end of each sample in tenths of bar, the
// temperature at the end of each sample in TENTHS of C (0 = no reading), the power asked of the heater in %.
bool CurveText::next(char *piece, size_t size) {
  if (column_ == COLUMNS_END) {
    return false;
  }
  if (column_ == COLUMN_HEADER) {
    snprintf(piece, size, "CURVE #%u %lu ms %u | in ", (unsigned)sequence_, (unsigned long)CURVE_SAMPLE_MS, (unsigned)count_);
    column_ = COLUMN_IN;
    return true;
  }

  // The next number of the list
  if (index_ < count_) {
    int value;
    if (column_ < COLUMN_SERIES) {
      value = samples_[2 * index_ + (column_ - COLUMN_IN)];
    } else {
      const uint8_t series = (uint8_t)(column_ - COLUMN_SERIES);
      value = samples_[curveSeriesStart(count_, flags_, series) + index_];
      if (series == SERIES_WEIGHT) {
        value = (int8_t)value;   // it goes down too
      } else if (series == SERIES_TEMPERATURE && value != 0) {
        value = CURVE_TEMPERATURE_ZERO_C * 10 + value * 5;   // half degrees from 20 C, printed in tenths
      }
    }
    snprintf(piece, size, "%s%d", index_ > 0 ? "," : "", value);
    index_++;
    return true;
  }

  // The list is over: the label of the next one the record has, or the newline
  index_ = 0;
  column_++;
  if (column_ == COLUMN_OUT) {
    snprintf(piece, size, " | out ");
    return true;
  }
  while (column_ < COLUMNS_END && !(flags_ & CURVE_SERIES_FLAG[column_ - COLUMN_SERIES])) {
    column_++;
  }
  snprintf(piece, size, "%s", column_ < COLUMNS_END ? SERIES_LABELS[column_ - COLUMN_SERIES] : NEWLINE);
  return true;
}

// ---------------------------------------------------------------- The whole journal

void JournalText::begin(const Journal &journal) {
  journal_ = &journal;
  phase_ = HEADER;
}

void JournalText::stop() {
  phase_ = DONE;
  curveActive_ = false;
}

// The entry that had this age when the journal was asked. The journal is sent over many passes, and an extraction that ends meanwhile
// adds its line: every age then moves by one, and reading by the age of now would send an extraction twice and skip another. The line
// added is not sent: NEWSHOT follows it, and the host asks for the journal again.
bool JournalText::readAsAsked(uint8_t age, JournalEntry &entry) const {
  JournalEntry newest;
  if (!hadEntries_ || !journal_->read(0, newest)) {
    return false;
  }
  const uint16_t now = (uint16_t)(age + (uint8_t)(newest.sequence - newest_));   // (the numbers wrap around: the difference does not)
  return now < JOURNAL_COUNT && journal_->read((uint8_t)now, entry);
}

bool JournalText::next(char *piece, size_t size) {
  for (;;) {
    switch (phase_) {
      case HEADER:
        snprintf(piece, size, "JOURNAL%s", NEWLINE);
        phase_ = ENTRIES;
        age_ = 0;
        count_ = 0;
        {
          JournalEntry newest;
          hadEntries_ = journal_->read(0, newest);
          newest_ = newest.sequence;
        }
        return true;
      case ENTRIES:
        while (age_ < JOURNAL_COUNT) {
          JournalEntry entry;
          platformTrace(TRACE_JOURNAL_READ);
          if (readAsAsked(age_++, entry)) {   // (an empty slot: skipped)
            count_++;
            formatJournalEntry(entry, piece, size - sizeof(NEWLINE));
            strcat(piece, NEWLINE);
            return true;
          }
        }
        phase_ = CURVES;
        age_ = 0;
        curveActive_ = false;
        if (count_ == 0) {
          snprintf(piece, size, "(no extraction in the journal)%s", NEWLINE);
          return true;
        }
        break;
      case CURVES:
        // The curves of the last extractions, the last one first: the chain keeps as many as fit. Each one comes with its own flags
        // (weighed, pressure, pump), stored in its record.
        if (curveActive_ && curve_.next(piece, size)) {
          return true;
        }
        curveActive_ = false;
        if (age_ < JOURNAL_COUNT) {
          // ONE search of the chain per piece: an entry without a curve walks the whole chain in the data flash, and 30 of them in
          // one pass kept the loop 225 ms. Such an entry gives an empty piece: whoever takes the pieces counts the time
          // (SerialConsole::fillJournalOut()).
          JournalEntry entry;
          uint16_t count = 0;
          uint8_t flags = 0;
          platformTrace(TRACE_JOURNAL_READ);
          const JournalReading reading;
          if (!reading.ready()) {
            piece[0] = '\0';   // the same one is asked again by the next piece
            return true;
          }
          if (readAsAsked(age_, entry) && journal_->readCurve(entry.sequence, samples_, count, &flags)) {
            curve_.begin(entry.sequence, count, samples_, flags);
            curveActive_ = true;
          }
          age_++;
          if (!curveActive_) {
            piece[0] = '\0';
            return true;
          }
          break;
        }
        phase_ = END;
        break;
      case END:
        snprintf(piece, size, "END%s", NEWLINE);
        phase_ = DONE;
        return true;
      default:
        return false;
    }
  }
}
