// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include "FadeCurve.h"
#include "Layout.h"   // SCALE_*
#include <string.h>

// The ring is erased, or changes what it shows in the settings mode
bool ProgressRing::changesAtOnce(bool settingsMode) const {
  if (settingsMode) {
    return onScreen_ != SETTINGS || change_ != DRAWN;
  }
  switch (onScreen_) {
    case SETTINGS: return true;   // the mode is left: erased...
    case SCALE:    return false;  // (by parts)
    case LEAVING:  return left_.level == 255 || arcTarget_ > 0;   // ...or the first step of its fade, where the faint circle goes
    // (no arc wanted over a faint circle that has none left: showStep() went back to 0, then the end came)
    default:       return !circles_ && (arcTarget_ < arcShown_ || (arcTarget_ == 0 && !empty_ && shown_[0] != ARC_OFF));
  }
}

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ProgressRing::step(uint8_t most, bool settingsMode) {
  if (settingsMode) {
    bool dimFirst = change_ == DIM_FIRST && most < ARC_SEGMENTS;
    if (onScreen_ == LEAVING) {   // entered again during the fade of the exit
      dimFirst = false;
      left_.level = 0;
    }
    onScreen_ = SETTINGS;   // over whatever the ring shows: at the long push, the ring filled by the hold
    arcShown_ = 0;
    moveGauge(most);
    fadeLeftPart(most);
    change_ = dimFirst ? TO_DRAW : DRAWN;   // a click: this pass dims the part that is left, the next one lights the new part
    drawChanges(dimFirst);
    return;
  }

  if (onScreen_ == LEAVING && arcTarget_ == 0) {
    fadeLeftPart(most);
    drawChanges();
    if (left_.level == 0) {
      forget();   // it was the last step: the ring is empty
    }
    return;
  }

  if (onScreen_ == SCALE || (onScreen_ == ARC && shown_[0] == ARC_OFF && scaleWanted())) {
    onScreen_ = SCALE;
    while (stepScale() && most >= ARC_SEGMENTS) {
    }
    return;
  }

  if (changesAtOnce(false)) {
    eraseArc();
    forget();
    return;   // (an arc that is wanted comes in the next pass)
  }
  if (arcTarget_ < arcShown_) {   // the circle before (showStep()): what is lit becomes faint again, from the tip back
    arcShown_ = (arcShown_ - arcTarget_ > most) ? arcShown_ - most : arcTarget_;
    drawChanges();
  } else if (arcTarget_ > arcShown_) {   // the arc grows over the faint full circle, which comes with its first segments
    arcShown_ = (arcTarget_ - arcShown_ > most) ? arcShown_ + most : arcTarget_;
    drawChanges();
  } else if (empty_ && shown_[0] == ARC_OFF) {
    drawChanges();   // the empty circle, whole: nothing is on the ring yet
  }
}

// The lower half of the ring, clockwise from 3 o'clock: the fast part, the normal one, the slow one, with a slice of background on each side of the normal one
static const uint8_t SCALE_FIRST = ARC_SEGMENTS / 4, SCALE_PART = ARC_SEGMENTS / 6;
static uint8_t scalePlace(uint8_t speed) { return Verdict::FAST - speed; }

void ProgressRing::showScale(const Verdict &verdict) { scale_ = verdict; }

ArcLook ProgressRing::scaleLook(uint8_t slice) const {
  const uint8_t normalFrom = SCALE_FIRST + SCALE_PART, slowFrom = normalFrom + SCALE_PART;
  if (!scaleWanted() || slice < SCALE_FIRST || slice >= slowFrom + SCALE_PART || slice == normalFrom - 1 || slice == slowFrom) {
    return ARC_OFF;
  }
  return (slice - SCALE_FIRST) / SCALE_PART == scalePlace(scale_.speed) ? ARC_LIT : ARC_FADING;
}

// At its flow, from the left to the right of the scale; whole in the lit part, even for a flow on a limit or beyond the ends
uint8_t ProgressRing::scaleDot() const {
  static const uint8_t EDGE = 2;   // the slices it covers on each side
  const int32_t along = ((int32_t)scale_.rateHundredths - SCALE_RATE_MIN) * 3 * SCALE_PART / (SCALE_RATE_MAX - SCALE_RATE_MIN);
  const int32_t from = SCALE_FIRST + scalePlace(scale_.speed) * SCALE_PART;
  const int32_t gapBefore = scale_.speed == Verdict::SLOW ? 1 : 0, gapAfter = scale_.speed == Verdict::FAST ? 1 : 0;
  return (uint8_t)constrain(SCALE_FIRST + 3 * SCALE_PART - along, from + gapBefore + EDGE, from + SCALE_PART - gapAfter - EDGE);
}

