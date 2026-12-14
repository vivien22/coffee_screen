/*
  ExtractionController: the extraction state machine and its actuators:
  the pump (its SSR and the level of its dimmer, see pumpLevel()) and the 3-way solenoid valve relay.
  It uses the flow sensors to know the volume in the cup (estimated, see Config.h) and the flow
  of the water entering the boiler.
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
      can start until clearError() (start button).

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
  checked in RUNNING only; the water of the pre-infusion is counted in the volume, as it stays in
  the puck. RUNNING also ends after DURATION_MAX seconds, or when stop() is called. The volume and
  the duration of the extraction are final at the end of RUNNING: a flush does not change them.
*/

#pragma once
#include <Arduino.h>
#include "../Config.h"
#include "../drivers/FlowSensor.h"
#include "../settings/Journal.h"   // EndReason
#include "FlowLimit.h"             // the flow limit of RUNNING (test, Nano R4)
#include "Volume.h"               // where the water is counted (the interface)
#include "FlowVolume.h"           // the water from the flow sensors
#include "Scale.h"                // the weights of the Bluetooth scale, sent by the phone app
#include "ScaleVolume.h"          // the cup weighed by the scale (an AUTO extraction started while it is there)
#include "ShotProfile.h"           // the phases of the extraction (profile in the GaggiMate format)
#include "PuckResistance.h"        // the end of the "Auto" pre-infusion
#include "WaterEnd.h"              // the water is about to stop: the heater is told
#include "PressureControl.h"       // the level of the pump that holds a pressure (PRESSURE pumps, pressure limits)

// The states PREINFUSION..MANUAL are what the screen and the machine see of the phases of the profile (ShotProfile.h, made by
// makeAutoProfile() / makeManualProfile()): a pre-infusion phase whose pump runs is PREINFUSION, one whose pump is off is
// PREINFUSION_WAIT, a brew phase is RUNNING (MANUAL in a MANUAL extraction). WARMING and FLUSHING are not in the profile.
// Keep these states together and in this order (the journal stores the number of the phase).
enum ExtractionState : uint8_t {
  EXTRACTION_IDLE,
  EXTRACTION_PREINFUSION,        // pump on, valve open: the puck is wetted
  EXTRACTION_PREINFUSION_WAIT,   // pump off, valve open: the puck soaks
  EXTRACTION_RUNNING,            // pump on, valve open: main extraction
  EXTRACTION_WARMING,            // pump on, valve open: water into the cup to warm it
  EXTRACTION_FLUSHING,           // pump on, valve open: the grouphead is rinsed
  EXTRACTION_MANUAL,             // pump on, valve open, until stop(): MANUAL mode
  EXTRACTION_FINISHED,
  EXTRACTION_ERROR,              // extraction too long
  EXTRACTION_ERROR_NO_WATER      // no water entering the boiler: kept until clearError()
};

class ExtractionController {
  public:
    ExtractionController(uint8_t pumpPin, uint8_t valvePin, FlowSensor &flow);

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
    // phases end on their duration), a PRESSURE pump runs at PUMP_LEVEL_FULL (the OPV limits the pressure, as before the transducer)
    // and the pressure limit of a FLOW pump is not applied.
    void setPressure(float bar, float rateBarPerS, bool valid) {
      pressureBar_ = bar;
      pressureRate_ = rateBarPerS;
      pressureValid_ = valid;
    }

    // The profile of the extraction in progress (or the last one)
    const ShotProfile &profile() const { return profile_; }
    uint8_t phaseIndex() const { return phaseIndex_; }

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

    // Call on every loop pass (also updates the flow sensor): sequences the phases,
    // ends the extraction when targetVolumeMl is reached.
    void update(uint32_t now, uint16_t targetVolumeMl);

    ExtractionState state() const { return state_; }

