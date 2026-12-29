/*
  JournalR4: Journal.h on the Nano R4: the last JOURNAL_COUNT (49) AUTO extractions, kept in the EEPROM (a ring: the oldest one is overwritten). One entry per
  extraction, written when its values are final: how it ended and why, the volumes counted by the flow sensors, the final volume,
  the loss, the delay of the stop, the temperatures and the settings it used. The weight of the cup entered in the CAL parameter
  is added to the entry afterwards (setLastCal), only if it was changed: otherwise the field stays 0. The MANUAL extractions are not kept. It is read
  over the USB serial line: the machine answers the letter j (console/SerialConsole.cpp). Nothing else in the machine shows or uses it.

  In the data flash (storage/FlashMap.h has the whole map, docs/flash_map.html its picture):
    22 .. 23              the address of the newest curve (uint16, the head of the chain)  CURVE_HEAD_ADDRESS
    24                    next slot of the journal (1 byte)                    JOURNAL_ADDRESS
    25 .. 1004            JOURNAL_COUNT (49) entries of 20 bytes (the first block: one operation per entry)
    1152 .. 8063          the curves (CURVE_ADDRESS .. CURVE_AREA_END): records of variable length one after the other, see below
  The curves (asked by the user 2026-12-06: everything of every curve kept, as many curves as fit): each curve is a RECORD, written just after the previous one; when it does not fit before the end of the
  area the next one starts again at its beginning, over the oldest ones. A record = a header of CURVE_HEADER_SIZE bytes (sequence of the
  entry, number of samples, flags weighed / pressure, the address of the previous record, CRC-8 of all of it and of the data), then the
  data: In and Out of each sample, then the pressure of each sample (flag pressure), then the weight of each sample (flag weighed), then
  the level of the pump of each sample (flag pump), then the setpoint of the pressure of each sample
  (flag setpoint, tenths of bar, 0 outside a phase that regulates the pressure), then the temperature of each
  sample (curveTemperatureByte()) and then the power asked of the heater in % (flag heat for both). A flag says what a record holds: the first curves have fewer. So a sample is 6 bytes, plus 1 with the pressure and 1 with
  the weight. A short extraction takes less room: 30 s is 366 bytes (18 such curves fit in the 6912 bytes of the area), 30 s weighed with
  the pressure 486 (14), the longest one (90 s, everything) 1446 (4).
  The chain is read backwards from the head (CURVE_HEAD_ADDRESS, written once the record is complete): a record overwritten, cut by a
  power failure or of an older layout is not shown (its checksum, its place or its number does not match), and a damaged header ends the
  chain: a curve is either whole or absent, never misread. A damaged newest record loses the history of the curves (not the entries).

  The data flash is erased and programmed one block of 1 KB at a time (storage/Flash.h): an entry and the next slot are ONE block
  operation, a curve is two to four (the parts of the record in the blocks after the one of its header first, one block at a time, the
  block of the header next, then the head, which is in the first block).
  The curve is written by stepCurve(), one block operation per call, so that the loop of the machine never waits for more than one.
*/

#pragma once
#include <Arduino.h>
#include "Flash.h"
#include "FlashMap.h"
#include "JournalLine.h"

static const uint8_t JOURNAL_COUNT = 49;
static const uint8_t CURVE_HEADER_SIZE = 6;                    // sequence, number of samples, flags, previous record (2), checksum
// The most block operations one curve takes: the blocks its record can touch (3: it starts anywhere in the first one), then the head
static const uint8_t CURVE_PARTS_MAX = (CURVE_HEADER_SIZE + CURVE_BYTES - 2) / FLASH_BLOCK_BYTES + 2 + 1;
static const uint16_t CURVE_NONE = 0xFFFF;                     // no previous record (or a blank head)
static_assert(JOURNAL_ADDRESS + 1 + JOURNAL_COUNT * (int)sizeof(JournalEntry) <= JOURNAL_AREA_END, "the entries must stay in the first block of the data flash");
static_assert(CURVE_AREA_END <= 8192 && CURVE_ADDRESS + CURVE_HEADER_SIZE + CURVE_BYTES <= CURVE_AREA_END, "the curves must fit");

// Around readCurve() and readCoffee(): for the ESP32, where the web server may be using the files (JournalXiao.h). Nobody else reads the data flash here
struct JournalReading {
  bool ready() const { return true; }
};

