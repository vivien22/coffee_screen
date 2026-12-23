// PressureGraph.cpp: see PressureGraph.h

#include "PressureGraph.h"
#include "Display.h"

void PressureGraph::show(const PressureCurve &curve, uint16_t total, bool awaited) {
  awaited_ = awaited;
  if (!curve.makesLine()) {
    curve_ = PressureCurve();
    drawn_ = false;
    return;
  }

  // Another pointer alone is not a change: the recorder has moved the same samples
  if (!wanted() || curve.count != curve_.count || total != total_) {
    drawn_ = false;
  }
  curve_ = curve;
  total_ = total;
}

void PressureGraph::leavePlace() {
  drawn_ = false;
  onScreen_ = false;
  holdsPlace_ = false;
}

void PressureGraph::draw() {
  const uint32_t start = micros();
  drawPressureGraph(curve_, total_, !onScreen_);
  drawMicros_ = micros() - start;
  drawn_ = true;
  onScreen_ = true;
  holdsPlace_ = true;
}

uint32_t PressureGraph::takeDrawMicros() {
  const uint32_t taken = drawMicros_;
  drawMicros_ = 0;
  return taken;
}