    // Why the extraction (or the last one) ended, and in which phase: given by whoever ends it, the first reason is kept
    // (the end of a flush does not replace it). END_NONE until it ends. See Journal.h.
    void endedBy(EndReason reason);
    EndReason endReason() const { return (EndReason)endReason_; }
    uint8_t endPhase() const { return endPhase_; }
    bool isManual() const { return manual_; }
    float loss() const { return flowVolume_.effectiveLossMl(); }
    // The loss counted from 1 bar (see FlowVolume::watchPressure()), given by the machine before the start
    void setBarLossMl(float ml) { flowVolume_.setBarLossMl(ml); }
    bool countedFromPressure() const { return flowVolume_.countedFromPressure(); }
    float pressureOffsetMl() const { return flowVolume_.pressureOffsetMl(); }
    // The water counted by the sensors, final like volumeMl() (not those of a flush)
    float volumeInMl() const { return finalInMl_; }
    float volumeOutMl() const { return finalOutMl_; }
    // The same while the extraction runs (and the water that comes after the stop): the volumes counted since its start, for the curve of
    // the journal
    float liveInMl() { return volume_->inMl(); }
    float liveOutMl() { return volume_->outMl(); }

    // No-water error: the pump is stopped, the state stays EXTRACTION_ERROR_NO_WATER and start() is
    // ignored until clearError() puts the controller back to IDLE (ignored in any other state).
    bool hasNoWaterError() const { return state_ == EXTRACTION_ERROR_NO_WATER || paused_; }   // the drop blinks
    // An AUTO / profile extraction waits for water (still isActive(), its phase kept, the pump off, the valve as it was)
    bool paused() const { return paused_; }
    // Goes on after the pause (the start button): returns its length in ms (0 if it was not paused)
    uint32_t resume(uint32_t now);
    // The no-water error found by the cooldown of the boiler (BoilerCooldown.h): the same as the one of an extraction. Ignored during an extraction.
    void setNoWaterError();

    // The pump and the valve of the calibration of the pressure (coffee/PressureCalibration.h), nothing running: the level as it is
    // (never after an overpressure). setCalibrationPump(false, 0) stops it.
    void setCalibrationPump(bool valveOpen, uint8_t level);

    // Cleared by the start button, except after an overpressure (pressureFault()): only a reboot clears that one
    void clearError();

    // The pressure reached PRESSURE_MAX_BAR (drivers/PressureSensor.h): whatever runs stops at once (an extraction ends with the reason
    // END_OVERPRESSURE), and the controller stays in EXTRACTION_ERROR_NO_WATER until the reboot: clearError() is ignored, nothing
    // starts, the cooldown pump stays off. The machine shows it as the no-water error (the drop blinks).
    void pressureFault();
    bool pressureLocked() const { return pressureLocked_; }

    // True while something runs (an extraction, a warm up or a flush), even while the pump is stopped (PREINFUSION_WAIT).
    bool isActive() const {
      return state_ >= EXTRACTION_PREINFUSION && state_ <= EXTRACTION_MANUAL;
    }

    bool isFlush() const { return state_ == EXTRACTION_FLUSHING; }
    bool isWarming() const { return state_ == EXTRACTION_WARMING; }

    // The last thing that ran (extraction, flush or warm up) went to its own end: target volume, time or water reached. False when it was
    // interrupted (a push, no water, maximum time, dimmer): the progress arc is then erased at once.
    bool completed() const { return completed_; }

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

    // The water of the extraction is about to stop (WaterEnd.h): the target volume or the end of the last phase is near. False in the
    // pre-infusion, a pause, an extraction without an end, the flush and the warm up (the heater gains nothing there).
    bool waterEnding() const { return isActive() && !paused_ && waterEnd_.ending(); }

    // Water that does not end in the cup (puck, backflush), see Config.h: the setting of the user,
    // given by the machine. Used to estimate the volume in the cup.
    void setLossMl(float ml) { volume_->setLossMl(ml); }

    // Flow limit of the main extraction (RUNNING only), ml/s; 0 = no limit. Given before start(). See coffee/FlowLimit.h.
    void setFlowLimit(float mlPerS) { flowLimitMlPerS_ = mlPerS; }

    // The level of the pump (%) the dimmer must apply: 0 when the pump is off (its SSR is off too), the level of the phase in the
    // profile (PUMP_LEVEL_FULL in the flush, the warm up and the cooldown), the level of the flow limit in RUNNING. The machine gives it to the dimmer (drivers/PumpDimmer.h).
    uint8_t pumpLevel() const { return pumpLevel_; }

