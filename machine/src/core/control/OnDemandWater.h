/*
  OnDemandWater: the amounts of the flush and of the warm up of the cup, the two things that send water without being an
  extraction. The sequencer (ExtractionController) runs them as states of its own (FLUSHING, WARMING: the pump, the valve, the
  no-flow safety, the stop); here is what they count:

    - the flush ends on its TIME; the water it sends is shown while it runs, and counts for nothing afterwards;
    - the warm up ends on its WATER (In - Out, no loss removed), a little before it as an extraction does (the water of the stop
      fills the rest);
    - a warm up that replaces a flush GOES ON from it: the water of the flush is part of the warm up, and its progress goes on from
      the part of the arc the flush had drawn (no jump back, no restart).

  Pure logic (no Arduino): the water and the times are given by the sequencer (test/test_on_demand_water.cpp).
*/

#pragma once
#include <stdint.h>

class OnDemandWater {
  public:
    // A new extraction (or a warm up, before beginWarm()): nothing is carried from a flush
    void newExtraction() {
      carriedMl_ = carriedArc_ = 0.0f;
    }

    // ----- The flush
    // waterMl: the water counted now (In - Out). Not a reset of the counters: the values of the last extraction are kept
    void beginFlush(uint16_t seconds, float waterMl) {
      flushSeconds_ = seconds;
      flushStartWaterMl_ = waterMl;
    }
    uint16_t flushSeconds() const { return flushSeconds_; }
    // The water the flush has sent so far
    float flushedMl(float waterMl) const {
      const float sent = waterMl - flushStartWaterMl_;
      return sent > 0.0f ? sent : 0.0f;
    }
    // How far the flush is (its time), 0 to 1
    float flushProgress(uint32_t phaseMs) const {
      return flushSeconds_ > 0 ? unit(phaseMs / (flushSeconds_ * 1000.0f)) : 0.0f;
    }

    // ----- The warm up
    // flushedMl, flushedPart: the water and the progress of the flush it replaces (0, 0 when it starts from rest)
    void beginWarm(uint16_t ml, float flushedMl, float flushedPart) {
      warmMl_ = ml;
      carriedMl_ = flushedMl;
      carriedArc_ = flushedPart;
    }
    // The water of the flush it replaced, 0 without (also after an extraction: see newExtraction())
    float carriedMl() const { return carriedMl_; }
    // The water of the warm up so far, the part of a flush and the water of the stop (anticipation) included: what ends it, what its
    // ring shows and what WaterEnd predicts from
    float warmedMl(float cupLiveMl, float anticipationMl) const { return carriedMl_ + cupLiveMl + anticipationMl; }
    bool warmDone(float warmedMl) const { return warmedMl >= (float)warmMl_; }
    float warmLeftMl(float warmedMl) const {
      const float left = (float)warmMl_ - warmedMl;
      return left > 0.0f ? left : 0.0f;
    }
    // How far the warm up is (its water), 0 to 1. After a flush the arc goes on from where it was: the rest of the ring is the rest
    // of the water
    float warmProgress(float warmedMl) const {
      if (warmMl_ == 0) {
        return 0.0f;
      }
      float done = warmedMl / (float)warmMl_;
      const float start = carriedMl_ / (float)warmMl_;
      if (carriedArc_ > 0.0f && start < 1.0f) {
        const float over = done - start;
        const float rest = (over > 0.0f ? over : 0.0f) / (1.0f - start);
        done = carriedArc_ + rest * (1.0f - carriedArc_);
      }
      return unit(done);
    }

  private:
    static float unit(float part) { return part < 0.0f ? 0.0f : (part > 1.0f ? 1.0f : part); }

    uint16_t flushSeconds_ = 0;        // the time of the flush in progress
    float flushStartWaterMl_ = 0.0f;   // the water counted when it started
    uint16_t warmMl_ = 0;              // the water of the warm up in progress
    float carriedMl_ = 0.0f;           // water of the flush the warm up replaced
    float carriedArc_ = 0.0f;          // progress of that flush (its time), 0 to 1
};
