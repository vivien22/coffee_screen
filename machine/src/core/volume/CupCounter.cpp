#include "CupCounter.h"
#include "../../common/config/Debug.h"

CupCounter::CupCounter(FlowSensor &flow) :
  flowVolume_(flow),
  scaleVolume_(flowVolume_, scale_),
  volume_(&flowVolume_)
{
}

void CupCounter::start(uint32_t now, bool weigh) {
  // The source of the cup: the scale if a weight came a moment ago (it is kept to the end, see update()), else the flow sensors.
  // The measure of the previous stop ends on the source that had it.
  volume_->cancelSettle();
  volume_ = (weigh && scaleVolume_.ready(now)) ? (Volume *)&scaleVolume_ : (Volume *)&flowVolume_;
  scaleLost_ = false;
  startedWeighed_ = (volume_ == &scaleVolume_);
  volume_->begin();   // the counters restart
}

void CupCounter::update(uint32_t now, bool pressurePhase, bool running) {
  volume_->update(now, pressurePhase);

  // The scale is lost during the extraction (the cup off it or no weight for SCALE_DISTURB_MAX_MS): it goes on with the flow sensors, which have
  // counted since the start (no jump of the water; the cup becomes In - Out - loss). Never the other way: the target must stay compared
  // with the same measure.
  if (volume_ == &scaleVolume_ && running && !scaleVolume_.healthy()) {
    volume_ = &flowVolume_;
    scaleLost_ = true;
    DEBUG_PRINTLN(F("Scale lost: the flow sensors go on"));
  }
}

void CupCounter::watchPuck(uint32_t now, uint32_t elapsedMs, float bar, bool valid) {
  flowVolume_.watchPressure(elapsedMs, bar, valid);
  float grams;
  if (startedWeighed_ && !scaleVolume_.disturbed() && scaleCupGrams(now, grams)) {
    flowVolume_.weighFirstDrop(elapsedMs, grams);   // the scale shows the true first drop, to learn it (FirstDrop.h)
  }
}