// The first part that is not as it should be, the lit one last: two are never lit together
bool ProgressRing::stepScale() {
  const uint8_t lit = scaleWanted() ? scalePlace(scale_.speed) : 0;
  const uint8_t dot = scaleWanted() ? scaleDot() : ARC_NO_DOT;
  for (uint8_t i = 1; i <= 3; i++) {
    const uint8_t part = (lit + i) % 3, first = SCALE_FIRST + part * SCALE_PART;
    const uint8_t dotHere = part == lit ? dot : ARC_NO_DOT;
    const bool hadDot = dotShown_ != ARC_NO_DOT && dotShown_ >= first && dotShown_ < first + SCALE_PART;
    const bool dotMoves = (hadDot ? dotShown_ : ARC_NO_DOT) != dotHere;

    ArcLook looks[ARC_SEGMENTS];
    memset(looks, ARC_KEEP, sizeof(looks));
    bool changes = false;
    for (uint8_t slice = first; slice < first + SCALE_PART; slice++) {
      const ArcLook look = scaleLook(slice);
      if (look != shown_[slice] || (dotMoves && ((hadDot && arcDotCovers(dotShown_, slice)) || arcDotCovers(dotHere, slice)))) {
        looks[slice] = shown_[slice] = look;
        changes = true;
      }
    }
    if (changes) {
      drawArc(looks, (SCALE_DIM_PERCENT - ARC_TRACK_PERCENT) * 255 / (100 - ARC_TRACK_PERCENT), dotHere);
      if (hadDot || dotHere != ARC_NO_DOT) {
        dotShown_ = dotHere;
      }
      return true;
    }
  }
  if (!scaleWanted()) {
    forget();   // the ring is empty
  }
  return false;
}

// At the tip of whatever fills the ring from 12 o'clock: the progress arc (the hold of the encoder too), the gauge of an edit. None while
// nothing is filled (but at 12 o'clock on the circle of showEmpty()), nor on the parts of the navigation.
uint8_t ProgressRing::dotWanted() const {
  const uint8_t tip = onScreen_ != SETTINGS ? arcShown_ : gaugeWanted_ ? gauge_.slices : 0;
  return ARC_DOT_SIZE == 0 || (tip == 0 && !(empty_ && onScreen_ == ARC)) ? ARC_NO_DOT : tip;
}

// The gauge goes to its value in SETTINGS_RING_GLIDE_MS, from where it was when the value changed
void ProgressRing::moveGauge(uint8_t most) {
  const uint32_t elapsed = millis() - gauge_.start;
  int16_t place = gauge_.target;
  if (elapsed < SETTINGS_RING_GLIDE_MS && most < ARC_SEGMENTS) {
    place = gauge_.from + (gauge_.target - gauge_.from) * (int32_t)elapsed / (int32_t)SETTINGS_RING_GLIDE_MS;
  }
  gauge_.slices += constrain(place - gauge_.slices, -(int16_t)most, (int16_t)most);
}

// The part that was left (or all that was lit, when the mode is left) goes from lit to faint in SETTINGS_RING_FADE_MS, fast first, slow at the end. Its first frame is already a step down:
// at full brightness it would be there with the new part (asked by the user 2026-12-24).
void ProgressRing::fadeLeftPart(uint8_t most) {
  if (left_.level == 0) {
    return;
  }

  static const uint8_t HARDLY_LIT = 8;   // under it the fade is over: a slower end would be a pause, then a step
  uint32_t elapsed = millis() - left_.at;
  uint8_t level = 0;
  if (elapsed < SETTINGS_RING_FADE_MS && most < ARC_SEGMENTS) {
    elapsed += FADE_FRAME_MS - elapsed % FADE_FRAME_MS;   // the frame shows the end of its 30 ms
    level = 255 - fadeInLevel(elapsed, SETTINGS_RING_FADE_MS, 0);
  }
  if (level < HARDLY_LIT) {
    level = 0;
  }
  if (level == left_.level) {
    return;   // still the same frame
  }
  left_.level = level;
  for (ArcLook &look : shown_) {
    look = look == (onScreen_ == LEAVING ? ARC_GOING : ARC_FADING) ? ARC_KEEP : look;   // at another brightness: to be drawn again
  }
}

// The slices that are not what they should be, in ONE drawing: each one goes through the pixels of the ring, a long pass comes from several
// (unlitOnly: but those to be lit, which stay as they are until the next pass).
void ProgressRing::drawChanges(bool unlitOnly) {
  ArcLook looks[ARC_SEGMENTS];
  const uint8_t dot = dotWanted();
  const bool dotMoves = dot != dotShown_;
  bool changes = false;
  for (uint8_t slice = 0; slice < ARC_SEGMENTS; slice++) {
    ArcLook look = wantedLook(slice);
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
    drawArc(looks, left_.level, dot);
  }
}

ArcLook ProgressRing::wantedLook(uint8_t slice) const {
  switch (onScreen_) {
    case SETTINGS: return settingsLook(slice);
    case LEAVING:  return leavingLook(slice);
    default:       return slice < arcShown_ ? ARC_LIT : ARC_FAINT;
  }
}

