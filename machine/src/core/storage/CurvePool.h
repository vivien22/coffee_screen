/*
  CurvePool: the curves in RAM on the ESP32 (the PSRAM): the one being recorded, and those of the last coffees that are not in their file yet. The recorder
  (control/CurveRecorderXiao.h) takes a place, the journal (JournalXiao.h) writes what waits and gives the place back.

  So a coffee starts at once even when the curve of the one before is not written: it is recorded in another place (decided by the owner 2026-12-29). A power
  cut meanwhile loses the curves that wait, not their lines. When every place waits (three starts without the second or so of rest a file takes, or a flash
  that refuses), the curve that waits since the longest is lost, never the new one.
*/

#pragma once
#include "CurveFile.h"

class CurvePool {
  public:
    static const uint8_t PLACES = 3;

    // The place of a curve that starts, at this date (0 = not known): the same one as long as nothing was made to wait. nullptr: no memory, there are no curves
    CurveInRam *toRecord(uint32_t startedAt);

    // The curve taken by toRecord() is over, its file is made: it waits
    void waits(const CurveInRam *curve);

    // The one that waits since the longest, nullptr when none does. turn: another number = another curve, even in the same place
    CurveInRam *toWrite(uint32_t &turn) const;
    void written(const CurveInRam *curve);

  private:
    struct Place {
      CurveInRam *curve = nullptr;
      uint32_t turn = 0;   // when it started to wait, 0: it does not
    };
    Place places_[PLACES];
    uint32_t turns_ = 0;
};

CurvePool &curvePool();
