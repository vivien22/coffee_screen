/*
  ExtractionOutcome: what an extraction gave and how it ended, as the journal, the screen and the calibration of the loss read it
  once it is over. The sequencer (ExtractionController) fills it while the extraction runs and when it ends; the values are final
  from the stop of the pump, then brought up to date once the water that came after the stop is counted.

  A flush changes nothing here: it is not an extraction, the values of the last one are kept.

  Plain data and two rules (the first reason of an end is the one kept; what makes an extraction good enough to correct the loss).
  No Arduino (test/test_extraction_outcome.cpp).
*/

#pragma once
#include <stdint.h>
#include "../../common/config/Config.h"
#include "../storage/Journal.h"   // EndReason

struct ExtractionOutcome {
  float volumeMl = 0.0f;          // estimated volume in the cup, never below 0 (in g when it was weighed). Not rounded: see the two below
  uint16_t wholeMl() const { return (uint16_t)(volumeMl + 0.5f); }           // each is rounded once, from the volume itself: the whole
  uint16_t tenths() const { return (uint16_t)(volumeMl * 10.0f + 0.5f); }    // of 36.46 is 36, not the 37 its 36.5 would give
  uint16_t durationSeconds = 0;   // from the push that started it, the pre-infusion included, the pauses left out
  float netMl = 0.0f;             // In - Out when volumeMl was last computed
  float finalInMl = 0.0f;         // In and Out when the volume was last made final (the stop, then the water after it)
  float finalOutMl = 0.0f;

  uint8_t endReason = END_NONE;   // why it ended (EndReason) and in which phase (ExtractionState): see endedBy()
  uint8_t endPhase = 0;

  bool finishedNormally = false;  // it ended in its main phase, on the target volume or by the user (finish())
  bool completed = false;         // what ran last (extraction, flush or warm up) went to its own end, not interrupted
  bool degraded = false;          // it had a pause for lack of water or an "Auto" pre-infusion at its timeout
  bool settleCut = false;         // a flush started before the water after the stop was counted
  bool settled = false;           // the water after the stop is counted (given once to whoever asks)

  // A new extraction starts. The phase of the last end and `settled` are LEFT as they are: the first is written with the next
  // reason; the second is given once to whoever asks, and one that nobody took stays true across the start.
  void begin() {
    volumeMl = 0.0f;
    durationSeconds = 0;
    netMl = 0.0f;
    finalInMl = finalOutMl = 0.0f;
    endReason = END_NONE;
    finishedNormally = false;
    completed = false;
    degraded = false;
    settleCut = false;
  }

  // The reason why the extraction ended, with the phase it was in: given by whoever ends it, the FIRST reason is kept (the end of
  // a flush that follows does not replace it)
  void endedBy(EndReason reason, uint8_t phase) {
    if (endReason == END_NONE) {
      endReason = reason;
      endPhase = phase;
    }
  }

  // This extraction can be used to correct the loss: an AUTO extraction ended normally that gave at least CALIBRATION_MIN_ML.
  // Not a MANUAL one, not one that went on in a degraded way (its loss says nothing of a normal one), not one whose count after the
  // stop was cut short (a few grams short of the cup), not one whose cup was estimated (the scale disturbed).
  bool calibratable(bool manual, bool estimated) const {
    return finishedNormally && !manual && !degraded && !settleCut && !estimated && wholeMl() >= CALIBRATION_MIN_ML;
  }
};
