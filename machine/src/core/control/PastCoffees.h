/*
  PastCoffees: the coffees of the journal that the user looks at again at rest, one after the other (asked by the user 2026-12-23).

      turns of the encoder ──> turn() ──> which coffee
      a pass at rest       ──> step() ──> ONE reading of the data flash ──> show() ──> the snapshot (model/PastCoffee.h)

  The list holds the curves of the journal with a pressure, whose line says PAST_COFFEE_MIN_SECONDS or more and that the coffee went
  to its end (Journal.h, wentToItsEnd()): one stopped by hand or by an error is not a coffee to compare the next one with. It is made when
  the user starts to look (the sequence numbers only), so a turn never searches: it moves in the list. The coffees are read one at a time, when
  they are selected.

  A reading takes some tens of milliseconds: there is one per pass at most, never with the pump on (the machine calls step() at rest
  only), and none until the turns have paused PAST_COFFEE_SETTLE_MS: quick turns read the coffee they end on, not those they pass.

  It never writes. A coffee that turns out to be unreadable (damaged, without any pressure, or no longer in the journal) leaves the
  list, and the next older one takes its place.
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/PastCoffee.h"
#include "../storage/Journal.h"

class PastCoffees {
  public:
    explicit PastCoffees(const Journal &journal) : journal_(journal) {}

    // A turn of the encoder: older = how many coffees further back (negative: towards the most recent). The first one starts to look, if it
    // goes back. overResult: it was made over the result of the last extraction, which is then the first place of the list if it is
    // in it. Going past the most recent one ends it.
    void turn(int16_t older, bool overResult, uint32_t now);
    void close() { open_ = false; }

    // A pass at rest, with nothing left to write in the journal. resultSequence: the number of the line of the last extraction, NO_LINE for
    // none. Returns true if it has read the data flash.
    static const int16_t NO_LINE = -1;
    bool step(uint32_t now, int16_t resultSequence);

    bool isOpen() const { return open_; }
    bool ready() const { return open_ && next_ == READ_NOTHING; }
    void show(PastCoffee &shown) const;

  private:
    // What is read next
    enum Reading : uint8_t { READ_LIST, READ_COFFEE, READ_NOTHING };

    void makeList(int16_t resultSequence);
    void readSelected();
    void dropSelected();   // a coffee that cannot be read leaves the list

    const Journal &journal_;
    bool open_ = false;
    Reading next_ = READ_LIST;
    bool overResult_ = false;
    int16_t turned_ = 0;           // the turns made before the list is known
    uint32_t turnedAt_ = 0;

    uint8_t sequences_[JOURNAL_COUNT] = {};   // the numbers of their lines, the newest first
    uint8_t count_ = 0;
    uint8_t selected_ = 0;

    PastCoffee coffee_;            // the one selected (its curve: see show())
    uint8_t tenths_[CURVE_SAMPLES] = {};
    uint8_t setpoints_[CURVE_SAMPLES] = {};
};
