/*
  PressureGraph: the graph of the pressure of an extraction, in place of the temperature row: the one that runs, the one of the result, or a
  past coffee.

  It knows what is wanted (the curve) and whether it is drawn as it is wanted, so that it is drawn
  once per change and not in every pass, without a fade (decided by the user 2026-12-23). Its first drawing shows the
  extraction up to the stop, with the room of its tail empty on the right (the last drops are still counted, the pressure falls). The
  tail then grows with each sample (asked by the user 2026-12-24): only the columns it adds are drawn, the rest of the graph stays as it
  is. While it grows a cream dot sits on its last sample (GRAPH_DOT_SIZE, asked by the user 2026-12-24); the finished graph has none. The
  setpoint the profile asked for is a grey area under the line (asked by the user 2026-12-23).

  While the extraction runs the same graph is on the screen in live (asked by the user 2026-12-26), in a width that grows by steps
  (LIVE_GRAPH_SECONDS). Another step moves everything that is drawn: drawPart() then draws the graph again a few columns per pass, from the
  left, over the old one, because the pump is on and must not wait for a whole graph (about 26 ms on the board).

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
    // The curve wanted. One that makes no line (none, or a single sample) is no graph. awaited: another curve is being read, the graph
    // waits for it. Call it on every pass: only a change is drawn.
    void show(const PressureCurve &curve, bool awaited);
    // The next curve shown is the one of this past coffee: it is drawn with two lines over it, the number of the coffee in the journal and
    // the profile it ran (nullptr: not known). They come with the version of that curve, and go with it.
    void showPastCoffee(uint8_t number, const char *profile);
    void clear() { show(PressureCurve(), false); }

    bool wanted() const { return curve_.tenths != nullptr; }
    bool pending() const { return wanted() && !drawn_; }   // the screen does not show it as it is wanted
    bool ready() const { return pending() && !awaited_; }  // draw() can be called
    bool ofPastCoffee() const { return past_; }            // drawn with its two lines, in place of the name of the profile in use

    // eraseAround: the place holds something else than a graph, which is erased first
    void draw(bool eraseAround);
    // The same for an extraction that runs, over a graph or an erased place: the columns of the new samples, or the next part of a graph
    // to draw whole. Call it in every pass while pending().
    void drawPart();
    // The frame alone, once, over an erased place: before the first curve of an extraction that runs. Nothing over a graph, or a part of one.
    void drawFrame();
    void drawAgain() { drawn_ = false; }   // what is around the graph changes: it is to be drawn once more, even if its curve is the same
    bool leftOver() const { return !wanted() && (drawnTotal_ > 0 || partEnd_ > 0); }   // no graph is wanted, one is on the screen
    void erased() { drawn_ = false; drawnCount_ = drawnTotal_ = 0; partEnd_ = 0; framed_ = false; }   // the place was erased, or drawn as something else
    uint32_t takeDrawMicros();   // the time of the last draw() or drawPart(), once: 0 until the next one

  private:
    void keepDrawn(uint16_t count);
    bool sameAsDrawn() const { return curve_.recording != 0 && curve_.recording == drawnRecording_ && curve_.total == drawnTotal_; }

    PressureCurve curve_;
    bool awaited_ = false;
    bool past_ = false;               // the curve is the one of a past coffee, with its two lines
    uint8_t pastNumber_ = 0;
    const char *pastProfile_ = nullptr;
    bool drawn_ = false;              // the screen shows the curve wanted, with its end (another one may be there, to be drawn over)
    // What the last drawing has left on the screen, 0 samples for nothing: the same curve in the same width is drawn from there
    uint16_t drawnCount_ = 0;
    uint16_t drawnTotal_ = 0;
    uint16_t drawnRecording_ = 0;
    // A graph being drawn by parts: the columns done (0: none is), and the curve they show, without the samples that came since
    int16_t partEnd_ = 0;
    uint16_t partCount_ = 0, partTotal_ = 0, partRecording_ = 0;
    uint32_t drawMicros_ = 0;
    bool framed_ = false;             // drawFrame() is on the screen, or was before the graph drawn over it
};