    // The delay (seconds of flow) by which the pump is stopped before the target, see coffee/StopDelay.h. Each source has its own:
    // the flow sensors and the scale. The machine gives the saved ones at the start-up and saves a new one when ...Learned() says
    // it changed. stopDelaySeconds(): the one of the source of the last extraction (for the journal).
    void setStopDelaySeconds(float seconds) { flowVolume_.setStopDelaySeconds(seconds); }
    float flowStopDelaySeconds() const { return flowVolume_.stopDelaySeconds(); }
    bool stopDelayLearned() { return flowVolume_.stopDelayLearned(); }
    void setScaleStopDelaySeconds(float seconds) { scaleVolume_.setStopDelaySeconds(seconds); }
    float scaleStopDelaySeconds() const { return scaleVolume_.stopDelaySeconds(); }
    bool scaleStopDelayLearned() { return scaleVolume_.stopDelayLearned(); }
    void setFlowLearningGain(float gain) { flowVolume_.setLearningGain(gain); }
    void setScaleLearningGain(float gain) { scaleVolume_.setLearningGain(gain); }
    float stopDelaySeconds() const { return volume_->stopDelaySeconds(); }

    // ----- The scale (coffee/Scale.h, coffee/ScaleVolume.h) -----
    // A weight sent by the phone app (grams), received now
    void scaleSample(float grams, uint32_t now) { scale_.sample(grams, now); }
    // The scale is there: the next AUTO extraction will be stopped on the weight
    bool scaleReady(uint32_t now) const { return scaleVolume_.ready(now); }
    // The current (or last) extraction is measured by the scale, to its end: its volumeMl() is the weight in the cup. False for an
    // extraction started without the scale, one where the scale was lost (it went on with the flow sensors), the warm up.
    bool weighed() const { return volume_ == &scaleVolume_; }
    // The scale was lost during the current (or last) extraction (no weight any more, or the cup was taken): it went on with the flow
    // sensors
    bool scaleLost() const { return scaleLost_; }

    // True while the water that comes after a stop is being measured (STOP_SETTLE_MS): the final volume is not known yet
    bool settlePending() const { return volume_->settlePending(); }
    // True once when that measure is over and volumeMl() / netVolumeMl() have been brought to the final values (the screen
    // shows them again)
    bool takeSettled() { const bool was = settled_; settled_ = false; return was; }
    // The weight of the scale as it is (not counted from the start of an extraction), for the screen used as the display of the
    // scale. scaleShown(): a weight came less than WEIGHT_DISPLAY_TIMEOUT_MS ago.
    bool scaleShown(uint32_t now) const { return scale_.recent(now, WEIGHT_DISPLAY_TIMEOUT_MS); }
    float scaleGrams() const { return scale_.grams(); }
    // The extraction (current or last) started on the weight, even if the scale was lost since; and then the weight in the cup
    // since the start, false without a recent one. For the curve of the journal.
    bool startedWeighed() const { return startedWeighed_; }
    bool scaleCupGrams(uint32_t now, float &grams) const {
      if (!startedWeighed_ || !scale_.fresh(now)) return false;
      grams = scale_.grams() - scaleVolume_.tareGrams();
      return true;
    }

    // In - Out at the end of the extraction (final like volumeMl()), and whether this extraction can be
    // used to correct the loss: an AUTO extraction ended normally (finish()) that gave at least
    // CALIBRATION_MIN_ML. False after an abort, an error, a MANUAL extraction, until the next start(). False too after an extraction
    // that went on in a degraded way (asked by the user 2026-12-06): the "Auto" pre-infusion reached its timeout without resistance of
    // the puck, or a pause for lack of water. Its loss says nothing of a normal one: no CAL offered, no correction by the weight.
    float netVolumeMl() const { return netMl_; }
    bool calibratable() const { return finishedNormally_ && !manual_ && !degraded_ && volumeMl_ >= CALIBRATION_MIN_ML; }
    bool degraded() const { return degraded_; }

  private:
    bool pressureLocked_ = false;   // an overpressure happened: nothing runs until the reboot (see pressureFault())
    // Seconds left of a phase (rounded up), given its duration
    uint16_t secondsLeft(uint32_t phaseDurationMs, uint32_t now) const;

    void predictWaterEnd(uint32_t now, const ProfileTarget *volumetric);

    // Duration (ms) of the phase in progress, from the profile; 0 = no time limit
    uint32_t phaseLimitMs() const;

    // What the phase in progress does, from the profile (the flush and the warm up have their own): the PHASE_* flags of the .cpp,
    // the duration in seconds
    uint8_t flagsOf(ExtractionState phase) const;
    uint16_t phaseDurationSeconds(ExtractionState phase) const;

