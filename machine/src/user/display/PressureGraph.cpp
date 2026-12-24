// PressureGraph.cpp: see PressureGraph.h

#include "PressureGraph.h"
#include "Display.h"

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
  const bool sameCurve = curve_.recording != 0 && curve_.recording == drawnRecording_ && curve_.total == drawnTotal_;
  const bool grows = sameCurve && !eraseAround;

  // The tail that was growing had a dot at its tip: what is drawn whole takes the place of the graph, not of the rows under it
  const bool dotShown = drawnCount_ < drawnTotal_;
  if (dotShown && !grows && !eraseAround) {
    eraseUnderGraph();
  }

  drawPressureGraph(curve_, eraseAround, grows ? drawnCount_ : 0);
  if (past_) {
    drawPastCoffeeLines(pastNumber_, pastProfile_);
  }
  drawMicros_ = micros() - start;
  drawn_ = true;
  drawnCount_ = curve_.count;
  drawnTotal_ = curve_.total;
  drawnRecording_ = curve_.recording;
}

uint32_t PressureGraph::takeDrawMicros() {
  const uint32_t taken = drawMicros_;
  drawMicros_ = 0;
  return taken;
}
