/*
  JournalText: the text of the journal, the answer to the command j, made piece by piece: "JOURNAL", one line per extraction, the last one
  first (JournalFormat.h), one "CURVE" line per extraction that has its curve, "END". tools/journal/journal_view.py,
  web/journal_viewer.html, the bridge and the app read it: do not change it on one side only.

  It only makes the text. Whoever sends it takes the pieces at its pace and keeps what its reader has not taken yet: the serial console
  (console/SerialConsole.h, a little in each pass), and the web server on the ESP32. Two of them can be under way at once.
*/

#pragma once
#include <Arduino.h>
#include "Journal.h"

// The text of one CURVE line, given piece by piece (a label, or one number with its comma): the journal is sent by pieces over several
// passes, and SerialConsole::printCurve() uses it too, so both give the same text
class CurveText {
  public:
    void begin(uint8_t sequence, uint16_t count, const uint8_t *samples, uint8_t flags);
    // The next piece of the line, its newline the last one; false once the line is over
    bool next(char *piece, size_t size);

  private:
    uint8_t sequence_ = 0;
    uint16_t count_ = 0;
    const uint8_t *samples_ = nullptr;
    uint8_t flags_ = 0;       // CURVE_FLAG_...
    uint8_t column_ = 0;      // the list being written (CurveColumn), and its next sample
    uint16_t index_ = 0;
};

class JournalText {
  public:
    // From the first line again: the journal as it is when the first piece is asked. The line of an extraction that ends meanwhile is not in it.
    void begin(const Journal &journal);

    // The next piece, a line or a part of one (each line with its newline), always ended by a 0. It can be empty: an entry without a curve costs a
    // search, and there is ONE per piece. false once the text is over. PIECE_SIZE bytes hold the longest one.
    static const size_t PIECE_SIZE = 200;
    bool next(char *piece, size_t size);

    // The rest is not wanted
    void stop();

    bool over() const { return phase_ == DONE; }   // every piece was given (or begin() was never called)

  private:
    enum Phase : uint8_t { DONE, HEADER, ENTRIES, CURVES, END };
    bool readAsAsked(uint8_t age, JournalEntry &entry) const;

    const Journal *journal_ = nullptr;
    Phase phase_ = DONE;
    uint8_t age_ = 0;
    uint8_t count_ = 0;
    bool hadEntries_ = false;   // the journal held an extraction when it was asked...
    uint8_t newest_ = 0;        // ...and the number of the last one then: what is sent is the journal of that moment
    CurveText curve_;
    bool curveActive_ = false;
    uint8_t samples_[CURVE_BYTES] = {};   // the curve being written
};
