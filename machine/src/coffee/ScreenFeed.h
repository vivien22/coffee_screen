/*
  ScreenFeed: what the screen shows of the machine, read from the snapshot (step 3b of logs/architecture_plan.md).

  Once per pass, after CoffeeMachine::takeSnapshot(), the machine gives the snapshot (coffee/MachineSnapshot.h) to this class, which
  tells the screen what to show: the state of the extraction (its values, its tag, the progress arc, the result kept on the screen,
  the weight and the battery of the scale) and the status (temperature, heater dot, settings mode, pressure). It reads nothing else
  of the machine: the snapshot for what the machine is, the editor (settings/ParameterEditor) for the settings in force. On the ESP32
  it will belong to the interface task, which will read a copy of the snapshot under a mutex at the pace of the screen.

  It keeps what only the screen needs to know between two passes: whether the last pass shown had an extraction (to show its end
  once), the phase it was in, the result kept for EXTRACTION_RESULT_DISPLAY_MS, the arc kept while the drops of a weighed extraction
  are measured, the battery of the scale shown for a moment, the target shown a moment after a turn. The machine reads some of it
  (resultShown(), arcOnDrops(), wasExtracting()) and tells it what the snapshot cannot say: the events of the user and of the console
  (a battery line came, the target was turned, a flush started, the result was dropped).

  The gestures that draw at once (the arc of the encoder held, the profile screen, the start of an extraction or a flush) still call
  the screen themselves (CoffeeMachine; UserInput at step 4a): they happen in section 1 of a pass, before its snapshot, and must
  be seen in that very pass.

  It lives in coffee/ (like ParameterPanel), so that display/ includes nothing of coffee/.
*/

#pragma once
#include <stdint.h>
#include "MachineSnapshot.h"
#include "../settings/ParameterEditor.h"
#include "../display/ScreenController.h"

class ScreenFeed {
  public:
    ScreenFeed(ScreenController &screen, const ParameterEditor &editor) : screen_(screen), editor_(editor) {}

    // Section 4 of CoffeeMachine::update(), in this order: the extraction (not in the steaming mode), then the status. Both use s.at
    // as the time of the pass.
    void showExtraction(const MachineSnapshot &s);
    void showStatus(const MachineSnapshot &s);

    // ----- What the machine tells it -----
    void scaleBatteryArrived(uint32_t now);   // a battery line of the scale (it has just connected): shown SCALE_BATTERY_SHOW_MS
    void targetTurned(uint32_t now);          // the target was turned at rest: it stays on the screen, not the weight of the scale
    void flushStarted() { resultBeforeFlush_ = resultShown_; }   // the result on the screen comes back at the end of the flush
    // The result of the last extraction is no longer kept (a turn over it, settings from the phone, the steaming mode left).
    // Returns whether it was on the screen.
    bool dropResult() {
      const bool was = resultShown_;
      resultShown_ = false;
      return was;
    }

    // ----- What the machine reads -----
    bool resultShown() const { return resultShown_; }       // the values of an extraction are still on the screen
    bool arcOnDrops() const { return arcOnDrops_; }         // the ring is the one of the drops after a weighed extraction
    bool wasExtracting() const { return wasExtracting_; }   // something ran in the last pass shown: its end is not shown yet

  private:
    void showWeighedArc(const MachineSnapshot &s);   // the progress arc of an extraction weighed by the scale
    void showWeightArc(const MachineSnapshot &s);    // its main phase: the weight in the cup against the target

    ScreenController &screen_;
    const ParameterEditor &editor_;

    bool wasExtracting_ = false;                    // to show the final values of an extraction
    ExtractionState lastState_ = EXTRACTION_IDLE;   // state seen while the extraction was active (to know if a flush ended)
    bool resultShown_ = false;        // the values of an extraction are still on the screen
    bool resultBeforeFlush_ = false;  // they were when the flush started: they come back at its end
    uint32_t resultShownUntil_ = 0;   // end of that display (EXTRACTION_RESULT_DISPLAY_MS after the end)
    bool arcOnDrops_ = false;         // the arc of a weighed extraction stays after its stop, while the drops are measured
    uint32_t targetShownUntil_ = 0;   // the target stays on the screen, not the weight of the scale, until then
    bool scaleBatteryShown_ = false;  // the battery of the scale is shown, until scaleBatteryUntil_
    uint32_t scaleBatteryUntil_ = 0;
    bool scaleWasThere_ = false;      // the scale sent weights on the last pass
};
