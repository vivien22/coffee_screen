// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include <string.h>

// The ring is erased, or changes what it shows in the settings mode
bool ProgressRing::changesAtOnce(bool settingsMode) const {
  return settingsMode ? changed_ || !settingsShown_ : settingsShown_ || arcTarget_ < arcShown_;
}

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ProgressRing::step(uint8_t most, bool settingsMode) {
  if (settingsMode) {
    settingsShown_ = true;   // over whatever the ring shows: at the long push, the ring filled by the hold
    changed_ = false;
    arcShown_ = 0;
    moveGauge(most);
    drawChanges();
    return;
  }

  if (changesAtOnce(false)) {
    eraseArc();
    forget();
    return;   // (an arc that is wanted comes in the next pass)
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

// The gauge goes to its value in SETTINGS_RING_GLIDE_MS, from where it was when the value changed
void ProgressRing::moveGauge(uint8_t most) {
  const uint32_t elapsed = millis() - glideStart_;
  int16_t place = gaugeTarget_;
  if (elapsed < SETTINGS_RING_GLIDE_MS && most < ARC_SEGMENTS) {
    place = glideFrom_ + (gaugeTarget_ - glideFrom_) * (int32_t)elapsed / (int32_t)SETTINGS_RING_GLIDE_MS;
  }
  gaugeSlices_ += constrain(place - gaugeSlices_, -(int16_t)most, (int16_t)most);
}

// The settings mode: the slices that are not what they should be; those that follow and take the same look are drawn in one go
void ProgressRing::drawChanges() {
  for (uint8_t slice = 0; slice < ARC_SEGMENTS; slice++) {
    const uint8_t first = slice;
    const ArcLook look = settingsLook(first);
    while (slice < ARC_SEGMENTS && shown_[slice] != look && settingsLook(slice) == look) {
      shown_[slice++] = look;
    }
    if (slice > first) {
      drawArcSegments(first, slice--, look);
    }
  }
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
  changed_ = changed_ || gauge_ || count != parts_ || place != place_;
  gauge_ = false;
  parts_ = count;
  place_ = place;
}

void ProgressRing::showGauge(uint16_t part) {
  const uint8_t slices = ((uint32_t)part * ARC_SEGMENTS + SETTINGS_GAUGE_FULL / 2) / SETTINGS_GAUGE_FULL;
  if (!gauge_) {
    changed_ = gauge_ = true;   // an edit starts: the faint circle at once, the gauge grows from 12 o'clock
    gaugeSlices_ = gaugeTarget_ = 0;
  }
  if (slices != gaugeTarget_) {
    gaugeTarget_ = slices;
    glideFrom_ = gaugeSlices_;
    glideStart_ = millis();
  }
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
