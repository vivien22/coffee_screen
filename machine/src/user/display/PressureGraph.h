/*
  PressureGraph: the graph of the pressure of the last extraction, on the result screen, in place of the temperature row.

  It knows what is wanted (the curve, how much of its width is still to come) and whether it is drawn as it is wanted, so that it is drawn
  once per change and not in every pass: drawn in one go, without a fade (decided by the user 2026-12-23). Its first drawing shows the
  extraction up to the stop, with the room of its tail empty on the right (the last drops are still counted, the pressure falls); a
  second one, once the tail is known, fills it. The setpoint the profile asked for is a grey area under the line (asked by the user 2026-12-23).

  Another curve is another version (model/PressureCurve.h), whatever its number of samples and its place in the memory.

  ScreenController owns it and decides what the top of the screen holds, the graph or something else: see Top there. It keeps no copy of
  the samples (model/PressureCurve.h): show() is called in every pass and refreshes the pointer. The pixels are drawn by
  drawPressureGraph() (DisplayGraph.cpp).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/PressureCurve.h"

class PressureGraph {
  public:
    // The curve wanted; total: the samples its whole width stands for (more than the curve has while its tail is to come). A curve that
    // makes no line (none, or a single sample) is no graph. awaited: another curve is being read, the graph waits for it. Call it on
    // every pass: only a change is drawn.
    void show(const PressureCurve &curve, uint16_t total, bool awaited);
    // The next curve shown is the one of this past coffee: it is drawn with two lines over it, the number of the coffee in the journal and
    // the profile it ran (nullptr: not known). They come with the version of that curve, and go with it.
    void showPastCoffee(uint8_t number, const char *profile);
    void clear() { show(PressureCurve(), 0, false); }

    bool wanted() const { return curve_.tenths != nullptr; }
    bool pending() const { return wanted() && !drawn_; }   // the screen does not show it as it is wanted
    bool ready() const { return pending() && !awaited_; }  // draw() can be called
    bool ofPastCoffee() const { return past_; }            // drawn with its two lines, in place of the name of the profile in use

    // eraseAround: the place holds something else than a graph, which is erased first
    void draw(bool eraseAround);
    void erased() { drawn_ = false; }   // the place was erased, or drawn as something else
    uint32_t takeDrawMicros();   // the time of the last draw(), once: 0 until the next one

  private:
    PressureCurve curve_;
    bool awaited_ = false;
    bool past_ = false;               // the curve is the one of a past coffee, with its two lines
    uint8_t pastNumber_ = 0;
    const char *pastProfile_ = nullptr;
    uint16_t total_ = 0;
    bool drawn_ = false;              // the screen shows the curve wanted, with its end (another one may be there, to be drawn over)
    uint32_t drawMicros_ = 0;
};
