/*
  ExtractionJournal: what the journal of the last extractions (storage/Journal.h) gets from the AUTO extraction in progress: its line
  and its curve (CurveRecorder). Over the same time, its samples told to the outside (LiveSamples).

  The curve is recorded from the push. Once the extraction is over and its volumes are final, the machine gives its line (capture()). It
  is written to the data flash by write(), which the machine (storage/StorageScheduler.h) calls only when a block operation (some milliseconds) can delay nothing:
  never while the pump may have to stop. The curve follows, one piece per pass (stepCurve()).

  "Manual" and "Time" are not kept: no line, no curve in the data flash, no number, no samples told. Their curve is recorded all the
  same, in RAM, for the graph on the screen only (startUnkept(), asked by the user 2026-12-26).
*/

#pragma once
#include <Arduino.h>
#include "../../common/model/MachineEvents.h"
#include "../../common/model/PressureCurve.h"
#include "../../common/model/Verdict.h"
#include "../storage/Journal.h"
#include "../storage/StorageScheduler.h"
#include "CurveRecorder.h"
#include "LiveSamples.h"

class ExtractionJournal : public JournalWrites {
  public:
    // events: who is told the samples and their end (model/MachineEvents.h)
    explicit ExtractionJournal(MachineEvents &events) : events_(events), samples_(events) {}

    const Journal &journal() const { return journal_; }   // read by the serial console

    // Before an extraction starts, the pump still off: the line of the previous extraction is written if it was not, and its curve
    // finished (its buffer is used again). The only writes of the data flash at a start: never once the pump runs.
    void prepare();

    // An AUTO extraction starts (pressTime: the push), tempStart: the temperature shown then. prepare() was called before the pump
    // started; nothing is written here.
    void start(uint32_t pressTime, uint8_t tempStart);

    // An extraction that the journal does not keep starts ("Manual", "Time"): its curve is only for the screen. After prepare() too: the
    // recorder is the same, and the curve of the last coffee may still have been in it, waiting to be written.
    void startUnkept(uint32_t pressTime);
    // It is over (does nothing if the last extraction is one that is kept: capture() ends that one)
    void endUnkept() {
      if (last_ != LAST_KEPT) recorder_.stop();
    }

    // Nothing has started after all: no curve, and no line will come
    void forget();

    // Called on every pass: the flow In and Out (does nothing unless an extraction is recorded)
    // consoleFree: the console is not sending the journal (LiveSamples.h)
    // weightG: the weight in the cup since the start, nullptr without one
    // bar: the pressure now, nullptr without the transducer
    // pumpLevel: the level of the pump now (%)
    // setpointBar: the setpoint of the pressure now, nullptr when no phase regulates it
    // celsius: the temperature shown, nullptr without a valid one; heaterPercent: the power asked of the heater
    void record(uint32_t now, bool consoleFree, float inMl, float outMl, const float *weightG, const float *bar, uint8_t pumpLevel,
                const float *setpointBar, const float *celsius, uint8_t heaterPercent) {
      recorder_.update(now, inMl, outMl, weightG, bar, pumpLevel, setpointBar, celsius, heaterPercent);
      if (recorder_.recording() && waiting_) {   // (the bridge keeps the samples of the coffees of the journal: none of the others)
        samples_.update(now, consoleFree, inMl, outMl, weightG, bar, pumpLevel, setpointBar, celsius, heaterPercent);
      }
    }

    // The extraction paused this long (no water): the curve goes on after it, without it
    void skipCurve(uint32_t ms) {
      recorder_.skip(ms);
      samples_.skip(ms);
    }

    // The pressure of the extraction in progress or of the last one, and its setpoint, for the screen; the one of "Manual" and
    // "Time" too. Empty after a start that was refused (forget()): the buffer still holds the curve of an OLDER extraction then,
    // which must not pass for this one.
    PressureCurve pressureCurve() const {
      PressureCurve curve;
      if (last_ != LAST_NONE) {
        curve.tenths = recorder_.pressures();
        curve.setpoints = recorder_.setpoints();
        curve.count = recorder_.count();
        curve.version = recorder_.version();
        curve.recording = recorder_.recordingId();
      }
      return curve;
    }

    // How the last extraction ran, from its final values on (capture()); nothing before, nor for one that is not journalled
    Verdict verdict() const { return verdict_; }

    // The number of the line of the last extraction, once it is in the journal; -1 otherwise, and after one that is not journalled
    int16_t lastSequence() const { return last_ == LAST_KEPT && !waiting_ && !writePending_ ? sequence_ : -1; }

    // The extraction started waits for its line
    bool waiting() const { return waiting_; }

    // The line of the extraction, its values final (the sequence, the temperature at the start and the weight are set here): the
    // recording of the curve stops, the line waits for write()
    void capture(const JournalEntry &entry);

    bool writePending() const override { return writePending_; }

    // The line goes to the journal (one block operation of the data flash); its curve is written by the next stepCurve().
    // false: it could not be written, it still waits
    bool write() override;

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

    // The samples of the last extraction are over, told once: kept with the number of its line if it went to its end, dropped otherwise.
    // idle: nothing runs and nothing is about to (MachineEvents.h)
    void tellSamplesOver(bool idle) override;

    bool curvePending() const override { return journal_.curvePending(); }
    bool stepCurve() override { return journal_.stepCurve() != Journal::CURVE_REFUSED; }

  private:
    void begin(uint32_t pressTime) {
      recorder_.begin(pressTime);
      verdict_ = Verdict();
    }

    MachineEvents &events_;
    Journal journal_;
    CurveRecorder recorder_;
    LiveSamples samples_;
    JournalEntry entry_ = {};
    Verdict verdict_;
    uint8_t tempStart_ = 0;
    bool waiting_ = false;        // an AUTO extraction was started and is not in the journal yet
    bool writePending_ = false;   // its line is made (entry_) and waits for write()
    bool samplesOpen_ = false;    // the end of the samples of entry_ is not told yet (tellSamplesOver())
    bool changed_ = false;        // the journal changed since takeChanged()
    // What the last extraction started left (see pressureCurve() and lastSequence())
    enum Last : uint8_t {
      LAST_NONE,          // nothing has started, or a start that was refused: the recorder holds no curve to show
      LAST_SCREEN_ONLY,   // "Manual", "Time": the recorder holds its curve, for the screen only
      LAST_KEPT           // one for the journal: the recorder holds its curve, sequence_ is its number once its line is written
    };
    Last last_ = LAST_NONE;
    uint8_t sequence_ = 0;        // of the line written, for its curve
};
