/*
  ProgressRing: the ring around the screen.

  It is the progress arc of what runs (a coffee: the water, the weight, then the time of the last drops, see fill(); a flush, a warm up,
  the hold of the encoder: a fraction from 0 to 1), and the ring of the settings mode: one part per parameter, the one of the parameter
  reached lit, and in the edit a gauge of the value.

  With the result of a coffee or a past one, once nothing else has it: the scale of its flow, on its lower half (showScale()).

  It is made of ARC_SEGMENTS slices (see Config.h). The progress arc: arcTarget_ slices are wanted, arcShown_ are on the screen; a smaller
  target (or the end) erases the ring first, but for showStep(). The arc grows a few slices at a time (step()), so that the loop goes on between two calls.
  A dot sits at its tip (ARC_DOT_SIZE), and at the tip of the gauge of the settings mode: when it moves, the slices under its old and its
  new place are drawn again.
  The settings mode: every slice has the look it should have (settingsLook()), and those that have another one are drawn again. The
  parts appear at once (at a click, just after the first step of the fade of the part that is left; over the ring filled by the hold
  too); when the mode is left, what is lit fades out and the rest goes at once (leaveSettings()); the gauge grows from 12 o'clock when
  an edit starts, then glides to each new value (SETTINGS_RING_GLIDE_MS).

  Two states say where it is, apart from each other: which ring is on the SCREEN (OnScreen), and how far the last CHANGE of the settings
  ring is from being drawn (Change). Neither follows from the other: the parts are told before the mode is drawn.

  ScreenController owns it, says what the ring has to show and calls step() on every pass of the usual screen. This class knows nothing
  of the rest of the screen nor of the settings: it is given the settings mode, a count, a place, a fraction. It draws through Display.h.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../common/model/Verdict.h"
#include "Display.h"   // ArcLook

class ProgressRing {
  public:
    // The arc of a coffee: one circle, that several measures fill one after the other. "amount" of the measure "by" is there, the circle is
    // full at "needed" (over 0). It never goes back nor jumps before clear(): another measure goes on from where the arc is, and so does
    // another "needed".
    enum FilledBy : uint8_t { BY_WATER, BY_WEIGHT, BY_TIME };
    void fill(FilledBy by, float amount, float needed);
    // done goes from 0 to 1. The arc only goes back for a real drop (a new extraction), not for the noise of the sensors.
    void showProgress(float done);
    // The same for circles that follow one another ("Clean", one per phase): it goes back to a smaller part by a few segments a pass, over the faint
    // circle that stays, instead of the ring erased then drawn whole: two long passes, here with the pump on. Until clear().
    void showStep(float done);
    // The circle of a coffee that starts, before anything fills it: faint, its dot at 12 o'clock, drawn whole by the next step() that has nothing
    // to erase (the fade of leaveSettings() ends first). Until clear(), or dropEmpty() while nothing has filled it: it then goes.
    void showEmpty() { empty_ = true; }
    void dropEmpty() { empty_ = false; }
    bool hasArc() const { return onScreen_ == ARC && shown_[0] != ARC_OFF; }   // the progress arc is on the screen, empty or not
    // No arc wanted: the end of what ran, or the ring emptied for what starts. Erased by the next step(), the fade of leaveSettings() too.
    void clear();

    // The hold of the encoder (nothing running): the ring fills with the time held. clearHold() empties it if it still shows the
    // hold; dropHold() leaves the ring to what has taken it over (an extraction started).
    void showHold(float done);
    void clearHold();
    void dropHold() { holdArc_ = false; }

    // The scale of a coffee (decided by the owner 2026-12-29): three parts, slow, normal and fast, on the lower half of the ring; the one of this
    // coffee is lit, with a dot at its flow. A verdict of NONE: no scale. Whatever else wants the ring has it first: the scale waits, or goes and comes
    // back. It comes, changes and goes a part per step(), at once for the eye: a start over it has the pump on.
    void showScale(const Verdict &verdict);
    bool hasScale() const { return scale_.speed != Verdict::NONE || onScreen_ == SCALE; }   // (or what is left of one)

    // The screen was cleared (or the ring is not on it): the ring is drawn again as it is wanted by the next step()
    void redrawn();

    // The settings mode (decided by the user 2026-12-23): what the ring shows in it, drawn by step() while the mode is on.
    // The navigation: "count" equal parts, one per parameter, the first from 12 o'clock; the one at "place" (from 0) is lit, the others
    // are faint, one slice of background between two. It is lit at once, the one it replaces fades out. Two are never at full
    // brightness: the first step of the fade has its pass, and the new part is lit in the next one.
    void showParts(uint8_t count, uint8_t place);
    // The edit: the whole circle faint, lit from 12 o'clock up to the value: "part" of SETTINGS_GAUGE_FULL. From 0 when the edit starts.
    // glide false: it is at "part" at once (the hold of the select button, which moves by itself)
    void showGauge(uint16_t part, bool glide = true);

    // The settings mode is left: what is lit (a part, or the gauge) fades out, as the part that is left by a click but down to the background; the
    // faint circle and the dot go at once, with its first step. Whatever wants the ring meanwhile ends the fade: clear(), an arc.
    void leaveSettings();

    // What is missing is drawn, at most "most" slices (ARC_SEGMENTS or more: all of it now, no glide). settingsMode: the ring is the one
    // of the settings mode, else the progress arc.
    void step(uint8_t most, bool settingsMode);
    // The next step() changes the whole ring, in one go (erased, another ring in the settings mode): it is long, nothing else is drawn in
    // that pass
    bool changesAtOnce(bool settingsMode) const;
    // A part fades out (settings mode), or what was lit when the mode was left
    bool fading() const { return left_.level > 0 && (onScreen_ == LEAVING || (onScreen_ == SETTINGS && !gaugeWanted_)); }
    bool leaving() const { return onScreen_ == LEAVING; }

  private:
    friend struct ProgressRingTestAccess;   // the host tests (test/stubs/ScreenControllerTestAccess.h)

    // The ring on the screen
    enum OnScreen : uint8_t {
      ARC,        // the progress arc, or nothing
      SETTINGS,   // the one of the settings mode; the mode is over and no fade of its exit runs (clear()): the next step() erases it
      SCALE,      // the scale of a coffee, or what is left of it
      LEAVING     // the one of the settings mode, whose lit slices fade out: the mode was left
    };
    // What was asked of the settings ring (showParts(), showGauge()) and the screen
    enum Change : uint8_t {
      DRAWN,       // the screen has it
      TO_DRAW,     // the next step() draws it
      DIM_FIRST    // a click: the next step() dims the part that is left, the one after lights the new part
    };

    bool scaleWanted() const { return scale_.speed != Verdict::NONE && arcTarget_ == 0 && !empty_; }
    ArcLook scaleLook(uint8_t slice) const;
    uint8_t scaleDot() const;                      // the place of its dot
    bool stepScale();                              // one of its parts; false: nothing was left to draw
    void moveGauge(uint8_t most);
    void fadeLeftPart(uint8_t most);
    void drawChanges(bool unlitOnly = false);
    ArcLook wantedLook(uint8_t slice) const;       // of the ring that is on the screen
    ArcLook settingsLook(uint8_t slice) const;     // what the settings mode wants of a slice
    ArcLook leavingLook(uint8_t slice) const;      // what the fade of leaveSettings() wants of it
    uint8_t dotWanted() const;                     // the place of the dot at the tip of the arc or of the gauge, or ARC_NO_DOT
    void forget();                                 // nothing of the ring is on the screen

    ArcLook shown_[ARC_SEGMENTS] = {};   // what each slice is on the screen (ARC_OFF at first)

    uint8_t dotShown_ = ARC_NO_DOT;      // where the dot is on the screen
    OnScreen onScreen_ = ARC;

    // The progress arc
    uint8_t arcTarget_ = 0;
    uint8_t arcShown_ = 0;      // (0 while the ring is the one of the settings mode)
    float filled_ = 0.0f;       // the part of the circle that fill() has filled...
    float amountShown_ = 0.0f;  // ...up to this amount...
    FilledBy filledBy_ = BY_WATER;   // ...of this measure
    bool circles_ = false;      // showStep(): a smaller target unwinds the arc, it does not erase the ring
    bool empty_ = false;        // showEmpty()
    bool holdArc_ = false;      // the arc wanted is the hold of the encoder (see showHold()): a mark for clearHold(), nothing else looks at it

    Verdict scale_;             // of the coffee shown (see showScale())

    // The settings mode (see showParts() and showGauge())
    Change change_ = DRAWN;
    bool gaugeWanted_ = false;     // the gauge, else the parts
    uint8_t parts_ = 0;            // (0: not told yet)
    uint8_t place_ = 0;
    struct {
      uint8_t slices = 0;          // lit now...
      uint8_t target = 0;          // ...and for the value
      uint8_t from = 0;            // the glide between the two: where it started, when
      uint32_t start = 0;
    } gauge_;
    // What was lit and fades out: a part left by a click, or all of it when the mode is left (LEAVING)
    struct {
      uint8_t part = 0;            // (of the click)
      uint8_t level = 0;           // its brightness, 0 once it is faint
      uint32_t at = 0;             // when it was left
    } left_;
};
