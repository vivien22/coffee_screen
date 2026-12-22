/*
  ProfileScreen: what the profile screen shows, and its animations.

  The screen itself is described in ScreenController.h (profileTurn()): "PROFILE", the short name of the profile, its dots and the
  number under the chosen dot. Only the dots and the number scroll while the encoder turns (the number rolls from dot to dot,
  PROFILE_ROLL_MS); the name stays and gives way to the new one PROFILE_NAME_DELAY_MS after the last turn, with a fade.

  ScreenController owns it and decides WHEN the profile screen is on the screen (it opens it and leaves it through the fade of the
  backlight, and nothing here is called while another screen is shown). This class holds what is drawn on it and steps its roll and
  its fade. It reads the profile of the draft of the settings, never changes it, and draws through Display.h.
*/

#pragma once
#include <Arduino.h>
#include "DraftView.h"

class ProfileScreen {
  public:
    static const int16_t NO_PROFILE = -1;

    // draft: the settings being edited (read only), the same as the screen's
    void begin(const DraftView &draft) { draft_ = &draft; }

    // A turn of the encoder: false when it does nothing (a single profile, no move). Else the time of the turn is kept: the name
    // follows PROFILE_NAME_DELAY_MS after it, and the screen is over PROFILE_NAME_SHOW_MS after it (over()).
    bool turned(int16_t delta);
    // The first turn: the screen opens on the profile in use, which it does not change. The caller then draws it in the dark (draw()).
    void open();
    // A later turn: the profile it chooses, one per notch (the notches that came together all count)
    int16_t chosenBy(int16_t delta);
    // The profile of the draft was changed by that turn: the dots and the number are to be moved (moveNow false: the screen is going
    // dark, the one drawn in the dark will have them), the new name is awaited
    void chosen(bool moveNow);

    // The screen was shown long enough after the last turn: the usual one comes back
    bool over(uint32_t now) const { return (int32_t)(now - profileNameUntil_) >= 0; }
    // Replaced by another screen: its fade, its roll and the awaited name are dropped (a fade left on would keep the screen
    // "animating", and the data flash would never be written)
    void drop();

    // The whole screen, over a cleared screen: "PROFILE", the dots of the profile of the draft, and the name at full brightness (the
    // one of the profile before the turns, if its follower is still awaited: see stepName())
    void draw();
    // Every pass while the screen is shown: the dots and the number moved, the name changed, the roll of the number
    void step(uint32_t now);

    // The name fades (to be finished even if the screen is left); the number rolls or the new name is awaited
    bool fading() const { return profileFading_; }
    bool moving() const { return profileRolling_ || profileNamePending_; }

    // The number of the profile of the draft: its place in the menu, from 1 (the usual screen shows it in the drop)
    uint8_t number() const;

  private:
    void showPosition();              // the number under the chosen dot and its horizontal roll (see PROFILE_ROLL_MS)
    void stepRoll(uint32_t now);
    void stepName(uint32_t now);

    const DraftView *draft_ = nullptr;
    uint8_t profile() const { return (uint8_t)draft_->settings().profile; }   // the profile of the draft

    uint8_t profileIndexShown_ = 0;       // the profile the dots show
    uint8_t profileNameIndex_ = 0;        // the profile whose name is on the screen
    uint32_t profileNameUntil_ = 0;
    uint32_t profileTurnedAt_ = 0;        // the last turn: the name follows PROFILE_NAME_DELAY_MS after it
    bool profileMoved_ = false;           // a turn: the dots and the number are to be moved
    bool profileNamePending_ = false;     // the name stays while the profiles scroll, the new one is awaited
    // The fade from the old name to the new one once the scrolling has stopped
    bool profileFading_ = false;
    uint32_t profileFadeStart_ = 0;
    uint32_t profileFrameAt_ = 0;
    // The roll of the number
    bool profileRolling_ = false;
    bool profileRollStarted_ = false;
    int8_t profileDirection_ = 1;         // the way of the last turn
    uint8_t numberShown_ = 1;
    uint8_t numberPrevious_ = 1;
    int16_t numberX_ = 120;
    int16_t numberFrom_ = 120;
    int16_t numberTo_ = 120;
    uint32_t profileRollStart_ = 0;
    uint32_t profileRollFrameAt_ = 0;
};
