// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include "FadeCurve.h"
#include <string.h>

// The ring is erased, or changes what it shows in the settings mode
bool ProgressRing::changesAtOnce(bool settingsMode) const {
  if (settingsMode) {
    return changed_ || !settingsShown_ || leaving_;
  }
  if (settingsShown_) {   // the mode is left: erased, or the first step of its fade, where the faint circle goes
    return !leaving_ || leftLevel_ == 255 || arcTarget_ > 0;
  }
  return arcTarget_ < arcShown_;
}

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ProgressRing::step(uint8_t most, bool settingsMode) {
  if (settingsMode) {
    if (leaving_) {   // entered again during the fade of the exit
      leaving_ = dimFirst_ = false;
      leftLevel_ = 0;
    }
    settingsShown_ = true;   // over whatever the ring shows: at the long push, the ring filled by the hold
    arcShown_ = 0;
    moveGauge(most);
    fadeLeftPart(most);
    changed_ = dimFirst_ && most < ARC_SEGMENTS;   // a click: this pass dims the part that is left, the next one lights the new part
    dimFirst_ = false;
    drawChanges(true, changed_);
    return;
  }

  if (leaving_ && arcTarget_ == 0) {
    fadeLeftPart(most);
    drawChanges(false);
    if (leftLevel_ == 0) {
      forget();   // it was the last step: the ring is empty
    }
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

// At the tip of whatever fills the ring from 12 o'clock: the progress arc (the hold of the encoder too), the gauge of an edit. None while
// nothing is filled, nor on the parts of the navigation.
uint8_t ProgressRing::dotWanted(bool settingsMode) const {
  const uint8_t tip = !settingsMode ? arcShown_ : gauge_ ? gaugeSlices_ : 0;
  return ARC_DOT_SIZE == 0 || tip == 0 ? ARC_NO_DOT : tip;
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

// The part that was left (or all that was lit, when the mode is left) goes from lit to faint in SETTINGS_RING_FADE_MS, fast first, slow at the end. Its first frame is already a step down:
// at full brightness it would be there with the new part (asked by the user 2026-12-24).
void ProgressRing::fadeLeftPart(uint8_t most) {
  if (leftLevel_ == 0) {
    return;
  }

  static const uint8_t HARDLY_LIT = 8;   // under it the fade is over: a slower end would be a pause, then a step
  uint32_t elapsed = millis() - leftAt_;
  uint8_t level = 0;
  if (elapsed < SETTINGS_RING_FADE_MS && most < ARC_SEGMENTS) {
    elapsed += FADE_FRAME_MS - elapsed % FADE_FRAME_MS;   // the frame shows the end of its 30 ms
    level = 255 - fadeInLevel(elapsed, SETTINGS_RING_FADE_MS, 0);
  }
  if (level < HARDLY_LIT) {
    level = 0;
  }
  if (level == leftLevel_) {
    return;   // still the same frame
  }
  leftLevel_ = level;
  for (ArcLook &look : shown_) {
    look = look == (leaving_ ? ARC_GOING : ARC_FADING) ? ARC_KEEP : look;   // at another brightness: to be drawn again
  }
}

// The slices that are not what they should be, in ONE drawing: each one goes through the pixels of the ring, a long pass comes from several
// (unlitOnly: but those to be lit, which stay as they are until the next pass).
void ProgressRing::drawChanges(bool settingsMode, bool unlitOnly) {
  ArcLook looks[ARC_SEGMENTS];
  const uint8_t dot = dotWanted(settingsMode);
  const bool dotMoves = dot != dotShown_;
  bool changes = false;
  for (uint8_t slice = 0; slice < ARC_SEGMENTS; slice++) {
    ArcLook look = settingsMode ? settingsLook(slice) : leaving_ ? leavingLook(slice) : slice < arcShown_ ? ARC_LIT : ARC_FAINT;
    if (unlitOnly && look == ARC_LIT) {
      look = shown_[slice];
    }
    // (the dot that moves: its old place becomes the arc again, in the very windows that draw the new one)
    const bool draw = look != shown_[slice] || (dotMoves && (arcDotCovers(dotShown_, slice) || arcDotCovers(dot, slice)));
    looks[slice] = draw ? look : ARC_KEEP;
    changes = changes || draw;
    shown_[slice] = look;
  }
  dotShown_ = dot;
  if (changes) {
    drawArc(looks, leftLevel_, dot);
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
  if (part == place_) {
    return ARC_LIT;
  }
  return part == left_ && leftLevel_ > 0 ? ARC_FADING : ARC_FAINT;
}

// From what is on the screen: what is lit fades, all the rest goes at once (a part still in the fade of a click too)
ArcLook ProgressRing::leavingLook(uint8_t slice) const {
  const ArcLook now = shown_[slice];
  const bool wasLit = now == ARC_LIT || now == ARC_GOING || now == ARC_KEEP;   // (ARC_KEEP: it was ARC_GOING, at another brightness)
  return wasLit && leftLevel_ > 0 ? ARC_GOING : ARC_OFF;
}

void ProgressRing::leaveSettings() {
  if (!settingsShown_ || SETTINGS_RING_FADE_MS == 0) {
    return;   // nothing of it is on the screen, or it goes at once
  }
  leaving_ = true;
  leftLevel_ = 255;
  leftAt_ = millis();
}

void ProgressRing::showParts(uint8_t count, uint8_t place) {
  const bool sameParts = settingsShown_ && !leaving_ && !gauge_ && count == parts_;
  if (sameParts && place == place_) {
    return;
  }

  if (sameParts && changed_) {   // the part of the click before was never lit: nothing of it fades, the fade of the one that was goes on
    place_ = place;
    return;
  }

  // A click: the part that is left fades out (another one still in its fade is faint at once), the new one is lit at once. The first step of
  // the fade is drawn before the new part is lit: two parts are never at full brightness, not even in the middle of a drawing.
  leftLevel_ = sameParts && SETTINGS_RING_FADE_MS > 0 ? 255 : 0;
  dimFirst_ = leftLevel_ > 0;
  leftAt_ = millis();
  left_ = place_;
  changed_ = true;
  gauge_ = false;
  parts_ = count;
  place_ = place;
}

void ProgressRing::showGauge(uint16_t part) {
  const uint8_t slices = ((uint32_t)part * ARC_SEGMENTS + SETTINGS_GAUGE_FULL / 2) / SETTINGS_GAUGE_FULL;
  if (!gauge_) {
    dimFirst_ = false;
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
  leaving_ = false;   // (the settings ring, if it was fading out, is erased by the next step())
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
  dotShown_ = ARC_NO_DOT;
  settingsShown_ = false;
  leaving_ = false;
}
