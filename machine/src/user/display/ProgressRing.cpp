// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include <string.h>

// Not the ring of the settings mode, nor what is left of it after the exit: it is swept (sweep())
bool ProgressRing::erasesFirst(bool settingsMode) const {
  return !settingsMode && !settingsShown_ && arcTarget_ < arcShown_;
}

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ProgressRing::step(uint8_t most, bool settingsMode) {
  if (!settingsMode && settingsShown_) {
    showParts(0, 0);   // out of the mode its ring is swept away like any other change; an arc that is wanted waits for the end of it
  }
  if (settingsMode || settingsShown_) {
    sweep(most);
    settingsShown_ = settingsMode || sweepAt_ < ARC_SEGMENTS;
    return;
  }

  if (erasesFirst(settingsMode)) {
    eraseArc();
    forget();
  }
  if (arcTarget_ > arcShown_) {
    if (arcShown_ == 0 && arcTarget_ < ARC_SEGMENTS) {
      drawArcTrack();   // the arc grows over the faint full circle
      memset(shown_, ARC_FAINT, sizeof(shown_));
    }
    const uint8_t last = (arcTarget_ - arcShown_ > most) ? arcShown_ + most : arcTarget_;
    drawArcSegments(arcShown_, last);
    memset(shown_ + arcShown_, ARC_LIT, last - arcShown_);
    arcShown_ = last;
  }
}

// The settings mode: the slices that are not what they should be, clockwise. A change of what is wanted in the middle of a sweep starts
// again from 12 o'clock, over the slices that are right already: the glide goes on from where it is.
void ProgressRing::sweep(uint8_t most) {
  if (!settingsShown_) {
    settingsShown_ = true;   // from whatever the ring shows: at the long push, the ring filled by the hold
    arcShown_ = 0;
    sweepAt_ = 0;
    sweptMs_ = millis();
  }
  const uint8_t due = slicesDue();   // (counted in every pass: a glide starts with the time of one pass, not of the rest before it)
  if (glides_ && most < ARC_SEGMENTS) {
    most = min(most, due);
  }

  while (sweepAt_ < ARC_SEGMENTS && most > 0) {
    const ArcLook look = settingsLook(sweepAt_);
    if (shown_[sweepAt_] == look) {
      sweepAt_++;
      continue;
    }

    // The slices that follow and take the same look are drawn with it, in one go
    uint8_t last = sweepAt_ + 1;
    while (last < ARC_SEGMENTS && shown_[last] != look && settingsLook(last) == look) {
      last++;
    }
    const uint8_t count = min(most, (uint8_t)(last - sweepAt_));
    // A gauge that goes down draws back from its end
    const uint8_t first = gauge_ && look == ARC_FAINT ? last - count : sweepAt_;
    drawArcSegments(first, first + count, look);
    memset(shown_ + first, look, count);
    most -= count;
  }
}

// The time since the last pass, in slices. What a long pass leaves over is dropped: the glide is late, it does not jump.
uint8_t ProgressRing::slicesDue() {
  const uint32_t now = millis();
  glideRest_ += (now - sweptMs_) * ARC_SEGMENTS;
  sweptMs_ = now;
  const uint32_t due = glideRest_ / SETTINGS_RING_TURN_MS;
  glideRest_ %= SETTINGS_RING_TURN_MS;
  return due < ARC_SEGMENTS_PER_UPDATE ? due : ARC_SEGMENTS_PER_UPDATE;
}

// In whole numbers only. The part k goes from the slice k x ARC_SEGMENTS / parts_ (rounded down) to the one before the next part: when the
// count does not divide the circle, the parts differ by one slice at most, spread around it. Its last slice is the gap.
ArcLook ProgressRing::settingsLook(uint8_t slice) const {
  if (gauge_) {
    return slice < gaugeSlices_ ? ARC_LIT : ARC_FAINT;
  }
  if (parts_ == 0) {
    return ARC_OFF;
  }
  const uint8_t part = ((slice + 1) * parts_ - 1) / ARC_SEGMENTS;
  const uint8_t next = (part + 1) * ARC_SEGMENTS / parts_;
  if (slice + 1 == next) {
    return ARC_OFF;
  }
  return part == place_ ? ARC_LIT : ARC_FAINT;
}