    // The pump of the phase in progress is regulated (a FLOW or a PRESSURE pump of the profile; not the flush nor the warm up)
    bool pumpRegulated() const;
    // The level of a regulated pump, computed every PRESSURE_CONTROL_PERIOD_MS (FlowLimit for the flow, PressureControl for the
    // pressure; with a limit, the lower of the two levels)
    void regulatePump(uint32_t now);
    // The start of the regulation in a new phase: the start values of its transition and the controllers, from the pump as it is
    void beginRegulation(uint32_t now);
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

    // A warm up that replaced a flush goes on from it (all 0 otherwise): the water of the flush, counted without being shown from
    // flushStartWaterMl_, is part of the warm up, and its progress goes on from the part of the arc the flush had drawn.
    float flushStartWaterMl_ = 0.0f;
    float carriedMl_ = 0.0f;      // water of the flush
    float carriedArc_ = 0.0f;     // progress of the flush (its time), 0 to 1

    // After finish(): once the water that came after the stop is measured (StopDelay), the final volume of the extraction is
    // brought up to date
    void settle(uint32_t now);

    void setPump(uint8_t level);   // the SSR is on for any level above 0
    void setValve(bool open);

    uint8_t pumpPin_;
    uint8_t valvePin_;
    FlowSensor &flow_;          // shared: the no-flow safety and the flow limit read the volume In
    FlowVolume flowVolume_;     // the water of the flow sensors: always counted
    Scale scale_;               // the weights sent by the phone app
    ScaleVolume scaleVolume_;   // the cup weighed (it drives flowVolume_ too)
    Volume *volume_;            // what the sequencer asks about the water: one of the two, chosen at the start (see Volume.h)
    bool scaleLost_ = false;    // see scaleLost()
    bool startedWeighed_ = false;   // see startedWeighed()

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
    float flowCheckMl_;         // volume In at the last progress seen (no-flow safety)
    uint32_t flowCheckAt_;      // time of that progress

    // The pressure (see setPressure()) and the regulation of the pump
    float pressureBar_ = 0.0f;
    float pressureRate_ = 0.0f;
    bool pressureValid_ = false;
    PressureControl pressureControl_;
    float phaseStartSetpoint_ = 0.0f;   // where the transition of the phase starts (measured if adaptive, else the previous setpoint)
    float lastPressureSetpoint_ = 0.0f; // the last setpoints of the previous phases, for a transition that is not adaptive
    float lastFlowSetpoint_ = 0.0f;
    uint32_t controlAt_ = 0;            // when the last step of the regulation was DUE: the steps are on a fixed grid (regulatePump())
    uint32_t lastControlAt_ = 0;        // when it really ran: the time step (dt) of the controllers
    // A CONSTANT_FLOW pump (see ShotProfile.h): the flow it holds (0 = not measured yet in this phase), and the measure under way
    float constantFlowMlPerS_ = 0.0f;
    float constantFlowStartMl_ = -1.0f; // In - Out when the measure started (< 0: not started)
    uint32_t constantFlowStartAt_ = 0;
    // Its step of the regulation: full pump, the measure, then the ceiling. Returns the level of the pump.
    uint8_t regulateConstantFlow(uint32_t now);
    uint32_t levelSentAt_ = 0;          // the last level given to the dimmer by the regulation

    WaterEnd waterEnd_;         // see waterEnding()
    FlowLimit flowLimit_;       // the level of the pump while the limit applies (RUNNING)
    float flowLimitMlPerS_ = 0.0f;   // the setting; put in the profile at start()
    uint8_t pumpLevel_ = 0;     // the level of the pump (%), see pumpLevel()
    uint8_t preinfusionPump_ = 0;   // see setPreinfusionPump()
    uint16_t preinfusionTimeout_ = 0;   // see setPreinfusionTimeout()
    bool paused_ = false;           // no water in an AUTO / profile extraction: waits for resume()
    bool degraded_ = false;         // this extraction had a pause or an "Auto" timeout: not calibratable(), until the next start()
    uint32_t pausedAt_ = 0;
    void pause(uint32_t now);
    void startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen);
    PuckResistance puck_;       // the end of an "Auto" pre-infusion (a phase with a PROFILE_TARGET_RESISTANCE)

    bool settled_;              // the water after the stop is measured (given once by takeSettled())
};
