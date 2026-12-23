/*
  ProgressRing: the ring around the screen.

  It is the progress arc of what runs (an AUTO extraction: the water sent against what the target needs; a flush, a warm up, the
  hold of the encoder: a fraction from 0 to 1), and the ring of the settings mode: one part per parameter, the one of the parameter
  reached lit, and in the edit a gauge of the value.

  It is made of ARC_SEGMENTS slices (see Config.h). The progress arc: arcTarget_ slices are wanted, arcShown_ are on the screen; a smaller
  target (or the end) erases the ring first. The settings mode: every slice has the look it should have (settingsLook()), and those
  that have another one are drawn again clockwise from 12 o'clock, whatever the ring showed before (the hold of the encoder, the
  parts, the gauge): the change is swept, and so is the ring when the mode is left. It glides at a constant speed
  (SETTINGS_RING_TURN_MS). Both a few slices at a time (step()), so that the loop goes on between two calls.

  ScreenController owns it, says what the ring has to show and calls step() on every pass of the usual screen. This class knows nothing
  of the rest of the screen nor of the settings: it is given the settings mode, a count, a place, a fraction. It draws through Display.h.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "Display.h"   // ArcLook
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

    // The settings mode (decided by the user 2026-12-23): what the ring shows in it, drawn by step() while the mode is on.
    // The navigation: "count" equal parts, one per parameter, the first from 12 o'clock; the one at "place" (from 0) is lit, the others
    // are faint, one slice of background between two.
    void showParts(uint8_t count, uint8_t place);
    // The edit: the whole circle faint, lit from 12 o'clock up to the value: "part" of SETTINGS_GAUGE_FULL
    void showGauge(uint16_t part);

    // What is missing is drawn, at most "most" slices (ARC_SEGMENTS or more: all of it now, no glide). settingsMode: the ring is the one
    // of the settings mode, else the progress arc.
    void step(uint8_t most, bool settingsMode);
    // The next step() erases the progress arc first, in one go: what is on the screen is more than what is wanted
    bool erasesFirst(bool settingsMode) const;

  private:
    friend struct ProgressRingTestAccess;   // the host tests (test/stubs/ScreenControllerTestAccess.h)

    void sweep(uint8_t most);                      // step() in the settings mode
    ArcLook settingsLook(uint8_t slice) const;     // what the settings mode wants of a slice
    uint8_t slicesDue();                           // what the glide may draw in this pass
    void forget();                                 // nothing of the ring is on the screen

    ArcLook shown_[ARC_SEGMENTS] = {};   // what each slice is on the screen (ARC_OFF at first)

    uint8_t arcTarget_ = 0;
    uint8_t arcShown_ = 0;
    float waterPart_ = 0.0f;    // the part of the circle the water has filled (showWaterSent())...
    float waterShown_ = 0.0f;   // ...and that water, ml
    bool holdArc_ = false;      // the ring shows the hold of the encoder (see showHold())

    // The settings mode (see showParts() and showGauge())
    bool settingsShown_ = false;   // the ring on the screen is the one of the settings mode, not the progress arc
    bool gauge_ = false;
    uint8_t parts_ = 0;            // (0: an empty ring, not told yet or the mode is left)
    uint8_t place_ = 0;
    uint8_t gaugeSlices_ = 0;      // the slices lit by the gauge
    uint8_t sweepAt_ = ARC_SEGMENTS;   // the slices before this one are what they should be
    bool glides_ = false;          // the change is paced by the time (not a click of the navigation)
    uint32_t sweptMs_ = 0;         // the last pass of sweep()...
    uint32_t glideRest_ = 0;       // ...and the time left over by its whole slices, in ms x ARC_SEGMENTS
};
