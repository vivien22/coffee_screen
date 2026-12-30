// PressureGraph.cpp: see PressureGraph.h

#include "PressureGraph.h"
#include "Display.h"
#include "Layout.h"   // the width of the graph

static const int16_t PART_WIDTH = 24;   // px of a part: 3 strips of drawPressureGraph(), an eighth of the graph, 3 to 4 ms on the board

void PressureGraph::show(const PressureCurve &curve, bool awaited) {
  awaited_ = awaited;
  if (!curve.makesLine()) {
    curve_ = PressureCurve();
    drawn_ = false;
    past_ = false;
    return;
  }

  // Another pointer alone is not a change: the recorder has moved the same samples. Another width is one, even without a new sample (the
  // measure of the last drops that ends at once).
  if (!wanted() || curve.version != curve_.version || curve.total != curve_.total) {
    drawn_ = false;
  }
  curve_ = curve;
}

void PressureGraph::showPastCoffee(uint8_t number, const char *profile) {
  past_ = true;
  pastNumber_ = number;
  pastProfile_ = profile;
}

void PressureGraph::draw(bool eraseAround) {
  const uint32_t start = micros();
  const bool grows = sameAsDrawn() && !eraseAround;

  // The tail that was growing had a dot at its tip: what is drawn whole takes the place of the graph, not of the rows under it
  const bool dotShown = drawnCount_ < drawnTotal_ || partEnd_ > 0;
  if (dotShown && !grows && !eraseAround) {
    eraseUnderGraph();
  }

  drawPressureGraph(curve_, eraseAround, grows ? drawnCount_ : 0);
  if (past_) {
    drawPastCoffeeLines(pastNumber_, pastProfile_);
  }
  drawMicros_ = micros() - start;
  keepDrawn(curve_.count);
}

void PressureGraph::drawFrame() {
  if (framed_ || drawnTotal_ > 0 || partEnd_ > 0) {
    return;
  }
  const uint32_t start = micros();
  drawPressureGraphFrame();
  framed_ = true;
  drawMicros_ = micros() - start;
}

// The screen holds the curve wanted, with that many samples
void PressureGraph::keepDrawn(uint16_t count) {
  drawnCount_ = count;
  drawnTotal_ = curve_.total;
  drawnRecording_ = curve_.recording;
  drawn_ = count == curve_.count;
  partEnd_ = 0;
}

void PressureGraph::drawPart() {
  if (sameAsDrawn()) {   // (never while parts are being drawn: nothing is whole then)
    draw(false);
    return;
  }

  const uint32_t start = micros();
  const bool goesOn = partEnd_ > 0 && partTotal_ == curve_.total && partRecording_ == curve_.recording;
  if (!goesOn) {
    partEnd_ = 0;
    partCount_ = curve_.count;
    partTotal_ = curve_.total;
    partRecording_ = curve_.recording;
    drawnCount_ = drawnTotal_ = 0;
  }

  // Every part shows the samples of the first one: those that came since are added at the end, as to any graph
  PressureCurve shown = curve_;
  shown.count = partCount_;
  const int16_t end = min((int16_t)(partEnd_ + PART_WIDTH), (int16_t)GRAPH_WIDTH);
  drawPressureGraphColumns(shown, partEnd_, end);
  partEnd_ = end;
  drawMicros_ = micros() - start;
  if (end == GRAPH_WIDTH) {
    keepDrawn(partCount_);
  }
}

uint32_t PressureGraph::takeDrawMicros() {
  const uint32_t taken = drawMicros_;
  drawMicros_ = 0;
  return taken;
}
