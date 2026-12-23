/*
  ExtractionJournal: what the journal of the last extractions (storage/Journal.h) gets from the AUTO extraction in progress: its line
  and the curve of its flow In and Out (FlowRecorder).

  The curve is recorded from the push. Once the extraction is over and its volumes are final, the machine gives its line (capture()). It
  is written to the data flash by write(), which the machine (storage/StorageScheduler.h) calls only when a block operation (some milliseconds) can delay nothing:
  never while the pump may have to stop. The curve follows, one piece per pass (stepCurve()). MANUAL extractions are not kept.
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/PressureCurve.h"
#include "../storage/Journal.h"
#include "../storage/StorageScheduler.h"
#include "FlowRecorder.h"

class ExtractionJournal : public JournalWrites {
  public:
    const Journal &journal() const { return journal_; }   // read by the serial console

    // Before an extraction starts, the pump still off: the line of the previous extraction is written if it was not, and its curve
    // finished (its buffer is used again). The only writes of the data flash at a start: never once the pump runs.
    void prepare();

    // An AUTO extraction starts (pressTime: the push), tempStart: the temperature shown then. prepare() was called before the pump
    // started; nothing is written here.
    void start(uint32_t pressTime, uint8_t tempStart);

    // The extraction will not go to the journal (it became a MANUAL one)
    void forget();

    // Called on every pass: the flow In and Out (does nothing unless an extraction is recorded)
    // weightG: the weight in the cup since the start, nullptr without one
    // bar: the pressure now, nullptr without the transducer
    // pumpLevel: the level of the pump now (%)
    // setpointBar: the setpoint of the pressure now, nullptr when no phase regulates it
    // celsius: the temperature shown, nullptr without a valid one; heaterPercent: the power asked of the heater
    void record(uint32_t now, float inMl, float outMl, const float *weightG, const float *bar, uint8_t pumpLevel,
                const float *setpointBar, const float *celsius, uint8_t heaterPercent) {
      recorder_.update(now, inMl, outMl, weightG, bar, pumpLevel, setpointBar, celsius, heaterPercent);
    }

    // The extraction paused this long (no water): the curve goes on after it, without it
    void skipCurve(uint32_t ms) { recorder_.skip(ms); }

    // The pressure of the extraction in progress or of the last one, for the screen. Empty after one that is not journalled ("Manual",
    // "Time"): the buffer still holds the curve of an OLDER extraction then, which must not pass for this one.
    PressureCurve pressureCurve() const {
      PressureCurve curve;
      if (curveIsOfLast_) {
        curve.tenths = recorder_.pressures();
        curve.count = recorder_.count();
      }
      return curve;
    }

    // The coffee before the one of pressureCurve() (Journal::readLastPressures()), for the screen too: read from the data flash once per
    // extraction, then kept here, so that the journal can take the new curve and the graph can be drawn again (after a flush) without
    // another reading. Reads only when there is a curve to compare with, and not twice: true if this call has read (some tens of
    // milliseconds: the machine calls it once the pump is off).
    bool readPrevious();
    bool previousRead() const { return previousRead_; }
    PressureCurve previousCurve() const {   // empty: none, or not read yet
      PressureCurve curve;
      if (previousCount_ > 0) {
        curve.tenths = previous_;
        curve.count = previousCount_;
      }
      return curve;
    }

    // The number of the line of the last extraction, once it is in the journal; -1 otherwise, and after one that is not journalled
    int16_t lastSequence() const { return curveIsOfLast_ && !waiting_ && !writePending_ ? sequence_ : -1; }

    // The extraction started waits for its line
    bool waiting() const { return waiting_; }

    // The line of the extraction, its values final (the sequence, the temperature at the start and the weight are set here): the
    // recording of the curve stops, the line waits for write()
    void capture(const JournalEntry &entry);

    bool writePending() const override { return writePending_; }

    // The line goes to the journal (one block operation of the data flash); its curve is written by the next stepCurve(), with
    // JOURNAL_CURVE_TAIL once it is recorded to its end
    void write() override;

    // The cup weight entered in CAL, in the line of the last extraction (written first if it was not)
    void setLastCal(uint8_t weight);

    // The weight of the cup measured by the scale, in the line that waits for write() (nothing if none waits): no write of its own
    void setPendingCal(uint8_t weight) {
      if (writePending_) entry_.cal = weight;
    }

    // true once after a line was written or changed (CAL): the machine then tells whoever keeps a copy of the journal, once
    // writePending() and curvePending() are over
    bool takeChanged() override {
      const bool changed = changed_;
      changed_ = false;
      return changed;
    }

    bool curvePending() const override { return journal_.curvePending() || tailDone(); }
    void stepCurve() override {
      if (tailDone()) closeCurve();   // no write of its own: the block operation is the one below
      journal_.stepCurve();
    }

  private:
    // The curve recorded after its line (JOURNAL_CURVE_TAIL) is full, and the line is in the journal
    bool tailDone() const { return tail_ && !writePending_ && !recorder_.recording(); }
    void closeCurve();             // ends the recording: the curve goes to the journal by the next stepCurve()
    Journal journal_;
    FlowRecorder recorder_;
    JournalEntry entry_ = {};
    uint8_t tempStart_ = 0;
    bool waiting_ = false;        // an AUTO extraction was started and is not in the journal yet
    bool writePending_ = false;   // its line is made (entry_) and waits for write()
    bool changed_ = false;        // the journal changed since takeChanged()
    bool tail_ = false;           // the line is made, the curve is still recorded (JOURNAL_CURVE_TAIL)
    bool curveIsOfLast_ = false;  // the recorder holds the curve of the last extraction started (see pressureCurve())
    uint8_t sequence_ = 0;        // of the line written, for its curve
    // The previous coffee (previousCurve()). A copy: the buffer of the recorder holds the curve of the last one.
    uint8_t previous_[CURVE_SAMPLES] = {};
    uint16_t previousCount_ = 0;
    bool previousRead_ = false;   // looked for since the last start (found or not)
};
