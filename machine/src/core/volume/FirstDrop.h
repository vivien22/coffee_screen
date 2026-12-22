/*
  FirstDrop: when the first drop falls in the cup, without the scale (asked by the user 2026-12-19, after the study of
  tools/first_drop/compte_rendu.md). Pure logic: no sensor, no clock of its own (tested by test/test_first_drop.cpp).

  What the study found on 11 weighed coffees (Adaptive): the first drop comes a fairly constant DELAY after the pressure reached 1 bar
  (standard deviation 1.7 s, learned on the other coffees), far better than a volume pumped since then (6 to 7 ml) or than the
  conductance of the puck (5.8 s). So the drop is "1 bar, then the learned delay", and what is measured is the water pumped (In - Out)
  between 1 bar and that moment: it changes from one coffee to the next with the grind and the dose, and it is the part of the
  count from 1 bar (FlowVolume.h, barloss) that a constant loss cannot follow.

  How the cup uses it (FlowVolume::pressureOffsetMl()): the count from 1 bar less barloss stays as it is; once the drop is reached, the
  difference between the TYPICAL water of that interval (learned) and the water of THIS coffee is added: a coffee whose puck took more
  water before the drop gets less in the cup. On the 7 coffees with a sound Out sensor, cup error 2.4 g -> 1.8 g (standard deviation,
  leave-one-out). Before anything was learned for a profile (blank), nothing changes: the correction is 0.

  Learning (control/ShotLearning): the scale gives the true drop (the cup weight goes over FIRST_DROP_WEIGHT_G and stays there
  FIRST_DROP_WEIGHT_HOLD_MS); its time after 1 bar corrects the delay, and the water of the interval corrects the typical water. A
  weight entered in CAL corrects only the typical water (no time of the drop), and only once the delay is known.
  The time is the time of the extraction (its pauses left out): the caller gives it, not millis().
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"

class FirstDrop {
  public:
    // The learned values of the profile; a value < 0 = not learned yet (the correction is then 0)
    void setLearned(float delaySeconds, float typicalMl) {
      delayS_ = delaySeconds;
      typicalMl_ = typicalMl;
    }
    float delaySeconds() const { return delayS_; }
    float typicalMl() const { return typicalMl_; }
    bool learned() const { return delayS_ >= 0.0f && typicalMl_ >= 0.0f; }

    // A new extraction
    void begin() {
      armed_ = dropped_ = weightAbove_ = weighedDrop_ = false;
      armedAtMs_ = 0;
      armedMl_ = liveMl_ = droppedMl_ = weighedMl_ = 0.0f;
      weighedAtMs_ = 0;
    }

    // The pressure reached 1 bar (the moment it rose, and the water then): FlowVolume::watchPressure() says it once
    void arm(uint32_t elapsedMs, float waterMl) {
      if (armed_) {
        return;
      }
      armed_ = true;
      armedAtMs_ = elapsedMs;
      armedMl_ = liveMl_ = waterMl;
    }

    // Every pass once armed while the pump runs: the water (In - Out) now. The drop is reached at the learned delay after 1 bar.
    void tick(uint32_t elapsedMs, float waterMl) {
      if (!armed_ || dropped_ || delayS_ < 0.0f) {
        return;
      }
      liveMl_ = waterMl;
      if ((uint32_t)(elapsedMs - armedAtMs_) >= (uint32_t)(delayS_ * 1000.0f)) {
        dropped_ = true;
        droppedMl_ = waterMl;
      }
    }

    // Every pass of a weighed extraction: the weight in the cup (g, since the tare) and the water now. The first moment it goes over
    // FIRST_DROP_WEIGHT_G is the drop if it stays over for FIRST_DROP_WEIGHT_HOLD_MS (the scale jumps, a cup touched comes back).
    void weigh(uint32_t elapsedMs, float grams, float waterMl) {
      if (weighedDrop_) {
        return;
      }
      if (grams < FIRST_DROP_WEIGHT_G) {
        weightAbove_ = false;
        return;
      }
      if (!weightAbove_) {
        weightAbove_ = true;
        weighedAtMs_ = elapsedMs;
        weighedMl_ = waterMl;
      } else if ((uint32_t)(elapsedMs - weighedAtMs_) >= FIRST_DROP_WEIGHT_HOLD_MS) {
        weighedDrop_ = true;
      }
    }

    bool armed() const { return armed_; }   // read by the tests only
    bool dropped() const { return dropped_; }   // read by the tests only

    // The water pumped between 1 bar and the drop found by the delay (ml)
    float volumeMl() const { return dropped_ ? droppedMl_ - armedMl_ : 0.0f; }

    // What the cup gains (ml, negative: loses) against the count from 1 bar less barloss: the typical water of the interval less the
    // water of this coffee, bounded (a sensor gone wrong does not move the cup more than FIRST_DROP_CORRECTION_MAX_ML). 0 while nothing
    // is learned.
    // Before the drop (asked by the user 2026-12-22: the cup shown and its arc went back by the whole correction at the drop, and the
    // arc drawn again made a pass of 60 ms with the pump on): a puck that has already taken more than the typical water loses the
    // excess as it comes, so the cup waits where it is instead of going back at the drop; a puck that took less gains only at the drop.
    // The value at the drop and after it is the same as before.
    float correctionMl() const {
      if (!armed_ || !learned()) {
        return 0.0f;
      }
      const float c = typicalMl_ - (dropped_ ? volumeMl() : liveMl_ - armedMl_);
      if (!dropped_ && c > 0.0f) {
        return 0.0f;
      }
      return c > FIRST_DROP_CORRECTION_MAX_ML ? FIRST_DROP_CORRECTION_MAX_ML
                                              : (c < -FIRST_DROP_CORRECTION_MAX_ML ? -FIRST_DROP_CORRECTION_MAX_ML : c);
    }

    // The scale saw the drop after 1 bar (seconds since 1 bar, and the water of the interval)
    bool weighedDrop(float &seconds, float &ml) const {
      if (!armed_ || !weighedDrop_ || weighedAtMs_ < armedAtMs_) {
        return false;   // no 1 bar, no drop, or a drop BEFORE 1 bar: nothing to learn from
      }
      seconds = (weighedAtMs_ - armedAtMs_) / 1000.0f;
      ml = weighedMl_ - armedMl_;
      return seconds <= FIRST_DROP_DELAY_MAX_S;
    }

    // Learns from this extraction. weighed: the scale weighed it (else a weight entered in CAL: only the typical water, once the delay
    // is known). The first time, the values of this coffee are taken as they are; then FIRST_DROP_GAIN of the difference. True when
    // something changed (the caller writes it).
    bool learn(bool weighed) {
      float seconds, ml;
      if (weighed && weighedDrop(seconds, ml)) {
        if (!learned()) {
          delayS_ = seconds;
          typicalMl_ = ml;   // the water up to the true drop: the one of the delay, the first time
          return true;
        }
        delayS_ += FIRST_DROP_GAIN * (seconds - delayS_);
        if (dropped_) {
          typicalMl_ += FIRST_DROP_GAIN * (volumeMl() - typicalMl_);
        }
        return true;
      }
      if (!weighed && learned() && dropped_) {
        typicalMl_ += FIRST_DROP_GAIN * (volumeMl() - typicalMl_);
        return true;
      }
      return false;
    }

  private:
    float delayS_ = -1.0f;       // seconds from 1 bar to the drop (learned per profile)
    float typicalMl_ = -1.0f;    // ml pumped from 1 bar to the drop, typical (learned per profile)

    bool armed_ = false;
    uint32_t armedAtMs_ = 0;
    float armedMl_ = 0.0f;
    float liveMl_ = 0.0f;        // the water at the last tick() before the drop
    bool dropped_ = false;
    float droppedMl_ = 0.0f;

    bool weightAbove_ = false;   // the weight is over the threshold since weighedAtMs_
    bool weighedDrop_ = false;   // ...and stayed there: the true drop
    uint32_t weighedAtMs_ = 0;
    float weighedMl_ = 0.0f;
};
