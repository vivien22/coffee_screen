// ProgressRing.cpp: see ProgressRing.h

#include "ProgressRing.h"
#include "../../common/config/Config.h"
#include "Display.h"

// The segments of the arc that are missing are drawn, at most "most" of them (the loop goes on between two calls). A target smaller
// than what is shown, or none, erases the ring first.
void ProgressRing::step(uint8_t most, bool settingsMode) {
  // In the settings mode the whole ring stays lit: it is what says that the mode is on (the navigation looks like the ready screen)
  const uint8_t wanted = settingsMode ? (uint8_t)ARC_SEGMENTS : arcTarget_;
  // (out of the mode a ring left dimmed by its breathing is drawn again as it should be)
  if (arcErase_ || wanted < arcShown_ || (!settingsMode && ringLevel_ != 255)) {
    eraseArc();
    arcShown_ = 0;
    arcErase_ = false;
    ringLevel_ = 255;
  }
  if (wanted > arcShown_) {
    if (arcShown_ == 0 && wanted < ARC_SEGMENTS && !settingsMode) {
      drawArcTrack();   // the arc grows over the faint full circle
    }
    const uint8_t last = (wanted - arcShown_ > most) ? arcShown_ + most : wanted;
    drawArcSegments(arcShown_, last);
    arcShown_ = last;
  }
}

void ProgressRing::breathe(uint32_t now, bool settingsMode, bool rowBlinks, uint8_t rowLevel) {
  const uint32_t fade = SETTINGS_BLINK_FADE_MS;
  if (!settingsMode || arcShown_ < ARC_SEGMENTS || fade == 0) {
    ringStarted_ = false;
    return;
  }
  uint8_t level = ringLevel_;
  if (rowBlinks) {
    ringStarted_ = false;   // (the navigation starts its cycle again, shown first)
    level = rowLevel;
  } else {
    if (!ringStarted_) {
      ringStarted_ = true;
      ringStart_ = now;
      ringFrameAt_ = now;
    }
    const uint32_t phase = (now - ringStart_) % (SETTINGS_BLINK_ON_MS + fade + SETTINGS_BLINK_OFF_MS + fade);
    if (phase < SETTINGS_BLINK_ON_MS) {
      level = 255;
    } else if (phase >= SETTINGS_BLINK_ON_MS + fade && phase < SETTINGS_BLINK_ON_MS + fade + SETTINGS_BLINK_OFF_MS) {
      level = 0;
    } else if ((int32_t)(now - ringFrameAt_) >= 0) {   // a frame of a fade, at most every FADE_FRAME_MS
      ringFrameAt_ = now + FADE_FRAME_MS;
      level = phase < SETTINGS_BLINK_ON_MS + fade
                ? (uint8_t)(255 - 255 * (phase - SETTINGS_BLINK_ON_MS) / fade)
                : (uint8_t)(255 * (phase - SETTINGS_BLINK_ON_MS - fade - SETTINGS_BLINK_OFF_MS) / fade);
    }
  }
  if (level != ringLevel_) {
    ringLevel_ = level;
    drawArcRing(level);
  }
}

// The arc follows the water that went through the machine (In - Out) against what the target needs: the target volume plus the loss
// (the cup holds In - Out - loss), plus the wait of the pre-infusion at ARC_WAIT_ML_PER_S. It moves from the first millilitre, even while the
// cup is still at 0, and it does not stop during the wait. AUTO only: in MANUAL there is no target.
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
  showProgress(water / needed);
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
  ringLevel_ = 255;
  arcShown_ = 0;
  arcErase_ = false;
}
