// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include <string.h>
#include "FadeLevel.h"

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
    fadeLitPart(most);
    drawChanges(true);
    return;
  }

  if (changesAtOnce(false)) {
    eraseArc();
    forget();
    return;   // (an arc that is wanted comes in the next pass)
  }
  if (arcTarget_ > arcShown_) {   // the arc grows over the faint full circle, which comes with its first segments
    arcShown_ = (arcTarget_ - arcShown_ > most) ? arcShown_ + most : arcTarget_;
    drawChanges(false);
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

// The lit part comes up and the one that was left goes down with it, once the turning has paused and the old row has faded out. Until then
// it has the brightness of the first frame: a fast turn shows where it is.
void ProgressRing::fadeLitPart(uint8_t most) {
  static const uint32_t WAIT_MS = NAVIGATION_SETTLE_MS + FADE_OUT_MS;
  if (fadeLevel_ == 255) {
    return;
  }

  const uint32_t elapsed = millis() - fadeStart_;
  uint8_t level = 255;
  if (elapsed < WAIT_MS + FADE_IN_MS && most < ARC_SEGMENTS) {
    const uint32_t in = elapsed < WAIT_MS ? 0 : elapsed - WAIT_MS;
    level = fadeInLevel(in - in % FADE_FRAME_MS);
    if (level < fadeLevel_ + 8) {
      return;   // hardly different from the last frame
    }
  }
  fadeLevel_ = level;
  for (ArcLook &look : shown_) {
    look = look == ARC_FADING || look == ARC_LEAVING ? ARC_KEEP : look;   // at another brightness: to be drawn again
  }
}

// The part that was left: what the lit one has gained since its first frame, it has lost
uint8_t ProgressRing::leavingLevel() const {
  return leftWith_ * (255 - fadeLevel_) / (256 - fadeInLevel(0));
}

// The slices that are not what they should be, in ONE drawing: each one goes through the pixels of the ring, a long pass comes from several
void ProgressRing::drawChanges(bool settingsMode) {
  ArcLook looks[ARC_SEGMENTS];
  bool changes = false;
  for (uint8_t slice = 0; slice < ARC_SEGMENTS; slice++) {
    const ArcLook look = settingsMode ? settingsLook(slice) : slice < arcShown_ ? ARC_LIT : ARC_FAINT;
    looks[slice] = look == shown_[slice] ? ARC_KEEP : look;
    changes = changes || look != shown_[slice];
    shown_[slice] = look;
  }
  if (changes) {
    drawArc(looks, fadeLevel_, leavingLevel());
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
  if (part != place_) {
    return part == left_ && leavingLevel() > 0 ? ARC_LEAVING : ARC_FAINT;
  }
  return fadeLevel_ == 255 ? ARC_LIT : ARC_FADING;
}

void ProgressRing::showParts(uint8_t count, uint8_t place) {
  const bool sameParts = settingsShown_ && !gauge_ && count == parts_;
  if (sameParts && place == place_) {
    return;
  }

  // A click: a cross-fade from the part that is left, from the brightness it had (one that had not come up yet is faint at once, and so is
  // the one that was still going down). Back to a part that was going down: it comes up again from where it is.
  const uint8_t first = fadeInLevel(0);
  const uint8_t again = sameParts && place == left_ ? leavingLevel() : 0;
  leftWith_ = sameParts ? fadeLevel_ - first : 0;
  left_ = place_;
  fadeLevel_ = FADE_OUT_MS + FADE_IN_MS > 0 ? max(first, again) : 255;
  fadeStart_ = millis();
  changed_ = true;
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
