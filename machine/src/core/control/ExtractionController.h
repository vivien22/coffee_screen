/*
  ExtractionController: the extraction state machine. It decides what the pump and the 3-way solenoid valve do;
  PumpController (pump/PumpController.h) does it: the relays, the level of the dimmer, the regulation.
  The volume in the cup and the flow of the water entering the boiler come from CupCounter (volume/CupCounter.h: the flow sensors
  or the scale), which it starts and updates in its pass.
  Knows nothing about the encoder, the heater or the screen.

  It is the SEQUENCER: the states, the starts and the stops, and the steps of a pass in their order (update()). What it sequences is
  in small files beside it, which know nothing of the states: the classes NoFlowWatch.h (the no-flow safety), PhaseSetpoint.h (the
  setpoint of a regulated pump, its transition), OnDemandWater.h (what the flush and the warm up count), PuckResistance.h,
  BlockedWay.h and WaterEnd.h; the data of ExtractionOutcome.h (what the extraction gave and how it ended); the functions of PhaseProgress.h (the
  countdowns and the progress for the screen).

  Phases of an extraction (the pre-infusion is optional, see Config.h):

      IDLE ──start()──> PREINFUSION ──> PREINFUSION_WAIT ──> RUNNING ──finish()──> FINISHED
                        (wetting,       (soaking,             (main                (or ERROR)
                         by volume)      by time)              extraction)

  The flush and the warm up of the cup are NOT part of an extraction: startFlush() and startWarm(), when nothing runs.

      finish() is the normal end of the extraction (target volume reached, or stopped by the user). The last phase may end by its duration
      too: the last drops are counted the same way, but nothing is learned from them (endOnDuration()).
      stop() ends everything at once, in any state.
      Safety: no flow while the pump runs (PREINFUSION, RUNNING, MANUAL, WARMING) for NO_FLOW_TIMEOUT_MS. In PREINFUSION and RUNNING
      (AUTO / profile, asked by the user 2026-12-06) the extraction is PAUSED: the pump stops, the valve stays as it is, the state and
      the phase are kept, until resume() (start button) goes on where it stopped. MANUAL and the warm up: stop(ERROR_NO_WATER), nothing
      can start until clearError() (start button). The time a regulated pump is stopped by its own regulation (level 0: the pressure
      over the setpoint or the limit, a choked puck) is not counted: the safety counts again from when the pump runs again.

      State              Pump   3-way valve               Ends when
      -----------------  -----  ------------------------  --------------------------------
      IDLE / FINISHED /  OFF    closed (grouphead is      -
      ERROR                     vented to the drip tray)
      PREINFUSION        ON     open (water to the puck)  pre-infusion volume reached
      PREINFUSION_WAIT   OFF    open (pressure is held)   wait time elapsed
      RUNNING            ON     open                      target volume (in the cup) reached
      MANUAL             ON     open                      stop() (second push)
      WARMING            ON     open                      the warm up volume (In - Out) reached
      FLUSHING           ON     open                      flush time elapsed

  The settings given to start(): a pre-infusion volume of 0 skips the whole pre-infusion (the wait
  too), a wait time of 0 skips only PREINFUSION_WAIT.

  PREINFUSION ends when the pre-infusion volume has entered the boiler (In - Out of the flow
  sensors, see Config.h), or after the duration of the phase in the profile. An "Auto" pre-infusion (volume PREINFUSION_AUTO) ends
  when the puck resists (PuckResistance.h); at its timeout the extraction goes on with RUNNING, the wait skipped (the target volume ends it). The timeout is the same in both cases
  (the duration of the phase, set on the phone). The target volume (in the cup) is
  checked in the phases that have a volumetric target, and in the pre-infusion and its wait with the target of the main phase that
  follows: reached there (a puck that does not resist), it ends the extraction, which then teaches nothing. The water of the
  pre-infusion is counted in the volume, as it stays in the puck. RUNNING also ends after DURATION_MAX seconds, or when stop() is called. The volume and
  the duration of the extraction are final at the end of RUNNING: a flush does not change them.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../hw/drivers/FlowSensor.h"
#include "../../common/model/ExtractionState.h"  // the phases (ExtractionState)
#include "../storage/Journal.h"   // EndReason
#include "../pump/PumpController.h"   // the pump and the valve, the regulation of the pump
#include "../volume/Volume.h"               // where the water is counted (the interface)
#include "../volume/CupCounter.h"           // the sources of the volume (flow sensors, scale), owned by the machine
#include "../../common/model/ShotProfile.h"           // the phases of the extraction (profile in the GaggiMate format)
#include "PuckResistance.h"        // the end of the "Auto" pre-infusion
#include "BlockedWay.h"            // the way out of the water is closed, told by the flow
#include "WaterEnd.h"              // the water is about to stop: the heater is told
#include "PhaseSetpoint.h"         // the setpoint of a regulated pump, with the transition of its phase
#include "OnDemandWater.h"         // what the flush and the warm up count
#include "ExtractionOutcome.h"     // what it gave and how it ended
#include "PhaseProgress.h"         // how far a phase is, for the screen
#include "NoFlowWatch.h"           // the no-flow safety: the pump runs, no water enters

class ExtractionController {
  public:
    // cup: the sources of the volume (volume/CupCounter.h), owned by the machine; the controller starts and updates it in its pass
    ExtractionController(uint8_t pumpPin, uint8_t valvePin, FlowSensor &flow, CupCounter &cup);

    // The pump and the valve are switched off.
    void begin();

    // Start a new extraction: first phase is PREINFUSION (or RUNNING if the pre-infusion time is 0).
    // Ignored if an extraction is already in progress.
    // pressTime: millis() value of the push that started the extraction (timer start).
    // values: the settings of the menu, read here and nowhere else: a change during the extraction is for the next one.
    // source: a profile marked "menu" (makeMenuProfile()), 0 = the AUTO one
    void start(uint32_t pressTime, const MenuValues &values, const ShotProfile *source = 0);

    // Start an extraction from any profile (the AUTO one of start() is made by makeAutoProfile()): the phases are run in order from the
    // first. The targets are those of the GaggiMate format: "pumped" counts the water (In - Out) since the START OF THE PHASE, as
    // GaggiMate does, so a profile written for it ends its phases at the same moments. The volume target of a brew phase is replaced on
    // every pass by the target volume given to update(). Ignored if an extraction is in progress, or the profile has no phase.
    void startProfile(uint32_t pressTime, const ShotProfile &profile);

    // The pressure of the transducer (drivers/PressureSensor.h), given by the machine on every pass before update(): filtered (bar),
    // its rate (bar/s), and whether it can be trusted (read, not faulty). Without it the pressure targets are never reached (the
    // phases end on their duration), an "Auto" pre-infusion is judged by the flow (PuckResistance.h), a PRESSURE pump runs at PUMP_LEVEL_FULL (the OPV limits the pressure, as on a machine without the transducer)
    // and the pressure limit of a FLOW pump is not applied. The programme of a utility has its own rules: BlockedWay.h, limitBlindPump().
    void setPressure(float bar, float rateBarPerS, bool valid) {
      pressureBar_ = bar;
      pressureRate_ = rateBarPerS;
      pressureValid_ = valid;
    }

    // The profile of the extraction in progress (or the last one)
    const ShotProfile &profile() const { return profile_; }
    uint8_t phaseIndex() const { return phaseIndex_; }   // of profile()

    // The setpoint of the pump now, in a phase that regulates it (with its transition): bar for a PRESSURE pump, ml/s for a FLOW pump,
    // the flow measured for a CONSTANT_FLOW pump (0 while it is measured) or a HELD_FLOW one; 0 otherwise
    float pumpSetpoint(uint32_t now) const;

    // The flows taken by HELD_FLOW pumps so far (a count: each one is told once on the console), and what the last one was taken from
    uint8_t heldFlowCount() const { return pump_.measuredFlowCount(); }
    float heldFlowMlPerS() const { return pump_.constantFlow(); }
    const HoldMeasure &previousHold() const { return pump_.previousHold(); }

    // The setpoint of the pressure now (bar): pumpSetpoint() in a phase with a PRESSURE pump, 0 otherwise (the journal records it)
    float pressureSetpoint(uint32_t now) const;

    // The user changes the pressure while the extraction runs (asked by the user 2026-12-26), PRESSURE_TURN_STEP_BAR per notch between
    // PRESSURE_TARGET_MIN_BAR and PRESSURE_TARGET_MAX_BAR: in the copy of the profile of this extraction only, the settings and the next
    // coffee are not concerned. Only while pressureAdjustable(): a phase that says so (ProfilePhase::adjustable), not in a pause, nor
    // without a pressure to trust (the pump is then at full power whatever the setpoint).
    bool pressureAdjustable() const;
    void turnPressure(int16_t steps, uint32_t now);
    float pressureTargetBar() const { return phase().pump.pressureBar; }   // what the setpoint goes to; only meaningful while adjustable
    uint8_t pressureTurns() const { return pressureTurns_; }               // the turns of this phase, one at a limit too; 0: none

    // A manual extraction from the start (the "Manual" and "Time" profiles, a utility): the phases follow one another on their duration, one
    // without a duration runs until a push. A utility ends before if its blind basket is not there (END_NO_BASKET).
    void startManual(uint32_t pressTime, const ShotProfile &profile);
    // The part (0..1) of the duration of a manual extraction that has one, all its phases together; of a utility, of the phase in progress: its water
    // if it ends on it, else its time, 1 from ARC_CLOSED_MS before its end. -1 otherwise (the arc around the screen)
    float timedProgress(uint32_t now) const;

    // Normal end of the extraction, from PREINFUSION, PREINFUSION_WAIT or RUNNING: the pump is
    // switched off, then the valve closes, the final values are kept. State FINISHED. Ignored in any other state.
    void finish(uint32_t now);

    // The valve and the pump of the cooldown of the boiler after the steaming mode (see BoilerCooldown.h): valve open = the water goes
    // through the boiler and out of the grouphead; valve closed with the pump on = out through the OPV and the Out sensor (the last step).
    // Both false = everything off. Ignored during an extraction.
    void setCooldownPump(bool valveOpen, bool pumpOn);

    // A flush of the grouphead (pump on, valve open for this time): the values of the last extraction are kept. Ignored while
    // something runs or after a no-water error.
    void startFlush(uint32_t now, uint16_t seconds);

    // The warm up of the cup: pump on, valve open, until this water (In - Out) has entered. volumeMl() and durationSeconds()
    // follow it, as in a MANUAL extraction; nothing is learned, no calibration. A flush that is running is replaced without stopping the
    // pump. Ignored while anything else runs or after a no-water error.
    void startWarm(uint32_t pressTime, uint16_t ml);

    // End what runs, in any state: the pump is switched off, then the valve closes.
    // finalState: EXTRACTION_FINISHED (stopped by the user) or EXTRACTION_ERROR.
    void stop(ExtractionState finalState);

    // The pump dimmer stopped answering (drivers/PumpDimmer.h): an extraction that runs the pump ends at once in EXTRACTION_ERROR
    // (reason END_DIMMER in the journal), the cooldown pump stops. Nothing happens when the pump is off.
    void pumpFault(EndReason reason = END_DIMMER);

    // Call on every loop pass, after the flow sensor was read (MachineControl::updatePressure()): sequences the phases,
    // ends the extraction when targetVolumeMl is reached.
    void update(uint32_t now, uint16_t targetVolumeMl);

    ExtractionState state() const { return state_; }

    // Why the extraction (or the last one) ended, and in which phase: given by whoever ends it, the first reason is kept
    // (the end of a flush does not replace it). END_NONE until it ends. See Journal.h.
    void endedBy(EndReason reason);
    EndReason endReason() const { return (EndReason)outcome_.endReason; }
    uint8_t endPhase() const { return outcome_.endPhase; }
    bool isManual() const { return manual_; }
    float loss() const { return cup_.effectiveLossMl(); }
    // The water counted by the sensors, final like volumeMl() (not those of a flush)
    float volumeInMl() const { return outcome_.finalInMl; }
    float volumeOutMl() const { return outcome_.finalOutMl; }
    // The same while the extraction runs (and the water that comes after the stop): the volumes counted since its start, for the curve of
    // the journal
    float liveInMl() { return cup_.source().inMl(); }
    float liveOutMl() { return cup_.source().outMl(); }

    // No-water error: the pump is stopped, the state stays EXTRACTION_ERROR_NO_WATER and start() is
    // ignored until clearError() puts the controller back to IDLE (ignored in any other state).
    bool hasNoWaterError() const { return state_ == EXTRACTION_ERROR_NO_WATER || pauseReason() == PAUSE_NO_WATER; }   // the drop blinks
    // An AUTO / profile extraction waits for water (still isActive(), its phase kept, the pump off, the valve as it was), or a utility for one of the
    // reasons of PauseReason
    bool paused() const { return paused_; }
    // The programme of a utility stopped where it is by the hand (asked by the user 2026-12-28): the pump off and the valve closed, as in its own pauses, so
    // no pressure waits in the basket. Its phase and its time are kept until resume(). false: no programme runs, or it is paused already (a fault
    // takes the place of the hand only: what the other pauses wait for is still to do after it).
    bool pauseProgramme(uint32_t now, PauseReason reason = PAUSE_BY_HAND);
    bool programmePaused() const { return paused_ && profile_.utility; }
    PauseReason pauseReason() const { return paused_ ? pauseReason_ : PAUSE_NONE; }
    // The machine is locked in a programme without heat (ShotProfile::unheated, "Descale"; decided by the owner 2026-12-30), from its start until its last
    // phase has reached its end: its descaler is in the boiler. A fault pauses it where it is; ended by the overpressure, it is still locked. The ONE
    // place that says so; in RAM only, so a restart releases it, and the ON/OFF switch (releaseDescaling()).
    bool descaling() const { return descaling_; }
    void releaseDescaling() { descaling_ = false; }
    // Goes on after the pause (the start button): returns its length in ms (0 if it was not paused)
    uint32_t resume(uint32_t now);
    // The no-water error found by the cooldown of the boiler (BoilerCooldown.h): the same as the one of an extraction. Ignored during an extraction.
    void setNoWaterError();

    // The pump and the valve of the calibration of the pressure (pump/PressureCalibration.h), nothing running: the level as it is
    // (never after an overpressure). setCalibrationPump(false, 0) stops it.
    void setCalibrationPump(bool valveOpen, uint8_t level);

    // The valve alone, the pump off (console line o). Ignored while something runs.
    void setValveByHand(bool open);

    // Cleared by the start button, except after an overpressure (pressureFault()): only a reboot clears that one
    void clearError();

    // The pressure reached PRESSURE_MAX_BAR (drivers/PressureSensor.h): whatever runs stops at once (an extraction ends with the reason
    // END_OVERPRESSURE), and the controller stays in EXTRACTION_ERROR_NO_WATER until the reboot: clearError() is ignored, nothing
    // starts, the cooldown pump stays off. The machine shows it as the no-water error (the drop blinks).
    void pressureFault();
    bool pressureLocked() const { return pump_.locked(); }

    // True while something runs (an extraction, a warm up or a flush), even while the pump is stopped (PREINFUSION_WAIT).
    bool isActive() const {
      return state_ >= EXTRACTION_PREINFUSION && state_ <= EXTRACTION_MANUAL;
    }

    bool isFlush() const { return state_ == EXTRACTION_FLUSHING; }
    bool isWarming() const { return state_ == EXTRACTION_WARMING; }

    // Values of the current (or last) extraction, final from the end of RUNNING. The duration is
    // counted from the push that started the extraction, so it includes the pre-infusion.
    uint16_t volumeTenths() const { return outcome_.tenths(); }   // the volume in the cup, or its weight (weighed())
    uint16_t volumeMl() const { return outcome_.wholeMl(); }   // the same, whole
    uint16_t durationSeconds() const { return outcome_.durationSeconds; }

    // The water of the flush in progress (or of the last one), tenths of ml, counted every VOLUME_PERIOD_MS as the volume of an extraction.
    // Apart from volumeTenths(): a flush leaves the values of the last extraction as they are.
    uint16_t flushTenths() const { return flushTenths_; }

    // Seconds left in the timed phase in progress, rounded up (5, 4, 3, 2, 1), updated by
    // update(): PREINFUSION_WAIT, FLUSHING and MANUAL with a time (0 without time: nothing to count down), there those of
    // the whole programme; of the phase when the programme pumps volumes (ShotProfile::pumpsVolumes()), and in a phase that ends on its water the seconds
    // passed. 0 in the other states. The screen shows it instead of the duration during these phases.
    uint16_t phaseSecondsLeft() const { return phaseSecondsLeft_; }

    // Tenths of ml left to send in PREINFUSION, rounded up (0 only once the phase is over), updated by update(). In an "Auto" pre-infusion
    // (no volume to reach) the tenths of ml sent so far instead, counting up. The same in a phase of a utility that ends on its water. 0 in the other states. The screen shows it instead of the
    // volume during the pre-infusion.
    uint16_t preinfusionTenths() const { return preinfusionTenths_; }

    // How far the flush (its time) or the warm up (its water) in progress is, 0 to 1; 0 in the other states. For the progress arc.
    float onDemandProgress(uint32_t now);

    // Flow of the water to heat (ml/s): In - Out, the water that returns through the OPV valve is not heated; never below 0;
    // 0 when no extraction is in progress. The model of the boiler uses it.
    float inflowMlPerSec();

    // The same whatever runs (the pump of the cooldown too): the caller knows that the water goes through the boiler
    float netFlowMlPerSec();

    // The water of the extraction is about to stop (WaterEnd.h): the target volume, the end of the last phase or the volume of the warm up
    // is near. False in the
    // pre-infusion, a pause, an extraction without an end, the flush.
    bool waterEnding() const { return isActive() && !paused_ && waterEnd_.ending(); }

    // The level of the pump (%) the dimmer must apply: 0 when the pump is off (its SSR is off too), the level of the phase in the
    // profile (PUMP_LEVEL_FULL in the flush, the warm up and the cooldown), the level of the flow limit in RUNNING. The machine gives it to the dimmer (drivers/PumpDimmer.h).
    uint8_t pumpLevel() const { return pump_.level(); }

    // The current (or last) extraction is measured by the scale, to its end: its volumeMl() is the weight in the cup (CupCounter::weighed())
    bool weighed() const { return cup_.weighed(); }

    // True while the water that comes after a stop is being measured (STOP_SETTLE_MS): the final volume is not known yet
    bool settlePending() const { return cup_.source().settlePending(); }
    uint32_t settleMs() const { return cup_.source().settleMs(); }   // how long it is measured, by the source of this extraction

    // In - Out at the end of the extraction (final like volumeMl()), and whether this extraction can be
    // used to correct the loss: an AUTO extraction ended normally (finish(), not on the duration of its last phase) that gave at least
    // CALIBRATION_MIN_ML. False after an abort, an error, a MANUAL extraction, until the next start(). False too after an extraction
    // that went on in a degraded way (asked by the user 2026-12-06): the "Auto" pre-infusion reached its timeout without resistance of
    // the puck, or a pause for lack of water. Its loss says nothing of a normal one: no CAL offered, no correction by the weight.
    // False as well when a flush started while the water after the stop was still being counted: the count was cut short, the volume
    // is the one at the stop of the pump, a few grams short of the cup.
    float netVolumeMl() const { return outcome_.netMl; }
    bool calibratable() const {
      return outcome_.calibratable(manual_, cup_.estimated());
    }
    bool degraded() const { return outcome_.degraded; }   // read by the tests only

  private:
    friend struct ExtractionControllerTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    void predictWaterEnd(uint32_t now, const ProfileTarget *volumetric);

    // The steps of update(), in its order. Each one that may end the extraction returns true: the pass is over.
    bool pauseExpired(uint32_t now);
    bool waterMissing(uint32_t now);
    bool phaseOver(uint32_t now, uint8_t flags) const;
    bool puckTimedOut(uint32_t now, uint8_t &flags, bool &phaseEnded);
    bool waterTooSlow(uint32_t now, bool phaseEnded);
    bool nextPhaseOrEnd(uint32_t now, uint8_t &flags, bool phaseEnded);
    void updateCountdowns(uint32_t now, uint8_t flags);
    bool targetVolumeReached(uint32_t now, uint16_t targetVolumeMl, ProfileTarget *&volumetric);
    bool tooLong(uint32_t elapsedSeconds);

    // What the screen counts down, and its arc: the phase in progress, or all of them in a MANUAL extraction (which has no other end than
    // their durations, so their sum is known, but for a utility that pumps volumes)
    bool countsProgramme() const { return state_ == EXTRACTION_MANUAL && !profile_.pumpsVolumes(); }
    uint32_t countedMs(uint32_t now) const;
    uint32_t countedLimitMs() const;

    // The way out of the water is closed: the pressure says so when it can be trusted, else the flow. The ONE place that chooses
    bool wayBlocked() const { return pressureValid_ ? pressureBar_ >= UTILITY_PRESSURE_BAR : blockedWay_.blocked(); }
    // In a utility with the valve open: the blind basket is there and holds
    bool basketHolds() const { return profile_.utility && phase().valve && wayBlocked(); }
    // The pump of a utility runs with the valve closed: nothing reaches the basket, the water goes out by the steam wand...
    bool wandPhase() const { return state_ == EXTRACTION_MANUAL && profile_.utility && !phase().valve && phase().pumpRuns(); }
    // ...unless the wand is closed
    bool wandClosed() const { return wandPhase() && wayBlocked(); }
    // Without a pressure to trust, the pump of a utility never runs over UTILITY_BLIND_LEVEL, whatever asked for more; its phases may then last longer
    void limitBlindPump();

    // The programme of a utility waits for the owner (a phase without a duration): the start button gives its place to the next phase
    bool waitsForOwner() const { return pauseReason_ == PAUSE_FILL_TANK || pauseReason_ == PAUSE_CLOSE_WAND; }

    // Duration (ms) of the phase in progress, from the profile; 0 = no time limit
    uint32_t phaseLimitMs() const;
    // The same, or the longest it may last with the slower pump of a programme that is blind (UTILITY_BLIND_STRETCH)
    uint32_t phaseLongestMs() const { return phaseLimitMs() * (blind_ && phase().pumpRuns() ? UTILITY_BLIND_STRETCH : 1); }

    // What the phase in progress does, from the profile (the flush and the warm up have their own): the PHASE_* flags of the .cpp,
    // the duration in seconds
    uint8_t flagsOf(ExtractionState phase) const;
    uint16_t phaseDurationSeconds(ExtractionState phase) const;

    // The pump of the phase in progress is regulated (a FLOW or a PRESSURE pump of the profile; not the flush nor the warm up)
    bool pumpRegulated() const;
    // The start of the regulation in a phase: the start value of its transition, then the pump. resumed: after a pause, not a new phase
    void beginRegulation(uint32_t now, bool valveOpen, bool resumed);
    // The water that the ramp of the phase follows (PhaseSetpoint.h): the cup, or what was pumped since the phase began
    float rampWater();
    // What the regulated pump of the phase must do now (PhaseSetpoint.h), and the measures it needs
    PumpCommand pumpCommand(uint32_t now) const;
    PumpMeasures pumpMeasures();
    // The phase of the profile in progress, and the time in it (the pauses not counted)
    const ProfilePhase &phase() const { return profile_.phases[phaseIndex_]; }
    uint32_t phaseMs(uint32_t now) const { return (uint32_t)((programmePaused() ? pausedAt_ : now) - phaseStartedAt_); }

    // The state that shows the phase `index` of the profile, and the entry into it (the pump and the valve are set)
    ExtractionState stateOfPhase(uint8_t index) const;
    void enterProfilePhase(uint8_t index, uint32_t now);

    // Start of an extraction (startProfile(), startWarm()): false if no extraction can start. weigh: the cup is weighed if the scale is
    // there (the AUTO extractions; the warm up counts the water)
    bool beginExtraction_(uint32_t pressTime, bool weigh);

    // Enter a phase: set the pump and the valve, restart the phase timer.
    void enterPhase(ExtractionState phase, uint32_t now);

    // Volume in the cup from the Volume, >= 0 (also keeps In - Out in the outcome)
    float cupVolumeMl();

    // The water of the warm up counted so far (OnDemandWater.h): what ends it (update()), what its ring shows and what WaterEnd
    // predicts from
    float warmedMl() { return onDemand_.warmedMl(cup_.source().cupLiveMl(true), cup_.source().anticipationMl()); }

    ExtractionOutcome outcome_; // the volume, the duration, the reason of the end, what the calibration may use: see the accessors
    OnDemandWater onDemand_;    // the time of the flush, the water of the warm up, what a warm up carries from the flush it replaced

    // The end of an AUTO extraction: everything is stopped, and in its main phase the last drops are counted (settle()). teaches: the stop delay is
    // learned from them, and the extraction may correct the loss (calibratable())
    void endAndCountDrops(uint32_t now, bool teaches);
    // The end on the duration of the last phase (END_TIMER), of a manual extraction too
    void endOnDuration(uint32_t now);

    // After the end of the main phase, reached, on its duration or by the user: once the water that came after the stop is measured (StopDelay), the final volume of the extraction is
    // brought up to date
    void settle(uint32_t now);

    PumpController pump_;       // the relays of the pump and of the valve, the regulation, the lock after an overpressure
    FlowSensor &flow_;          // shared: the no-flow safety and the flow limit read the volume In
    CupCounter &cup_;           // the sources of the volume: what the sequencer asks about the water is cup_.source(), never kept

    ExtractionState state_;
    ShotProfile profile_;       // the phases of the extraction in progress (a copy, with the settings of the user)
    uint8_t phaseIndex_;        // the phase of profile_ in progress
    uint32_t startedAt_;        // start of the extraction (push time): total duration
    uint32_t phaseStartedAt_;   // start of the current phase: PREINFUSION / PREINFUSION_WAIT / FLUSHING timers
    float phaseStartWaterMl_;   // In - Out when the current phase started: the "pumped" target counts from there
    uint32_t lastVolumeAt_;
    uint16_t phaseSecondsLeft_;
    uint16_t flushTenths_ = 0;  // see flushTenths()
    uint16_t preinfusionTenths_;
    bool manual_;               // the extraction in progress (or the last one) is a MANUAL one
    NoFlowWatch noFlow_;        // the no-flow safety of the phases where the pump runs (waterMissing() decides what is done)

    // The pressure (see setPressure()) and the setpoint of the regulated pump of the phase, with its transition
    float pressureBar_ = 0.0f;
    float pressureRate_ = 0.0f;
    bool pressureValid_ = false;
    BlockedWay blockedWay_;
    bool blind_ = false;            // the programme of a utility that runs has pumped without a pressure to trust, until its end
    PhaseSetpoint setpoint_;
    uint8_t pressureTurns_ = 0;     // see pressureTurns()

    WaterEnd waterEnd_;         // see waterEnding()
    bool paused_ = false;           // no water in an AUTO / profile extraction: waits for resume()
    uint32_t pausedAt_ = 0;
    bool descaling_ = false;
    PauseReason pauseReason_ = PAUSE_NONE;   // of that pause, or of the last one
    bool phaseCut_ = false;         // the phase in progress was paused by it: its pressure had to be built again, it says nothing of the basket
    void pause(uint32_t now);
    void startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen, bool resumed);
    PuckResistance puck_;       // the end of an "Auto" pre-infusion (a phase with a PROFILE_TARGET_RESISTANCE)

};