// In whole numbers only. The part k goes from the slice k x ARC_SEGMENTS / parts_ (rounded down) to the one before the next part: when the
// count does not divide the circle, the parts differ by one slice at most, spread around it. Its last slice is the gap.
ArcLook ProgressRing::settingsLook(uint8_t slice) const {
  if (gaugeWanted_) {
    return slice < gauge_.slices ? ARC_LIT : ARC_FAINT;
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
  return part == left_.part && left_.level > 0 ? ARC_FADING : ARC_FAINT;
}

// From what is on the screen: what is lit fades, all the rest goes at once (a part still in the fade of a click too)
ArcLook ProgressRing::leavingLook(uint8_t slice) const {
  const ArcLook now = shown_[slice];
  const bool wasLit = now == ARC_LIT || now == ARC_GOING || now == ARC_KEEP;   // (ARC_KEEP: it was ARC_GOING, at another brightness)
  return wasLit && left_.level > 0 ? ARC_GOING : ARC_OFF;
}

void ProgressRing::leaveSettings() {
  if (onScreen_ == ARC || onScreen_ == SCALE || SETTINGS_RING_FADE_MS == 0) {
    return;   // nothing of it is on the screen, or it goes at once
  }
  onScreen_ = LEAVING;
  left_.level = 255;
  left_.at = millis();
}

void ProgressRing::showParts(uint8_t count, uint8_t place) {
  const bool sameParts = onScreen_ == SETTINGS && !gaugeWanted_ && count == parts_;
  if (sameParts && place == place_) {
    return;
  }

  if (sameParts && change_ != DRAWN) {   // the part of the click before was never lit: nothing of it fades, the fade of the one that was goes on
    place_ = place;
    return;
  }

  // A click: the part that is left fades out (another one still in its fade is faint at once), the new one is lit at once. The first step of
  // the fade is drawn before the new part is lit: two parts are never at full brightness, not even in the middle of a drawing.
  const bool fades = sameParts && SETTINGS_RING_FADE_MS > 0;
  change_ = fades ? DIM_FIRST : TO_DRAW;
  left_.level = fades ? 255 : 0;
  left_.at = millis();
  left_.part = place_;
  gaugeWanted_ = false;
  parts_ = count;
  place_ = place;
}

void ProgressRing::showGauge(uint16_t part, bool glide) {
  const uint8_t slices = ((uint32_t)part * ARC_SEGMENTS + SETTINGS_GAUGE_FULL / 2) / SETTINGS_GAUGE_FULL;
  if (!gaugeWanted_) {
    gaugeWanted_ = true;
    change_ = TO_DRAW;   // an edit starts: the faint circle at once, the gauge grows from 12 o'clock
    gauge_.slices = gauge_.target = 0;
  }
  if (slices != gauge_.target) {
    gauge_.target = slices;
    gauge_.from = gauge_.slices;
    gauge_.start = millis() - (glide ? 0 : SETTINGS_RING_GLIDE_MS);
  }
}

// It never goes back within an extraction (decided by the user 2026-12-23). What the target needs is an estimate that changes on the way:
// the loss is a setting until the puck is full (1 bar), then the water there was at that moment and a small loss of its own, which
// can be 30 ml more after a puck that let the water through. So the arc does not show amount / needed: each new part of the amount takes its
// share of the circle that is LEFT, by the estimate of the moment. Another estimate changes the speed of the arc, not its place; with one
// that does not change it is amount / needed all along. Another measure starts from the amount it has when it takes over, for the same reason.
void ProgressRing::fill(FilledBy by, float amount, float needed) {
  if (by != filledBy_) {
    filledBy_ = by;
    amountShown_ = amount;
  }

  if (amount > amountShown_) {   // (not the noise of the sensors)
    filled_ = amount >= needed ? 1.0f : filled_ + (1.0f - filled_) * (amount - amountShown_) / (needed - amountShown_);
    amountShown_ = amount;
  }
  showProgress(filled_);
}

void ProgressRing::clear() {
  arcTarget_ = 0;
  circles_ = false;
  empty_ = false;
  if (onScreen_ == LEAVING) {
    onScreen_ = SETTINGS;   // no fade any more: erased by the next step()
  }
  filled_ = amountShown_ = 0.0f;
  filledBy_ = BY_WATER;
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

static uint8_t segmentsOf(float done) {
  const float segments = done <= 0.0f ? 0.0f : done * ARC_SEGMENTS;
  return segments >= ARC_SEGMENTS ? ARC_SEGMENTS : (uint8_t)segments;
}

void ProgressRing::showProgress(float done) {
  const uint8_t target = segmentsOf(done);
  if (target > arcTarget_ || target + 3 < arcTarget_) {   // it only goes back for a real drop (a new extraction), not for the noise of the sensors
    arcTarget_ = target;
  }
}

void ProgressRing::showStep(float done) {
  circles_ = true;
  arcTarget_ = segmentsOf(done);   // (a time: no noise)
}

void ProgressRing::redrawn() {
  forget();
}

void ProgressRing::forget() {
  memset(shown_, ARC_OFF, sizeof(shown_));
  arcShown_ = 0;
  dotShown_ = ARC_NO_DOT;
  onScreen_ = ARC;
}
