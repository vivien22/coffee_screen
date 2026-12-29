/*
  JournalXiao: Journal.h on the ESP32: the last 50 coffees, a line each, and for every line the whole curve of its coffee (decided by the owner 2026-12-29).

  The lines are a ring in the zone /journal.bin (FlashZonesXiao.h): the next slot (1 byte), then the lines. The curve of the line in the slot 12 is the file
  /curve_12.bin (CurveFile.h): written over the one of the coffee that left this slot, so there are never more files than lines, a damaged one loses itself
  only, and nothing is ever searched nor cleaned. The mark in the file says which line it belongs to: a line whose curve was not written (a power cut) has
  none, rather than the one of an older coffee.

  A curve is written at rest, by stepCurve(): a piece of one block of the file system per pass under another name, then it is read back whole and takes its
  name at once. A power cut leaves the old file or the new one.

  The web server may be using LittleFS when the loop needs it (platform/xiao_s3/FileLock.h). The loop never waits: a line added then is in RAM and counts as one of
  the journal, its file is written later (FlashXiao.cpp), before any curve; a curve goes on in a next pass, and so does a reading (JournalReading).

  Shown to the task of the web server: curveOfLine(), and the files.
*/

#pragma once
#include <Arduino.h>
#include "../../hw/platform/xiao_s3/FileLock.h"
#include "CurvePool.h"
#include "FlashZonesXiao.h"
#include "JournalLine.h"

static const uint8_t JOURNAL_COUNT = 50;

// Around readCurve() and readCoffee(), by whoever calls them in the main loop: not ready(), nothing can be read in this pass, which does not mean that nothing is there
class JournalReading {
  public:
    bool ready() const { return files_.mine(); }

  private:
    const FileTry files_;
};

class Journal {
  public:
    // The lines: as in JournalR4.h
    struct Added {
      uint8_t sequence;
      bool written;
    };
    Added add(JournalEntry entry) const;
    void setLastCal(uint8_t cal) const;
    bool read(uint8_t age, JournalEntry &entry) const;

    // The curve of the newest line, which has this sequence, waits to be written; its place is the CurvePool's again once it is. nullptr: none was recorded.
    // (count: for the Nano R4, whose recorder does not know its end)
    void beginCurve(uint8_t sequence, CurveInRam *curve, uint16_t count, uint8_t flags);
    // The lines that are only in RAM, if any, then the next piece of the curve that waits since the longest, ONE write per call. In use by the web server: CURVE_MORE. Refused: the file is begun again by the next call, CURVE_TRIES times in
    // all, then that curve is given up (it is said on the console) so that a flash that cannot take it is not worn for nothing
    enum CurveStep : uint8_t { CURVE_WRITTEN = 0, CURVE_MORE, CURVE_REFUSED };
    CurveStep stepCurve();
    static const uint8_t CURVE_TRIES = 5;
    // Before a coffee starts: the lines that are only in RAM, tried once. Not the curves: the coffee is recorded in another place of the CurvePool. What waits is
    // written after it
    void flushCurve() { flashWriteLate(); }
    bool curvePending() const {
      if (flashLate()) {
        return true;
      }
      uint32_t turn;
      return curvePool().toWrite(turn) != nullptr;
    }

    // The curve of this coffee as the Nano R4 gives it, samples of CURVE_SAMPLE_MS (CurveFile.h, toSamples()). false: its file is missing or damaged
    bool readCurve(uint8_t sequence, uint8_t *samples, uint16_t &count, uint8_t *flags = nullptr) const;

    // The past coffees to show again, as in JournalR4.h, from the lines only; readCoffee() then says if the curve is there: one file read, some milliseconds
    uint8_t listCoffees(uint8_t minSeconds, uint8_t *sequences) const;
    bool readCoffee(uint8_t sequence, JournalEntry &line, uint8_t *tenths, uint8_t *setpoints, uint16_t &count, uint8_t *pumps = nullptr,
                    uint8_t *flags = nullptr) const;

    uint8_t curveCount() const;   // read by the tests only

  private:
    bool lineOf(uint8_t sequence, JournalEntry &line) const;
    bool keepFile(const CurveInRam &curve) const;

    uint32_t turn_ = 0;      // the curve being written (CurvePool::toWrite())
    size_t written_ = 0;     // of its bytes
    uint8_t pieces_ = 0;
    uint8_t tries_ = 0;
};

// ----- For any task: the file of the curve of a coffee -----
struct CurveName {
  char text[16];
};
CurveName curveFileName(uint8_t slot);

// At the start, by the main loop, before another task asks; add() keeps it up to date
void journalTellLines();
// The file of the coffee with this number, and the mark it must have. false: the journal has no such line
bool curveOfLine(uint8_t sequence, CurveName &name, uint32_t &mark);
// Reads the file of the coffee into bytes (CURVE_FILE_MAX) and checks it. It may be replaced during the reading: what came is then damaged, and it is read
// again. Returns its size, 0 without a good one
size_t readCurveOfLine(uint8_t sequence, uint8_t *bytes);
