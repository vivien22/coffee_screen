/*
  ScreenFeed: what the screen shows of the machine, read from the snapshot.

  Once per pass, after MachineControl::takeSnapshot(), the interface (ui/UserInterface) gives the snapshot (model/MachineSnapshot.h) to this class, which
  tells the screen what to show: the state of the extraction (its values, its tag, the progress arc, the result kept on the screen,
  the weight and the battery of the scale) and the status (temperature, heater dot, settings mode, pressure). It reads nothing else
  of the machine: the snapshot for what the machine is; for what the user is doing, the draft (ui/ParameterEditor) and the settings
  mode (ui/UserInput). On the ESP32 it will belong to the interface task, which will read a copy of the snapshot under a mutex at the pace of the screen.

  It keeps what only the screen needs to know between two passes: whether the last pass shown had an extraction (to show its end
  once), the phase it was in, the result kept for EXTRACTION_RESULT_DISPLAY_MS, the end of the arc while the last drops
  are counted, the battery of the scale shown for a moment, the target shown a moment after a turn. The machine decides NOTHING with
  it (on the ESP32 the control task would read the state of the interface task); it is only told what the snapshot cannot
  say: the events of the user and of the console (the target was turned, the result was dropped), and the one the interface sees in it
  (a battery line came: UserInterface::followMachine()). The start of an
  extraction, a flush or a warm up is seen in the snapshot (showStart()): the control starts them without knowing the screen.

  The gestures that draw at once (the arc of the encoder held, the profile screen) still call the screen themselves (UserInterface):
  they happen in section 1 of a pass, before its snapshot, and must be seen in that very pass.

  It lives in ui/ (like ParameterPanel), so that display/ includes nothing of the control.
*/

#pragma once
#include <stdint.h>
#include "../../common/model/MachineSnapshot.h"
#include "UserInput.h"
#include "ParameterEditor.h"
#include "../display/ScreenController.h"

class ScreenFeed {
  public:
    ScreenFeed(ScreenController &screen, const ParameterEditor &editor, const UserInput &input) : screen_(screen), editor_(editor), input_(input) {}

    // Section 4 of the pass, in this order: the extraction (not in the steaming mode), then the status. Both use s.at
    // as the time of the pass.
    void showExtraction(const MachineSnapshot &s);
    void showStatus(const MachineSnapshot &s);

    // ----- What it is told -----
    void scaleBatteryArrived(uint32_t now);   // a battery line of the scale (it has just connected): shown SCALE_BATTERY_SHOW_MS
    void targetTurned(uint32_t now);          // the target was turned at rest: it stays on the screen, not the weight of the scale
    // The result of the last extraction is no longer kept: a turn over it or the settings mode, the target comes back at once (nothing if it is not shown)
    void endResult(const MachineSnapshot &s);
    // The settings were replaced (from the phone): their target, whatever was shown, a result or a past coffee
    void showTarget(const MachineSnapshot &s) { enter(SHOWN_TARGET, s); }

    // The values of an extraction are still on the screen: where a turn to the past coffees starts from
    bool resultShown() const { return shown_ == SHOWN_RESULT; }

  private:
    // What runs, whatever its phase
    enum Run : uint8_t { RUN_NONE, RUN_SHOT, RUN_FLUSH, RUN_WARM, RUN_MANUAL };
    static Run runOf(ExtractionState state);

    // What the screen shows at rest, one of the three. SHOWN_TARGET also while something runs, and in the steaming mode: nothing is kept
    // that comes back by itself after it (but for resultBeforeFlush_).
    enum Shown : uint8_t { SHOWN_TARGET, SHOWN_RESULT, SHOWN_PAST_COFFEE };
    void enter(Shown next, const MachineSnapshot &s);

    void showStart(const MachineSnapshot &s);        // an extraction, a flush or a warm up has started since the last pass shown
    void showUnit(const MachineSnapshot &s);         // g or ml
    void followScaleBattery(const MachineSnapshot &s);   // when the battery of the scale is shown
    // What the scale says in place of the volume, NO_WEIGHT / NO_BATTERY = nothing: not while something else has the field (volumeTaken())
    int16_t weightToShow(const MachineSnapshot &s) const;
    int8_t batteryToShow(const MachineSnapshot &s) const;
    bool volumeTaken(const MachineSnapshot &s) const;
    void showShotArc(const MachineSnapshot &s);      // the progress arc of a coffee while it runs...
    void followArcEnd(const MachineSnapshot &s);     // ...and while its last drops are counted
    static bool drawsLive(const MachineSnapshot &s);
    bool showsSetpoint(const MachineSnapshot &s);   // the pressure was turned a moment ago: call it once per pass
    Verdict verdictToShow(const MachineSnapshot &s) const;   // the scale on the ring
    bool endedOnTime(const MachineSnapshot &s) const;        // the tag TIME
    void showPressureGraph(const MachineSnapshot &s);   // the graph of what runs, of the result or of a past coffee, in place of the temperature

    ScreenController &screen_;
    const ParameterEditor &editor_;
    const UserInput &input_;   // the settings mode only

    bool wasExtracting_ = false;                    // to show the final values of an extraction
    ExtractionState lastState_ = EXTRACTION_IDLE;   // state seen while the extraction was active (to know what started or ended)
    bool lastUtility_ = false;                      // ...and whether it was a utility
    Shown shown_ = SHOWN_TARGET;      // the target, the values of an extraction still on the screen, or a past coffee
    bool resultBeforeFlush_ = false;  // a result was shown when the flush started: it comes back at its end. Beside shown_, not in it:
                                      // while the flush runs nothing of the rest is shown, but its screen keeps that volume and unit
    uint32_t resultShownUntil_ = 0;   // end of that display (EXTRACTION_RESULT_DISPLAY_MS after the end)
    bool wasSettling_ = false;        // the water after the stop was still counted in the last pass shown: its end brings the final volume
    bool dropsWeighed_ = false;       // the weight has taken the arc over from the water (showShotArc())
    bool arcEnds_ = false;            // the coffee has stopped and its arc is still there (followArcEnd())...
    uint32_t stoppedAt_ = 0;          // ...since then
    uint8_t pastSeen_ = 0;            // the past coffee on the screen is the one of this count (PastCoffee::changes)...
    bool pastGrams_ = false;          // ...and its unit: the snapshot may hold the next one already, not ready yet
    uint32_t targetShownUntil_ = 0;   // the target stays on the screen, not the weight of the scale, until then
    bool scaleBatteryShown_ = false;  // the battery of the scale is shown, until scaleBatteryUntil_
    uint32_t scaleBatteryUntil_ = 0;
    uint8_t pressureTurnsSeen_ = 0;   // the turns of the pressure shown so far (MachineSnapshot::pressureTurns)
    bool setpointShown_ = false;      // the setpoint of the pressure is shown in place of the measure, until setpointUntil_
    uint32_t setpointUntil_ = 0;
    bool scaleWasThere_ = false;      // the scale sent weights on the last pass
};
