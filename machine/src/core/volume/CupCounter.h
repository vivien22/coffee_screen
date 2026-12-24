/*
  CupCounter: the two sources of the volume (FlowVolume: the flow sensors, ScaleVolume: the cup weighed by the scale), the choice of
  one at the start of an extraction, the fall back to the flow sensors when the scale is lost, and what is learned on them (the stop
  delays, barloss, the first drop).

  Owned by MachineControl and given by reference to ExtractionController (the sequencer: start(), update(), source(), watchPuck()),
  ShotLearning (the learned values). The sequencer asks source() about the water and never keeps it: the fall back
  changes it in the middle of an extraction. On the ESP32 it belongs to the control task with the sequencer; sample() (a weight sent by
  the phone app) is its only input from the communication.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../hw/drivers/FlowSensor.h"
#include "Volume.h"
#include "FlowVolume.h"
#include "Scale.h"
#include "ScaleVolume.h"
#include "FirstDrop.h"

class CupCounter {
  public:
    explicit CupCounter(FlowSensor &flow);

    // ----- The sequencer (ExtractionController) only -----
    // A new extraction: the measure of the previous stop ends on the source that had it, the source is chosen (the scale if a weight
    // came a moment ago and weigh: the AUTO extractions; the warm up counts the water), its counters restart
    void start(uint32_t now, bool weigh);
    // Every pass: the source follows the scale (the machine has read the flow sensor before); then, while something runs,
    // the fall back to the flow sensors if the scale is lost
    void update(uint32_t now, bool running);
    // The source of the extraction in progress (or the last one). Do not keep it: the fall back changes it in the middle of a coffee
    Volume &source() { return *volume_; }
    // The first drop is counted in this extraction (read from its profile, ShotProfile.h)
    void useFirstDrop(bool on) { flowVolume_.useFirstDrop(on); }
    // The pressure says when the puck is full (FlowVolume::watchPressure()); a weighed extraction also weighs the true first drop, to
    // learn it (FirstDrop.h). elapsedMs: the time of the extraction, its pauses left out. Called by the sequencer in an AUTO extraction.
    void watchPuck(uint32_t now, uint32_t elapsedMs, float bar, bool valid);
    // The water of the flow sensors (In - Out), also in a weighed extraction: what the regulation of the pump measures
    float sensorWaterMl() { return flowVolume_.waterMl(); }
    // The result is an estimate: weighed, the cup was disturbed at its end; not weighed, the pressure never said that the puck was full
    // (FlowVolume::estimated()). It calibrates nothing.
    bool estimated() const { return weighed() ? scaleVolume_.estimated() : flowVolume_.estimated(); }

    // ----- The source of the extraction in progress (or the last one) -----
    // Measured by the scale, to its end: its volume is the weight in the cup. False for an extraction started without the scale, one
    // where the scale was lost (it went on with the flow sensors), the warm up.
    bool weighed() const { return volume_ == &scaleVolume_; }
    // Started on the weight, even if the scale was lost since
    bool startedWeighed() const { return startedWeighed_; }
    // The scale was lost (no weight any more, or the cup was taken, for long): it went on with the flow sensors
    bool scaleLost() const { return scaleLost_; }   // read by the tests only

    // ----- The loss -----
    // Water that does not end in the cup (puck, backflush), see Config.h: the setting of the user, given by the machine
    // It belongs to the flow sensors, whatever the source (a weighed extraction still calibrates it: see MachineControl)
    void setLossMl(float ml) { flowVolume_.setLossMl(ml); }
    float effectiveLossMl() const { return flowVolume_.effectiveLossMl(); }
    // The loss counted from 1 bar (see FlowVolume::watchPressure()), given by the machine before the start
    void setBarLossMl(float ml) { flowVolume_.setBarLossMl(ml); }
    bool countedFromPressure() const { return flowVolume_.countedFromPressure(); }
    float pressureOffsetMl() const { return flowVolume_.pressureOffsetMl(); }

    // ----- The first drop (FirstDrop.h) of the current (or last) extraction: the machine gives the values learned for the profile
    // before the start and learns from the extraction once its weight is known -----
    FirstDrop &firstDrop() { return flowVolume_.firstDrop(); }
    bool firstDropUsed() const { return flowVolume_.firstDropUsed(); }

    // ----- The stop before the target -----
    // The delay (seconds of flow) by which the pump is stopped before the target, see StopDelay.h. Each source has its own: the flow
    // sensors and the scale. The machine gives the saved ones at the start-up and saves a new one when ...Learned() says it changed.
    void setStopDelaySeconds(float seconds) { flowVolume_.setStopDelaySeconds(seconds); }
    float flowStopDelaySeconds() const { return flowVolume_.stopDelaySeconds(); }
    bool stopDelayLearned() { return flowVolume_.stopDelayLearned(); }
    void setScaleStopDelaySeconds(float seconds) { scaleVolume_.setStopDelaySeconds(seconds); }
    float scaleStopDelaySeconds() const { return scaleVolume_.stopDelaySeconds(); }
    bool scaleStopDelayLearned() { return scaleVolume_.stopDelayLearned(); }
    void setFlowLearningGain(float gain) { flowVolume_.setLearningGain(gain); }
    void setScaleLearningGain(float gain) { scaleVolume_.setLearningGain(gain); }
    // The one of the source of the last extraction (for the journal)
    float stopDelaySeconds() const { return volume_->stopDelaySeconds(); }

    // ----- The scale (Scale.h, ScaleVolume.h) -----
    // A weight sent by the phone app (grams), received now
    void sample(float grams, uint32_t now) { scale_.sample(grams, now); }
    // The scale is there: the next AUTO extraction will be stopped on the weight
    bool scaleReady(uint32_t now) const { return scaleVolume_.ready(now); }
    // The scale was asked to tare as the extraction that has just started was (at now): the tared weight that comes a moment later is
    // the new zero of the weighed cup (ScaleVolume::expectTare()). Nothing for an extraction that is not weighed.
    void expectTare(uint32_t now) {
      if (weighed()) {
        scaleVolume_.expectTare(now);
      }
    }
    // The weight of the scale as it is (not counted from the start of an extraction), for the screen used as the display of the
    // scale. scaleShown(): a weight came less than WEIGHT_DISPLAY_TIMEOUT_MS ago.
    bool scaleShown(uint32_t now) const { return scale_.recent(now, WEIGHT_DISPLAY_TIMEOUT_MS); }
    float scaleGrams() const { return scale_.grams(); }
    bool scaleFresh(uint32_t now) const { return scale_.fresh(now); }   // still sending (SCALE_TIMEOUT_MS)
    // The weight in the cup since the start of an extraction started on the weight (from its zero: the weight at the start, or the
    // tared weight that came after it); false without a recent one. For the curve of the journal, the arc, the first drop.
    bool scaleCupGrams(uint32_t now, float &grams) const {
      if (!startedWeighed_ || !scale_.fresh(now)) return false;
      grams = scale_.grams() - scaleVolume_.tareGrams();
      return true;
    }

  private:
    friend struct CupCounterTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    FlowVolume flowVolume_;     // the water of the flow sensors: always counted
    Scale scale_;               // the weights sent by the phone app
    ScaleVolume scaleVolume_;   // the cup weighed (it drives flowVolume_ too)
    Volume *volume_;            // the source: one of the two, chosen at the start (see Volume.h)
    bool scaleLost_ = false;    // see scaleLost()
    bool startedWeighed_ = false;   // see startedWeighed()
};
