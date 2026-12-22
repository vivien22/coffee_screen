/*
  ExtractionController: the extraction state machine. It decides what the pump and the 3-way solenoid valve do;
  PumpController (pump/PumpController.h) does it: the relays, the level of the dimmer, the regulation.
  The volume in the cup and the flow of the water entering the boiler come from CupCounter (volume/CupCounter.h: the flow sensors
  or the scale), which it starts and updates in its pass.
  Knows nothing about the encoder, the heater or the screen.

  Phases of an extraction (the pre-infusion is optional, see Config.h):

      IDLE ──start()──> PREINFUSION ──> PREINFUSION_WAIT ──> RUNNING ──finish()──> FINISHED
                        (wetting,       (soaking,             (main                (or ERROR)
                         by volume)      by time)              extraction)

  The flush and the warm up of the cup are NOT part of an extraction: startFlush() and startWarm(), when nothing runs.

      finish() is the normal end of the extraction (target volume reached, or stopped by the user).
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
  checked in the phases that have a volumetric target (RUNNING only, in the profiles of today); the water of the pre-infusion is counted in the volume, as it stays in
  the puck. RUNNING also ends after DURATION_MAX seconds, or when stop() is called. The volume and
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
#include "WaterEnd.h"              // the water is about to stop: the heater is told
#include "PhaseSetpoint.h"         // the setpoint of a regulated pump, with the transition of its phase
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
    // preinfusionMl: water to send during PREINFUSION (0 = no pre-infusion, the wait is skipped too; PREINFUSION_AUTO = until the
    // puck resists).
    // waitSeconds: duration of PREINFUSION_WAIT (0 = skipped).
    // source: a profile marked "menu" (makeMenuProfile()), 0 = the AUTO one
    void start(uint32_t pressTime, uint16_t preinfusionMl, uint16_t waitSeconds, const ShotProfile *source = 0);

    // Start an extraction from any profile (the AUTO one of start() is made by makeAutoProfile()): the phases are run in order from the
    // first. The targets are those of the GaggiMate format: "pumped" counts the water (In - Out) since the START OF THE PHASE, as
    // GaggiMate does, so a profile written for it ends its phases at the same moments. The volume target of a brew phase is replaced on
    // every pass by the target volume given to update(). Ignored if an extraction is in progress, or the profile has no phase.
    void startProfile(uint32_t pressTime, const ShotProfile &profile);

    // The pressure of the transducer (drivers/PressureSensor.h), given by the machine on every pass before update(): filtered (bar),
    // its rate (bar/s), and whether it can be trusted (read, not faulty). Without it the pressure targets are never reached (the
    // phases end on their duration), a PRESSURE pump runs at PUMP_LEVEL_FULL (the OPV limits the pressure, as on a machine without the transducer)
    // and the pressure limit of a FLOW pump is not applied.
    void setPressure(float bar, float rateBarPerS, bool valid) {
      pressureBar_ = bar;
      pressureRate_ = rateBarPerS;
      pressureValid_ = valid;
    }

    // The profile of the extraction in progress (or the last one)
    const ShotProfile &profile() const { return profile_; }
    uint8_t phaseIndex() const { return phaseIndex_; }   // read by the tests only

    // The setpoint of the pump now, in a phase that regulates it (with its transition): bar for a PRESSURE pump, ml/s for a FLOW pump,
    // the flow measured for a CONSTANT_FLOW pump (0 while it is measured); 0 otherwise
    float pumpSetpoint(uint32_t now) const;

    // The setpoint of the pressure now (bar): pumpSetpoint() in a phase with a PRESSURE pump, 0 otherwise (the journal records it)
    float pressureSetpoint(uint32_t now) const;

    // Level (%) of the pump during the pre-infusion of the next AUTO extractions, 0 = the level of the profile
    void setPreinfusionPump(uint8_t level) { preinfusionPump_ = level; }

    // The timeout (s) of the pre-infusion of the next AUTO extractions, in volume as in "Auto" (a setting of the phone), 0 = the
    // duration of the profile
    void setPreinfusionTimeout(uint16_t seconds) { preinfusionTimeout_ = seconds; }

    // A manual extraction from the start (the "Manual" and "Time" profiles): the pump runs until a push, or until the duration of the
    // phase of the profile when it has one
    void startManual(uint32_t pressTime, const ShotProfile &profile);
    // The part (0..1) of the duration of a manual extraction that has one; -1 otherwise (the arc around the screen)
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
    void pumpFault();

    // Call on every loop pass, after the flow sensor was read (MachineControl::updatePressure()): sequences the phases,
    // ends the extraction when targetVolumeMl is reached.
    void update(uint32_t now, uint16_t targetVolumeMl);

    ExtractionState state() const { return state_; }

    // Why the extraction (or the last one) ended, and in which phase: given by whoever ends it, the first reason is kept
    // (the end of a flush does not replace it). END_NONE until it ends. See Journal.h.
    void endedBy(EndReason reason);
    EndReason endReason() const { return (EndReason)endReason_; }
    uint8_t endPhase() const { return endPhase_; }
    bool isManual() const { return manual_; }
    float loss() const { return cup_.effectiveLossMl(); }
    // The water counted by the sensors, final like volumeMl() (not those of a flush)
    float volumeInMl() const { return finalInMl_; }
    float volumeOutMl() const { return finalOutMl_; }
    // The same while the extraction runs (and the water that comes after the stop): the volumes counted since its start, for the curve of
    // the journal
    float liveInMl() { return cup_.source().inMl(); }
    float liveOutMl() { return cup_.source().outMl(); }

    // No-water error: the pump is stopped, the state stays EXTRACTION_ERROR_NO_WATER and start() is
    // ignored until clearError() puts the controller back to IDLE (ignored in any other state).
    bool hasNoWaterError() const { return state_ == EXTRACTION_ERROR_NO_WATER || paused_; }   // the drop blinks
    // An AUTO / profile extraction waits for water (still isActive(), its phase kept, the pump off, the valve as it was)
    bool paused() const { return paused_; }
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

    // The last thing that ran (extraction, flush or warm up) went to its own end: target volume, time or water reached. False when it was
    // interrupted (a push, no water, maximum time, dimmer): the progress arc is then erased at once.
    bool completed() const { return completed_; }   // read by the tests only

    // Values of the current (or last) extraction, final from the end of RUNNING. The duration is
    // counted from the push that started the extraction, so it includes the pre-infusion.
    uint16_t volumeMl() const { return volumeMl_; }
    uint16_t durationSeconds() const { return durationSeconds_; }

    // Seconds left in the timed phase in progress, rounded up (5, 4, 3, 2, 1), updated by
    // update(): PREINFUSION_WAIT, FLUSHING and MANUAL with a time (0 without time: nothing to count down). 0 in the
    // other states. The screen shows it instead of the duration during these phases.
    uint16_t phaseSecondsLeft() const { return phaseSecondsLeft_; }

    // Millilitres left to send in PREINFUSION, rounded up (10, 9, ... 1), updated by update(). In an "Auto" pre-infusion (no volume to
    // reach) the millilitres sent so far instead, counting up. 0 in the other states. The screen shows it instead of the volume during the
    // pre-infusion.
    uint16_t preinfusionMlLeft() const { return preinfusionMlLeft_; }

    // The seconds of the wait of the pre-infusion that went by, with sub-second steps: 0 before the wait, the whole wait after it (0 if there is
    // none). The progress arc of the screen goes on with it while no water flows. Only meaningful while the extraction is active.
    float waitElapsedSeconds(uint32_t now) const;
    float waitTotalSeconds() const;   // the whole wait of the profile that runs (not the one of the menu: "Bloom" has its own)

    // How far the flush (its time) or the warm up (its water) in progress is, 0 to 1; 0 in the other states. For the progress arc.
    float onDemandProgress(uint32_t now);

    // How far the pre-infusion in volume (its water) or its wait (its time) in progress is, 0 to 1; negative in an "Auto"
    // pre-infusion (nothing tells how far it is) and in the other states. For the progress arc of a weighed extraction.
    float preinfusionProgress(uint32_t now);

    // Flow of the water to heat (ml/s): In - Out, the water that returns through the OPV valve is not heated; never below 0;
    // 0 when no extraction is in progress. The model of the boiler uses it.
    float inflowMlPerSec();

    // The same whatever runs (the pump of the cooldown too): the caller knows that the water goes through the boiler
    float netFlowMlPerSec();

    // The water of the extraction is about to stop (WaterEnd.h): the target volume, the end of the last phase or the volume of the warm up
    // is near. False in the
    // pre-infusion, a pause, an extraction without an end, the flush.
    bool waterEnding() const { return isActive() && !paused_ && waterEnd_.ending(); }

    // Flow limit of the main extraction (RUNNING only), ml/s; 0 = no limit. Given before start(). See pump/FlowLimit.h.
    void setFlowLimit(float mlPerS) { flowLimitMlPerS_ = mlPerS; }

    // The level of the pump (%) the dimmer must apply: 0 when the pump is off (its SSR is off too), the level of the phase in the
    // profile (PUMP_LEVEL_FULL in the flush, the warm up and the cooldown), the level of the flow limit in RUNNING. The machine gives it to the dimmer (drivers/PumpDimmer.h).
    uint8_t pumpLevel() const { return pump_.level(); }

    // The current (or last) extraction is measured by the scale, to its end: its volumeMl() is the weight in the cup (CupCounter::weighed())
    bool weighed() const { return cup_.weighed(); }

    // True while the water that comes after a stop is being measured (STOP_SETTLE_MS): the final volume is not known yet
    bool settlePending() const { return cup_.source().settlePending(); }
    // True once when that measure is over and volumeMl() / netVolumeMl() have been brought to the final values (for the tests: the
    // screen sees it in the snapshot, by the end of settlePending(), see ScreenFeed)
    bool takeSettled() { const bool was = settled_; settled_ = false; return was; }   // read by the tests only

    // In - Out at the end of the extraction (final like volumeMl()), and whether this extraction can be
    // used to correct the loss: an AUTO extraction ended normally (finish()) that gave at least
    // CALIBRATION_MIN_ML. False after an abort, an error, a MANUAL extraction, until the next start(). False too after an extraction
    // that went on in a degraded way (asked by the user 2026-12-06): the "Auto" pre-infusion reached its timeout without resistance of
    // the puck, or a pause for lack of water. Its loss says nothing of a normal one: no CAL offered, no correction by the weight.
    // False as well when a flush started while the water after the stop was still being counted: the count was cut short, the volume
    // is the one at the stop of the pump, a few grams short of the cup.
    float netVolumeMl() const { return netMl_; }
    bool calibratable() const {
      return finishedNormally_ && !manual_ && !degraded_ && !settleCut_ && !cup_.estimated() && volumeMl_ >= CALIBRATION_MIN_ML;
    }
    bool degraded() const { return degraded_; }   // read by the tests only

  private:
    friend struct ExtractionControllerTestAccess;   // the host tests (test/stubs/MachineTestAccess.h)

    // Seconds left of a phase (rounded up), given its duration
    uint16_t secondsLeft(uint32_t phaseDurationMs, uint32_t now) const;

    void predictWaterEnd(uint32_t now, const ProfileTarget *volumetric);

    // The steps of update(), in its order. Each one that may end the extraction returns true: the pass is over.
    bool pauseExpired(uint32_t now);
    bool waterMissing(uint32_t now);
    bool phaseOver(uint32_t now, uint8_t flags) const;
    bool puckTimedOut(uint32_t now, uint8_t &flags, bool &phaseEnded);
    bool nextPhaseOrEnd(uint32_t now, uint8_t &flags, bool phaseEnded);
    void updateCountdowns(uint32_t now, uint8_t flags);
    bool targetVolumeReached(uint32_t now, uint16_t targetVolumeMl, ProfileTarget *&volumetric);
    bool tooLong(uint32_t elapsedSeconds);

    // Duration (ms) of the phase in progress, from the profile; 0 = no time limit
    uint32_t phaseLimitMs() const;

    // What the phase in progress does, from the profile (the flush and the warm up have their own): the PHASE_* flags of the .cpp,
    // the duration in seconds
    uint8_t flagsOf(ExtractionState phase) const;
    uint16_t phaseDurationSeconds(ExtractionState phase) const;

    // The pump of the phase in progress is regulated (a FLOW or a PRESSURE pump of the profile; not the flush nor the warm up)
    bool pumpRegulated() const;
    // The start of the regulation in a phase: the start value of its transition, then the pump. resumed: after a pause, not a new phase
    void beginRegulation(uint32_t now, bool valveOpen, bool resumed);
    // What the regulated pump of the phase must do now (PhaseSetpoint.h), and the measures it needs
    PumpCommand pumpCommand(uint32_t now) const;
    PumpMeasures pumpMeasures();
    // The phase of the profile in progress, and the time in it (the pauses not counted)
    const ProfilePhase &phase() const { return profile_.phases[phaseIndex_]; }
    uint32_t phaseMs(uint32_t now) const { return (uint32_t)(now - phaseStartedAt_); }
    // The extraction runs the AUTO profile of the menu (its stop delay is not learned under a flow limit, see finish())
    bool autoProfile() const;

    // The state that shows the phase `index` of the profile, and the entry into it (the pump and the valve are set)
    ExtractionState stateOfPhase(uint8_t index) const;
    void enterProfilePhase(uint8_t index, uint32_t now);

    // Start of an extraction (startProfile(), startWarm()): false if no extraction can start. weigh: the cup is weighed if the scale is
    // there (the AUTO extractions; the warm up counts the water)
    bool beginExtraction_(uint32_t pressTime, bool weigh);

    // Enter a phase: set the pump and the valve, restart the phase timer.
    void enterPhase(ExtractionState phase, uint32_t now);

    // Volume in the cup from the Volume, >= 0 (also keeps In - Out in netMl_)
    uint16_t cupVolumeMl();

    // The water of the warm up counted so far, the part of a flush it replaced and the water of the stop (anticipation) included:
    // what ends the warm up when it reaches warmMl_ (update()), what its ring shows and what WaterEnd predicts from
    float warmedMl() { return carriedMl_ + cup_.source().cupLiveMl(true) + cup_.source().anticipationMl(); }

    // A warm up that replaced a flush goes on from it (all 0 otherwise): the water of the flush, counted without being shown from
    // flushStartWaterMl_, is part of the warm up, and its progress goes on from the part of the arc the flush had drawn.
    float flushStartWaterMl_ = 0.0f;
    float carriedMl_ = 0.0f;      // water of the flush
    float carriedArc_ = 0.0f;     // progress of the flush (its time), 0 to 1

    // After finish(): once the water that came after the stop is measured (StopDelay), the final volume of the extraction is
    // brought up to date
    void settle(uint32_t now);

    PumpController pump_;       // the relays of the pump and of the valve, the regulation, the lock after an overpressure
    FlowSensor &flow_;          // shared: the no-flow safety and the flow limit read the volume In
    CupCounter &cup_;           // the sources of the volume: what the sequencer asks about the water is cup_.source(), never kept

    ExtractionState state_;
    ShotProfile profile_;       // the phases of the extraction in progress (a copy, with the settings of the user)
    uint8_t phaseIndex_;        // the phase of profile_ in progress
    uint16_t flushSeconds_;     // the time of the flush in progress
    uint16_t warmMl_ = 0;       // the water of the warm up in progress
    uint32_t startedAt_;        // start of the extraction (push time): total duration
    uint32_t phaseStartedAt_;   // start of the current phase: PREINFUSION / PREINFUSION_WAIT / FLUSHING timers
    float phaseStartWaterMl_;   // In - Out when the current phase started: the "pumped" target counts from there
    uint32_t lastVolumeAt_;
    uint16_t volumeMl_;         // estimated volume in the cup
    uint16_t durationSeconds_;
    uint16_t phaseSecondsLeft_;
    uint16_t preinfusionMlLeft_;
    bool manual_;               // the extraction in progress (or the last one) is a MANUAL one
    float netMl_;               // In - Out when volumeMl_ was last computed
    bool finishedNormally_;     // the last extraction ended with finish()
    bool completed_ = false;    // see completed()
    uint8_t endReason_;         // why it ended (EndReason) and in which phase, see endedBy()
    uint8_t endPhase_;
    float finalInMl_;           // In and Out when the volume was last made final (stop() and settle())
    float finalOutMl_;
    NoFlowWatch noFlow_;        // the no-flow safety of the phases where the pump runs (waterMissing() decides what is done)

    // The pressure (see setPressure()) and the setpoint of the regulated pump of the phase, with its transition
    float pressureBar_ = 0.0f;
    float pressureRate_ = 0.0f;
    bool pressureValid_ = false;
    PhaseSetpoint setpoint_;

    WaterEnd waterEnd_;         // see waterEnding()
    float flowLimitMlPerS_ = 0.0f;   // the setting; put in the profile at start()
    uint8_t preinfusionPump_ = 0;   // see setPreinfusionPump()
    uint16_t preinfusionTimeout_ = 0;   // see setPreinfusionTimeout()
    bool paused_ = false;           // no water in an AUTO / profile extraction: waits for resume()
    bool degraded_ = false;         // this extraction had a pause or an "Auto" timeout: not calibratable(), until the next start()
    bool settleCut_ = false;        // a flush started before the water after the stop was counted: not calibratable(), until the next start()
    uint32_t pausedAt_ = 0;
    void pause(uint32_t now);
    void startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen, bool resumed);
    PuckResistance puck_;       // the end of an "Auto" pre-infusion (a phase with a PROFILE_TARGET_RESISTANCE)

    bool settled_;              // the water after the stop is measured (given once by takeSettled())
};