class Journal {
  public:
    // Writes an entry (the sequence is given here): the next slot of the ring. Not written: the ring has not moved, the same entry asked
    // again gets the same slot and the same sequence.
    struct Added {
      uint8_t sequence;
      bool written;
    };
    Added add(JournalEntry entry) const;

    // The cup weight entered in CAL (validated, changed) goes to the last entry: the extraction CAL was offered for.
    void setLastCal(uint8_t cal) const;

    // age 0 = the last extraction, 1 = the one before... Returns false if there is none.
    bool read(uint8_t age, JournalEntry &entry) const;

    // ----- The curves -----
    // The curve of the extraction whose entry has this sequence number (count samples, see FlowRecorder: In and Out of each, then the
    // series of the flags) goes after the newest one. samples must stay as it is until
    // stepCurve() has returned CURVE_WRITTEN (or flushCurve() was called). Nothing is written here: stepCurve() does it.
    void beginCurve(uint8_t sequence, const uint8_t *samples, uint16_t count, uint8_t flags = 0);
    // Writes the next part: ONE block operation of the data flash (the parts of the record in the blocks after the one of its header,
    // one per call, then the block of its header, then the head when it is in another block). Not 0 while there is more to write: a
    // part that could not be written (storage/Flash.h) is still the next one.
    enum CurveStep : uint8_t { CURVE_WRITTEN = 0, CURVE_MORE, CURVE_REFUSED };
    CurveStep stepCurve();
    // Writes what remains, at once (before the samples are needed for another curve): one try per part, and what could not be
    // written by then is dropped (the extraction that starts does not wait, and its curve takes the buffer)
    void flushCurve() { for (uint8_t part = 0; part < CURVE_PARTS_MAX && stepCurve() != CURVE_WRITTEN; part++) {} stage_ = STAGE_NONE; }
    bool curvePending() const { return stage_ != STAGE_NONE; }

    // The curve of the extraction with this sequence number, into samples (CURVE_BYTES bytes), with its flags. Returns false if the chain
    // does not hold it (overwritten by newer ones, never written, damaged).
    bool readCurve(uint8_t sequence, uint8_t *samples, uint16_t &count, uint8_t *flags = nullptr) const;

    // The past coffees that can be shown again, those with a pressure whose line says that they went to their end (wentToItsEnd()) in
    // minSeconds or more, the newest first. Their sequence numbers for readCoffee(), into sequences (JOURNAL_COUNT places); returns how
    // many. Reads only, but a lot of bytes one by one (the headers, the lines, the newest record whole): some tens of milliseconds on the
    // board, never with the pump on.
    uint8_t listCoffees(uint8_t minSeconds, uint8_t *sequences) const;
    // One of them: its line, its pressures and their setpoints (CURVE_SAMPLES bytes each; the setpoints are all 0 in a coffee without
    // any, as in a curve of before they were recorded); if asked, the levels of its pump in the same way, and the flags of its curve, which say
    // what it holds. Returns false if it can no longer be shown: damaged, overwritten since the
    // list was made (its line or its curve), or without any pressure (the list does not read them). About 30 ms at most on the board.
    bool readCoffee(uint8_t sequence, JournalEntry &line, uint8_t *tenths, uint8_t *setpoints, uint16_t &count, uint8_t *pumps = nullptr,
                    uint8_t *flags = nullptr) const;

    // The number of curves the chain holds now (the console, the tests)
    uint8_t curveCount() const;   // read by the tests only

  private:
    enum Stage : uint8_t { STAGE_NONE, STAGE_NEXT_BLOCKS, STAGE_FIRST_BLOCK, STAGE_HEAD };
    Stage stage_ = STAGE_NONE;
    int address_ = 0;                       // of the record
    uint8_t header_[CURVE_HEADER_SIZE] = {};
    const uint8_t *samples_ = nullptr;
    uint16_t bytes_ = 0;                    // of the data
    int boundary_ = 0;                      // the first address of the next block after the header
    int nextPart_ = 0;                      // STAGE_NEXT_BLOCKS: the block to write now, from boundary_ up
    uint8_t head_[2] = {};                  // the new head (address_, little endian), written last
    bool writePart(int from, int to, bool withHead) const;   // the bytes of the record between these addresses (and the head); false: not written
};
