// ProfileScreen.cpp: see ProfileScreen.h

#include "ProfileScreen.h"
#include "../../common/config/Config.h"
#include "Display.h"
#include "Layout.h"                           // profileDotX()
#include "../../common/model/ShotProfile.h"   // the short names of the profiles

uint8_t ProfileScreen::number() const {
  return (uint8_t)(draft_->settings().profile + 1);
}

bool ProfileScreen::turned(int16_t delta) {
  const int16_t count = profileCount();
  if (count < 2 || delta == 0) {
    return false;
  }
  const uint32_t turnedAt = millis();
  profileTurnedAt_ = turnedAt;
  profileNameUntil_ = turnedAt + PROFILE_NAME_SHOW_MS;
  return true;
}

void ProfileScreen::open() {
  profileFading_ = false;
  profileMoved_ = false;
  profileNamePending_ = false;
  profileNameIndex_ = profile();
}

int16_t ProfileScreen::chosenBy(int16_t delta) {
  const int16_t count = profileCount();
  profileDirection_ = delta > 0 ? 1 : -1;
  // One profile per notch: the notches that came together (a quick turn) all count
  const int16_t notches = delta / ENCODER_STEP != 0 ? delta / ENCODER_STEP : (delta > 0 ? 1 : -1);
  return (int16_t)(((draft_->settings().profile + notches) % count + count) % count);
}

// Only the dots and the numbers scroll, the name stays; it follows after the last turn (stepName())
void ProfileScreen::chosen(bool moveNow) {
  profileNamePending_ = true;
  profileMoved_ = moveNow;
}

void ProfileScreen::drop() {
  profileFading_ = false;
  profileRolling_ = false;
  profileMoved_ = false;
  profileNamePending_ = false;
}

void ProfileScreen::draw() {
  profileIndexShown_ = profile();
  profileFading_ = false;
  profileMoved_ = false;
  setTextBrightness(255);
  drawProfileTitle();
  drawProfileName(profileAt(profileNameIndex_).shortName, false);
  drawProfileDots(profileIndexShown_, (uint8_t)profileCount());
  profileRolling_ = false;
  numberShown_ = number();
  numberX_ = profileDotX(profileIndexShown_, (uint8_t)profileCount());
  drawProfileNumber(numberX_, numberShown_, numberShown_, 1, 255);
}

void ProfileScreen::step(uint32_t now) {
  stepName(now);
  stepRoll(now);
}

// The dots show the profile of the draft and its number rolls there from where it is
void ProfileScreen::showPosition() {
  drawProfileDots(profileIndexShown_, (uint8_t)profileCount());
  numberPrevious_ = numberShown_;
  numberShown_ = number();
  numberFrom_ = numberX_;
  numberTo_ = profileDotX(profileIndexShown_, (uint8_t)profileCount());
  if (PROFILE_ROLL_MS == 0 || (numberShown_ == numberPrevious_ && numberTo_ == numberFrom_)) {
    profileRolling_ = false;
    numberX_ = numberTo_;
    drawProfileNumber(numberX_, numberShown_, numberShown_, 1, 255);
    return;
  }
  profileRolling_ = true;
  profileRollStarted_ = false;
}

void ProfileScreen::stepRoll(uint32_t now) {
  if (!profileRolling_) {
    return;
  }
  if (!profileRollStarted_) {
    profileRollStarted_ = true;
    profileRollStart_ = now;
    profileRollFrameAt_ = now;
  }
  if ((int32_t)(now - profileRollFrameAt_) < 0) {
    return;
  }
  profileRollFrameAt_ = now + PROFILE_ROLL_FRAME_MS;
  const uint32_t elapsed = now - profileRollStart_;
  const uint32_t duration = PROFILE_ROLL_MS > 0 ? PROFILE_ROLL_MS : 1;
  const uint32_t remaining = elapsed >= duration ? 0 : 255 - elapsed * 255 / duration;
  const uint8_t progress = (uint8_t)(255 - remaining * remaining / 255);   // fast first, slow at the end
  numberX_ = numberFrom_ + (int16_t)((int32_t)(numberTo_ - numberFrom_) * progress / 255);
  drawProfileNumber(numberX_, numberShown_, numberPrevious_, profileDirection_, progress);
  if (elapsed >= duration) {
    profileRolling_ = false;
  }
}

// After a turn: the dots and the number move, the name stays. PROFILE_NAME_DELAY_MS after the last turn it gives way to the name of the
// chosen profile as at a change of parameter: down to dark in FADE_OUT_MS, then the new one from FADE_IN_START_PERCENT up (ease-out) in
// FADE_IN_MS, a frame every FADE_FRAME_MS at most. A turn during that fade brings the name on the screen back to full brightness.
void ProfileScreen::stepName(uint32_t now) {
  if (profileMoved_) {
    profileMoved_ = false;
    profileIndexShown_ = profile();
    showPosition();
    if (profileFading_) {
      profileFading_ = false;
      drawProfileName(profileAt(profileNameIndex_).shortName, false);
    }
  }
  if (profileNamePending_) {
    if ((int32_t)(now - profileTurnedAt_) < (int32_t)PROFILE_NAME_DELAY_MS) {
      return;
    }
    profileNamePending_ = false;
    profileFading_ = true;   // (nothing to do if the turns came back to the name on the screen: it ends at once)
    profileFadeStart_ = now;
    profileFrameAt_ = now;
    if (profileNameIndex_ == profile()) {
      profileFading_ = false;
    }
  }
  if (!profileFading_ || (int32_t)(now - profileFrameAt_) < 0) {
    return;
  }
  profileFrameAt_ = now + FADE_FRAME_MS;

  const uint32_t elapsed = now - profileFadeStart_;
  const bool outgoing = profileNameIndex_ != profile();
  uint8_t level = 255;
  bool swap = false;
  if (outgoing && elapsed < FADE_OUT_MS) {
    level = (uint8_t)(255 - elapsed * 255 / FADE_OUT_MS);
  } else {
    swap = outgoing;   // dark: the new name replaces the old one
    profileNameIndex_ = profile();
    const uint32_t inElapsed = elapsed > FADE_OUT_MS ? elapsed - FADE_OUT_MS : 0;
    if (inElapsed >= FADE_IN_MS) {
      profileFading_ = false;
    } else {
      const uint32_t start = 255 * FADE_IN_START_PERCENT / 100;
      const uint32_t remaining = 255 - inElapsed * 255 / FADE_IN_MS;
      const uint32_t eased = 255 - remaining * remaining * remaining / (255 * 255);   // 0 to 255, fast first
      level = (uint8_t)(start + eased * (255 - start) / 255);
    }
  }
  setTextBrightness(level);
  drawProfileName(profileAt(profileNameIndex_).shortName, swap);
  setTextBrightness(255);
}