void ProgressRing::showParts(uint8_t count, uint8_t place) {
  if (!gauge_ && count == parts_ && place == place_) {
    return;
  }
  // From one part to another at once: in a glide of 1/7 of a turn, a fast turn of the encoder would show no lit part until it stops
  glides_ = gauge_ || parts_ == 0 || count == 0;
  gauge_ = false;
  parts_ = count;
  place_ = place;
  sweepAt_ = 0;
}

void ProgressRing::showGauge(uint16_t part) {
  const uint8_t slices = ((uint32_t)part * ARC_SEGMENTS + SETTINGS_GAUGE_FULL / 2) / SETTINGS_GAUGE_FULL;
  if (gauge_ && slices == gaugeSlices_) {
    return;
  }
  glides_ = true;
  gauge_ = true;
  gaugeSlices_ = slices;
  sweepAt_ = 0;
}

// The arc follows the water that went through the machine (In - Out) against what the target needs: the target volume plus the loss
// (the cup holds In - Out - loss), plus the wait of the pre-infusion at ARC_WAIT_ML_PER_S. It moves from the first millilitre, even while the
// cup is still at 0, and it does not stop during the wait. AUTO only: in MANUAL there is no target.
//
// It never goes back within an extraction (decided by the user 2026-12-23). What the target needs is an estimate that changes on the way:
// the loss is a setting until the puck is full (1 bar), then the water there was at that moment and a small loss of its own, which
// can be 30 ml more after a puck that let the water through. So the arc does not show water / needed: each new part of the water takes its
// share of the circle that is LEFT, by the estimate of the moment. Another estimate changes the speed of the arc, not its place; with one
// that does not change it is water / needed all along.
void ProgressRing::showWaterSent(const DraftView &draft, float netMl, float waitSeconds, float waitTotalSeconds, float lossMl) {
  const Settings &settings = draft.settings();
  // The wait of the pre-infusion counts as water at ARC_WAIT_ML_PER_S: the arc does not stop while the pump is off
  if (waitTotalSeconds < 0.0f) {
    waitTotalSeconds = settings.usedPreinfusion() > 0 ? settings.usedWait() : 0.0f;
  }
  const float waitMl = waitTotalSeconds * ARC_WAIT_ML_PER_S;
  const float needed = settings.volume + (lossMl < 0.0f ? settings.loss : lossMl) + waitMl;
  if (draft.manualLike() || needed < 1.0f) {
    return;
  }
  const float water = netMl + (waitMl > 0.0f ? waitSeconds * ARC_WAIT_ML_PER_S : 0.0f);

  // The arc followed something else until now (the weight of a scale that has stopped): it goes on from there
  if (waterPart_ * ARC_SEGMENTS + 1.0f < arcTarget_) {
    waterPart_ = (float)arcTarget_ / ARC_SEGMENTS;
    waterShown_ = water;
  }
  if (water > waterShown_) {   // (not the noise of the sensors)
    waterPart_ = water >= needed ? 1.0f : waterPart_ + (1.0f - waterPart_) * (water - waterShown_) / (needed - waterShown_);
    waterShown_ = water;
  }
  showProgress(waterPart_);
}

void ProgressRing::clear() {
  arcTarget_ = 0;
  waterPart_ = waterShown_ = 0.0f;
}

void ProgressRing::showHold(float done) {
  holdArc_ = true;
  showProgress(done);
}

void ProgressRing::clearHold() {
  if (holdArc_) {
    holdArc_ = false;
    arcTarget_ = 0;   // erased by the next step()
  }
}

void ProgressRing::showProgress(float done) {
  const float segments = done <= 0.0f ? 0.0f : done * ARC_SEGMENTS;
  const uint8_t target = segments >= ARC_SEGMENTS ? ARC_SEGMENTS : (uint8_t)segments;
  if (target > arcTarget_ || target + 3 < arcTarget_) {   // it only goes back for a real drop (a new extraction), not for the noise of the sensors
    arcTarget_ = target;
  }
}

void ProgressRing::redrawn() {
  forget();
}

void ProgressRing::forget() {
  memset(shown_, ARC_OFF, sizeof(shown_));
  arcShown_ = 0;
  settingsShown_ = false;
}
