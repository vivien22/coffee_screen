/*
  PressureGraph: the graph of the pressure of the last extraction, on the result screen, in place of the temperature row.

  It knows what is wanted (the curve, how much of its width is still to come) and what the screen holds, so that the graph is drawn once
  per change and not in every pass: drawn in one go, without a fade (decided by the user 2026-12-23). Its first drawing shows the
  extraction up to the stop, with the room of its tail empty on the right (the last drops are still counted, the pressure falls); a
  second one, once the tail is known, fills it. The coffee before it is a grey area under the line (asked by the user 2026-12-23).

  ScreenController owns it and decides when it is shown rather than the temperature row: see graphShown() there. It keeps no copy of
  the samples (model/PressureCurve.h): show() is called in every pass and refreshes the pointer. The pixels are drawn by
  drawPressureGraph() (DisplayGraph.cpp).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/PressureCurve.h"

class PressureGraph {
  public:
    // The curve wanted; total: the samples its whole width stands for (more than the curve has while its tail is to come). A curve that
    // makes no line (none, or a single sample) is no graph. previous: the coffee before it, empty for none; previousAwaited: it is not
    // known yet, the graph waits for it. Call it on every pass: only a change is drawn.
    void show(const PressureCurve &curve, uint16_t total, const PressureCurve &previous, bool previousAwaited);
    // The next curve shown is another one, even with as many samples: it is drawn
    void redraw() { drawn_ = false; }
    void clear() { show(PressureCurve(), 0, PressureCurve(), false); }

    bool wanted() const { return curve_.tenths != nullptr; }
    bool pending() const { return wanted() && !drawn_; }   // the screen does not show it as it is wanted
    bool ready() const { return pending() && !previousAwaited_; }  // draw() can be called

    // The place of the graph no longer holds the temperature row: the graph is there, or what was there before it waits to be drawn over.
    // Whoever draws the temperature row again first draws the whole place again.
    bool holdsPlace() const { return holdsPlace_; }
    void takePlace() { holdsPlace_ = true; }
    void leavePlace();   // the place was erased, or drawn as something else

    void draw();
    uint32_t takeDrawMicros();   // the time of the last draw(), once: 0 until the next one

  private:
    PressureCurve curve_;
    PressureCurve previous_;
    bool previousAwaited_ = false;
    uint16_t total_ = 0;
    bool drawn_ = false;
    bool onScreen_ = false;     // a graph is on the screen (perhaps not the one wanted now): it can be drawn over
    bool holdsPlace_ = false;
    uint32_t drawMicros_ = 0;
};
