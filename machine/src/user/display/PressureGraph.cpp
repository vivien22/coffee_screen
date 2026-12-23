// PressureGraph.cpp: see PressureGraph.h

#include "PressureGraph.h"
#include "Display.h"

void PressureGraph::show(const PressureCurve &curve, uint16_t total) {
  if (!curve.tenths || curve.count < 2) {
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
  drawPressureGraph(curve_.tenths, curve_.count, total_, !onScreen_);
  drawn_ = true;
  onScreen_ = true;
  holdsPlace_ = true;
}
