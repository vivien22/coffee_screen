// CurvePool.cpp: see CurvePool.h

#include "CurvePool.h"

CurvePool &curvePool() {
  static CurvePool pool;
  return pool;
}

CurveInRam *CurvePool::toRecord(uint32_t startedAt) {
  Place *best = nullptr;
  for (Place &place : places_) {
    if (place.curve == nullptr) {
      place.curve = static_cast<CurveInRam *>(ps_malloc(sizeof(CurveInRam)));   // kept for ever
    }
    if (place.curve != nullptr && (best == nullptr || place.turn < best->turn)) {
      best = &place;   // one that is free (0), else the one that waits since the longest
    }
  }
  if (best == nullptr) {
    return nullptr;
  }
  best->turn = 0;
  best->curve->begin(startedAt);
  return best->curve;
}

void CurvePool::waits(const CurveInRam *curve) {
  for (Place &place : places_) {
    if (curve != nullptr && place.curve == curve) {
      place.turn = ++turns_;
    }
  }
}

CurveInRam *CurvePool::toWrite(uint32_t &turn) const {
  const Place *first = nullptr;
  for (const Place &place : places_) {
    if (place.turn != 0 && (first == nullptr || place.turn < first->turn)) {
      first = &place;
    }
  }
  turn = first != nullptr ? first->turn : 0;
  return first != nullptr ? first->curve : nullptr;
}

void CurvePool::written(const CurveInRam *curve) {
  for (Place &place : places_) {
    if (place.curve == curve) {
      place.turn = 0;
    }
  }
}
