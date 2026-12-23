/*
  ProgressRing: the ring around the screen.

  It is the progress arc of what runs (an AUTO extraction: the water sent against what the target needs; a flush, a warm up, the
  hold of the encoder: a fraction from 0 to 1), and the full ring of the settings mode, which blinks with the row being set.

  arcTarget_ segments are wanted, arcShown_ are on the screen (see ARC_SEGMENTS in Config.h). step() draws the missing ones a few
  at a time, so that the loop goes on between two calls; a smaller target (or the end) erases the ring first.

  ScreenController owns it, says what the ring has to show and calls step() and breathe() on every pass of the usual screen. This
  class knows nothing of the rest of the screen: the settings mode and the brightness of the row that blinks are given to it.
  It draws through Display.h.
*/

#pragma once
#include <Arduino.h>
#include "DraftView.h"

class ProgressRing {
  public:
    // The arc of an AUTO extraction: netMl is the water that went through the machine (In - Out); the arc is complete when it reaches
    // the target volume plus the loss, plus the wait of the pre-infusion at ARC_WAIT_ML_PER_S (see ScreenController::showWaterSent()).
    // It never goes back before clear(), whatever the loss becomes.
    // draft: the settings being edited (the volume, the loss, the wait), read only.
    void showWaterSent(const DraftView &draft, float netMl, float waitSeconds, float waitTotalSeconds, float lossMl);
    // done goes from 0 to 1. The arc only goes back for a real drop (a new extraction), not for the noise of the sensors.
    void showProgress(float done);
    // No arc wanted: the end of what ran, or the ring emptied for what starts. Erased by the next step().
    void clear();

    // The hold of the encoder (nothing running): the ring fills with the time held. clearHold() empties it if it still shows the
    // hold; dropHold() leaves the ring to what has taken it over (an extraction started).
    void showHold(float done);
    void clearHold();
    void dropHold() { holdArc_ = false; }

    // The screen was cleared (or the ring is not on it): the ring is drawn again as it is wanted by the next step()
    void redrawn();

    // The missing segments are drawn, at most "most" of them. settingsMode: the whole ring stays lit (it is what says that the
    // mode is on).
    void step(uint8_t most, bool settingsMode);
    // The next step() erases the ring first: what is on the screen is more than what is wanted (or dimmed)
    bool erasesFirst(bool settingsMode) const;
    // The full ring of the settings mode blinks as the row being set does: SETTINGS_BLINK_ON_MS shown, fading out,
    // SETTINGS_BLINK_OFF_MS hidden, fading in. rowBlinks (an edit): it takes rowLevel, the brightness of that row itself (together,
    // and a turn shows both at once); in the navigation, where no row blinks, it runs the same cycle alone. Only once the ring is
    // complete: it starts at full brightness.
    void breathe(uint32_t now, bool settingsMode, bool rowBlinks, uint8_t rowLevel);

  private:
    friend struct ProgressRingTestAccess;   // the host tests (test/stubs/ScreenControllerTestAccess.h)

    uint8_t arcTarget_ = 0;
    uint8_t arcShown_ = 0;
    float waterPart_ = 0.0f;    // the part of the circle the water has filled (showWaterSent())...
    float waterShown_ = 0.0f;   // ...and that water, ml
    bool holdArc_ = false;      // the ring shows the hold of the encoder (see showHold())
    // The blinking of the ring in the settings mode (see breathe())
    bool ringStarted_ = false;
    uint8_t ringLevel_ = 255;   // the brightness the ring has on the screen
    uint32_t ringStart_ = 0;
    uint32_t ringFrameAt_ = 0;
};
