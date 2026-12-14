// ExtractionController.cpp: phases of an extraction, safeties (no flow, maximum duration) and the volume estimate.

#include "ExtractionController.h"
#include "../Config.h"
#include "../Debug.h"
#include <string.h>

// ------------------------------------------------------------
// The phases come from the profile (ShotProfile.h, Profiles.h, docs/profiles/current_auto.json):
//
//   phase              pump  valve  ends on                      then
//   (no water in PREINFUSION or RUNNING: paused, the pump off and the valve as it is, until the start button: resume())
//   PREINFUSION        on    open   its volume (or the timeout)  PREINFUSION_WAIT (RUNNING if the wait is 0)
//                                   "Auto": the puck resists
//                                   (at the timeout: RUNNING, the wait is skipped)
//   PREINFUSION_WAIT   off   open   the wait time                RUNNING
//   RUNNING            on    open   the target volume            finish(): FINISHED
//   MANUAL             on    open   a push                       FINISHED
//   WARMING            on    open   the warm up volume           FINISHED          (not in the profile)
//   FLUSHING           on    open   the flush time               FINISHED          (not in the profile)
//
// The volume conditions (the pumped volume of PREINFUSION, the volume in the cup of RUNNING) and the pushes are handled in update() /
// by the machine.

// What a phase does, as flags (from the profile, see flagsOf())
enum PhaseFlags : uint8_t {
  PHASE_PUMP       = 0x01,   // pump on
  PHASE_VALVE      = 0x02,   // valve open
  PHASE_TIMED      = 0x04,   // ends when its duration has elapsed (if the duration is not 0)
  PHASE_COUNTDOWN  = 0x08,   // the seconds left are given to the screen
  PHASE_FLOW_CHECK = 0x10,   // the no-flow safety watches this phase
  PHASE_FLUSH      = 0x20    // a flush: the volume and duration of the last extraction are kept
};


// ------------------------------------------------------------

// The controller drives the pump and the valve relays; the flow sensor is shared with the rest of the machine.
ExtractionController::ExtractionController(uint8_t pumpPin, uint8_t valvePin, FlowSensor &flow) :
  pumpPin_(pumpPin),
  valvePin_(valvePin),
  flow_(flow),
  flowVolume_(flow),
  scaleVolume_(flowVolume_, scale_),
  volume_(&flowVolume_),
  state_(EXTRACTION_IDLE),
  profile_(),
  phaseIndex_(0),
  flushSeconds_(0),
  startedAt_(0),
  phaseStartedAt_(0),
  phaseStartWaterMl_(0.0f),
  lastVolumeAt_(0),
  volumeMl_(0),
  durationSeconds_(0),
  phaseSecondsLeft_(0),
  preinfusionMlLeft_(0),
  manual_(false),
  netMl_(0.0f),
  finishedNormally_(false),
  endReason_(END_NONE),
  endPhase_(0),
  finalInMl_(0.0f),
  finalOutMl_(0.0f),
  flowCheckMl_(0.0f),
  flowCheckAt_(0),
  settled_(false)
{
}

// Pump and valve off, as at every stop.
void ExtractionController::begin() {
  pinMode(pumpPin_, OUTPUT);
  pinMode(valvePin_, OUTPUT);
  setPump(0);
  setValve(false);
}

// The valve is opened before the pump starts and closed after it stops, as in the flush.
void ExtractionController::setCooldownPump(bool valveOpen, bool pumpOn) {
  if (isActive()) {
    return;
  }
  if (pumpOn && !pressureLocked_) {
    setValve(valveOpen);
    setPump(PUMP_LEVEL_FULL);
  } else {
    setPump(0);
    setValve(valveOpen);
  }
}

void ExtractionController::setCalibrationPump(bool valveOpen, uint8_t level) {
  if (isActive()) {
    return;
  }
  if (level > 0 && !pressureLocked_) {
    setValve(valveOpen);
    setPump(level);
  } else {
    setPump(0);
    setValve(valveOpen);
  }
}

void ExtractionController::setNoWaterError() {
  if (!isActive()) {
    state_ = EXTRACTION_ERROR_NO_WATER;
  }
}

// Clears the no-water error (the user did a long push).
void ExtractionController::clearError() {
  if (state_ == EXTRACTION_ERROR_NO_WATER && !pressureLocked_) {
    state_ = EXTRACTION_IDLE;
  }
}

// Common start: refuses to start during an extraction or after a no-water error, resets the values and the
// flow sensor, takes the time of the push as the start of the duration.
bool ExtractionController::beginExtraction_(uint32_t pressTime, bool weigh) {
  if (isActive() || state_ == EXTRACTION_ERROR_NO_WATER) {
    return false;
  }

  const uint32_t now = millis();

  // The total duration is counted from the push of the button...
  startedAt_ = pressTime;
  // ...unless the push timestamp is not usable: start timing from now.
  if ((uint32_t)(now - startedAt_) > MAX_PRESS_TIME_AGE_MS) {
    startedAt_ = now;
  }

  // The source of the cup: the scale if a weight came a moment ago (it is kept to the end, see update()), else the flow sensors.
  // The measure of the previous stop ends on the source that had it.
  volume_->cancelSettle();
  volume_ = (weigh && scaleVolume_.ready(now)) ? (Volume *)&scaleVolume_ : (Volume *)&flowVolume_;
  scaleLost_ = false;
  startedWeighed_ = (volume_ == &scaleVolume_);
  volume_->begin();   // the counters restart
  volumeMl_ = 0;
  netMl_ = 0.0f;
  finishedNormally_ = false;
  completed_ = false;
  degraded_ = false;
  carriedMl_ = carriedArc_ = 0.0f;
  endReason_ = END_NONE;
  finalInMl_ = finalOutMl_ = 0.0f;
  durationSeconds_ = 0;
  lastVolumeAt_ = now;

  DEBUG_PRINTLN(F("Extraction started"));
  return true;
}

// AUTO extraction: pre-infusion (if its volume is not 0), then the main extraction up to the target volume.
void ExtractionController::start(uint32_t pressTime, uint16_t preinfusionMl, uint16_t waitSeconds, const ShotProfile *source) {
  // The profile with the settings of the user: a pre-infusion volume of 0 removes the pre-infusion and the wait, a wait of 0 removes the wait
  startProfile(pressTime, source ? makeMenuProfile(*source, preinfusionMl, waitSeconds, flowLimitMlPerS_, preinfusionPump_, preinfusionTimeout_)
                                 : makeAutoProfile(preinfusionMl, waitSeconds, flowLimitMlPerS_, preinfusionPump_, preinfusionTimeout_));
}

// An extraction that runs the phases of a profile in order (AUTO: not MANUAL).
void ExtractionController::startProfile(uint32_t pressTime, const ShotProfile &profile) {
  if (profile.phaseCount == 0 || !beginExtraction_(pressTime, true)) {
    return;
  }

  manual_ = false;
  profile_ = profile;

  // The phase timers start now (the pump really starts now), not at the push time.
  enterProfilePhase(0, millis());
}

void ExtractionController::startManual(uint32_t pressTime, const ShotProfile &profile) {
  if (profile.phaseCount == 0 || !beginExtraction_(pressTime, true)) {
    return;
  }

  manual_ = true;
  profile_ = profile;
  enterProfilePhase(0, millis());
}

float ExtractionController::timedProgress(uint32_t now) const {
  if (state_ != EXTRACTION_MANUAL || phaseLimitMs() == 0) {
    return -1.0f;
  }
  const float done = (uint32_t)(now - phaseStartedAt_) / (float)phaseLimitMs();
  return done > 1.0f ? 1.0f : done;
}

// The reason why the extraction ended, with the phase it was in: the first reason is kept
void ExtractionController::endedBy(EndReason reason) {
  if (endReason_ == END_NONE) {
    endReason_ = reason;
    endPhase_ = state_;
  }
}

void ExtractionController::pressureFault() {
  if (isActive()) {
    endedBy(END_OVERPRESSURE);
    stop(EXTRACTION_ERROR_NO_WATER);   // the pump off, then the valve closed
  } else {
    setPump(0);   // the cooldown, or nothing
    setValve(false);
  }
  state_ = EXTRACTION_ERROR_NO_WATER;
  pressureLocked_ = true;
}

void ExtractionController::pumpFault() {
  if (pumpLevel_ == 0) {
    return;
  }
  if (isActive()) {
    endedBy(END_DIMMER);
    stop(EXTRACTION_ERROR);
  } else {
    setPump(0);   // the cooldown
  }
}

// Normal end of an AUTO extraction (target volume reached, or the user pushed).
void ExtractionController::finish(uint32_t now) {
  if (state_ != EXTRACTION_PREINFUSION &&
      state_ != EXTRACTION_PREINFUSION_WAIT &&
      state_ != EXTRACTION_RUNNING) {
    return;
  }

  // What the sensors count after the pump stops is measured (see settle()), for the main phase only
  const bool measureTail = (state_ == EXTRACTION_RUNNING);
  // Before stop(): the state changes. Only the AUTO profile keeps the rule below: every other profile has a stop delay of its own,
  // learned with the pump it has (decided by the user 2026-12-06)
  const bool flowLimited = pumpRegulated() && autoProfile();
  const float netAtStop = volume_->waterLiveMl();
  const float rateAtStop = volume_->waterRateMlPerSec();

  stop(EXTRACTION_FINISHED);
  finishedNormally_ = true;

  if (measureTail) {
    settled_ = false;
    // Nothing is learned from a weak flow.
    // REMINDER (flow_control, decision of the user 2026-11-24, may change): the stop delay is NOT learned while a flow limit
    // applies. The level of the pump is then lowered, the flow read at the stop is noisy, and the water that comes after a stop is probably
    // partly a fixed volume (pipes), so a delay in seconds learned at a limited flow does not suit the full flow (and the other
    // way round). The delay of the normal extractions is kept as it is. To change later: learn a second delay for the limited mode
    // (another EEPROM value), or stop by a fixed volume. Locked by test/test_flow_limit_learning.cpp.
    // Each source also wants a flow strong enough to learn from (FlowVolume: STOP_LEARN_MIN_ML_PER_S; ScaleVolume: its own, on the weight).
    const bool learn = !flowLimited;
    volume_->beginSettle(now, netAtStop, rateAtStop, learn);
  }

}

void ExtractionController::startFlush(uint32_t now, uint16_t seconds) {
  if (isActive() || state_ == EXTRACTION_ERROR_NO_WATER || seconds == 0) {
    return;
  }
  flushSeconds_ = seconds;
  completed_ = false;
  flushStartWaterMl_ = volume_->waterLiveMl();   // not a reset: the values of the last extraction are kept
  enterPhase(EXTRACTION_FLUSHING, now);
}

// Counted like a MANUAL extraction (the water that goes in, no loss removed), ended by its volume (see update())
void ExtractionController::startWarm(uint32_t pressTime, uint16_t ml) {
  float flushedMl = 0.0f, flushedPart = 0.0f;
  const bool fromFlush = isFlush();
  const uint32_t flushStartedAt = phaseStartedAt_;
  if (fromFlush) {
    // read before the counters restart (beginExtraction_)
    flushedMl = max(volume_->waterLiveMl() - flushStartWaterMl_, 0.0f);
    flushedPart = onDemandProgress(millis());
    state_ = EXTRACTION_IDLE;   // replaces the flush: the pump and the valve stay on (enterPhase() below)
  }
  if (!beginExtraction_(pressTime, false)) {
    return;
  }
  carriedMl_ = flushedMl;
  carriedArc_ = flushedPart;
  volumeMl_ = (uint16_t)(carriedMl_ + 0.5f);
  if (fromFlush) {
    startedAt_ = flushStartedAt;   // the time of the flush is part of the duration too
    durationSeconds_ = (uint16_t)((uint32_t)(millis() - startedAt_) / 1000UL);
  }
  manual_ = true;
  warmMl_ = ml;
  enterPhase(EXTRACTION_WARMING, millis());
}

// Stops everything: pump first, then valve. Keeps the final volume and duration (not those of a flush).
void ExtractionController::stop(ExtractionState finalState) {
  if (!isActive()) {
    return;
  }

  // A flush is not an extraction: the final values of the last one are kept
  const bool flushing = isFlush();
  if (paused_) {   // stopped while it waited for water: the pause is not part of its duration
    paused_ = false;
    startedAt_ += (uint32_t)(millis() - pausedAt_);
  }

  state_ = finalState;
  phaseSecondsLeft_ = 0;
  preinfusionMlLeft_ = 0;

  // Pump first, valve second: the pressure is released to the drip tray once the pump is
  // stopped. Closing the valve before the pump would dead-head it.
  setPump(0);
  setValve(false);

  if (!flushing) {
    volume_->end();

    // Final values
    durationSeconds_ = (uint16_t)((uint32_t)(millis() - startedAt_) / 1000UL);
    volumeMl_ = cupVolumeMl();
    finalInMl_ = volume_->inMl();
    finalOutMl_ = volume_->outMl();
  }

  DEBUG_PRINTLN(F("Extraction stopped"));
}

float ExtractionController::waitTotalSeconds() const {
  float total = 0.0f;   // the wait of the profile: the pre-infusion phase whose pump is off
  for (uint8_t i = 0; i < profile_.phaseCount; i++) {
    const ProfilePhase &phase = profile_.phases[i];
    if (phase.kind == PROFILE_KIND_PREINFUSION && !phase.pumpRuns()) {
      total = (float)phase.durationSeconds;
    }
  }
  return total;
}

float ExtractionController::waitElapsedSeconds(uint32_t now) const {
  const float total = waitTotalSeconds();
  if (total <= 0.0f || state_ < EXTRACTION_PREINFUSION_WAIT) {
    return 0.0f;                                        // no wait, or not there yet
  }
  if (state_ == EXTRACTION_PREINFUSION_WAIT) {
    const float elapsed = (uint32_t)(now - phaseStartedAt_) / 1000.0f;
    return elapsed < total ? elapsed : total;
  }
  return total;                                         // the wait is over
}

float ExtractionController::preinfusionProgress(uint32_t now) {
  float done;
  if (state_ == EXTRACTION_PREINFUSION) {
    const ProfilePhase &phase = profile_.phases[phaseIndex_];
    const ProfileTarget *pumped = phase.find(PROFILE_TARGET_PUMPED);
    if (phase.find(PROFILE_TARGET_RESISTANCE) || !pumped || pumped->value <= 0.0f) {
      return -1.0f;   // "Auto"
    }
    done = (volume_->waterLiveMl() - phaseStartWaterMl_) / pumped->value;
  } else if (state_ == EXTRACTION_PREINFUSION_WAIT && phaseLimitMs() > 0) {
    done = (uint32_t)(now - phaseStartedAt_) / (float)phaseLimitMs();
  } else {
    return -1.0f;
  }
  return constrain(done, 0.0f, 1.0f);
}

float ExtractionController::onDemandProgress(uint32_t now) {
  float done = 0.0f;
  if (isFlush() && flushSeconds_ > 0) {
    done = (uint32_t)(now - phaseStartedAt_) / (flushSeconds_ * 1000.0f);
  } else if (isWarming() && warmMl_ > 0) {
    done = (carriedMl_ + volume_->cupLiveMl(true) + volume_->anticipationMl()) / (float)warmMl_;   // what ends the warm up (see update())
    // After a flush the arc goes on from where it was (no jump back, no restart): the rest of the ring is the rest of the water
    const float start = carriedMl_ / (float)warmMl_;
    if (carriedArc_ > 0.0f && start < 1.0f) {
      const float rest = max(done - start, 0.0f) / (1.0f - start);
      done = carriedArc_ + rest * (1.0f - carriedArc_);
    }
  }
  return done < 0.0f ? 0.0f : (done > 1.0f ? 1.0f : done);
}

uint32_t ExtractionController::phaseLimitMs() const {
  return phaseDurationSeconds(state_) * 1000UL;
}

// The duration of a phase (s): the profile's, or the time of the flush; none for the warm up
uint16_t ExtractionController::phaseDurationSeconds(ExtractionState phase) const {
  if (phase == EXTRACTION_FLUSHING) {
    return flushSeconds_;
  }
  if (phase == EXTRACTION_WARMING) {
    return 0;
  }
  return profile_.phases[phaseIndex_].durationSeconds;
}

// What the phase does. The flush and the warm up are not in the profile.
uint8_t ExtractionController::flagsOf(ExtractionState phase) const {
  if (phase == EXTRACTION_FLUSHING) {
    return PHASE_PUMP | PHASE_VALVE | PHASE_TIMED | PHASE_COUNTDOWN | PHASE_FLUSH;
  }
  if (phase == EXTRACTION_WARMING) {
    return PHASE_PUMP | PHASE_VALVE | PHASE_FLOW_CHECK;
  }

  const ProfilePhase &entry = profile_.phases[phaseIndex_];
  uint8_t flags = 0;
  if (entry.pumpRuns()) {
    flags |= PHASE_PUMP | PHASE_FLOW_CHECK;   // the no-flow safety watches every phase where the pump runs
  }
  if (entry.valve) {
    flags |= PHASE_VALVE;
  }
  if (entry.durationSeconds > 0) {
    flags |= PHASE_TIMED;
  }
  if (phase == EXTRACTION_PREINFUSION_WAIT || phase == EXTRACTION_MANUAL) {
    flags |= PHASE_COUNTDOWN;   // the screen shows the seconds left of these two
  }
  return flags;
}

// The state that shows a phase of the profile
ExtractionState ExtractionController::stateOfPhase(uint8_t index) const {
  if (manual_) {
    return EXTRACTION_MANUAL;
  }
  const ProfilePhase &entry = profile_.phases[index];
  if (entry.kind == PROFILE_KIND_PREINFUSION) {
    return entry.pumpRuns() ? EXTRACTION_PREINFUSION : EXTRACTION_PREINFUSION_WAIT;
  }
  return EXTRACTION_RUNNING;
}

void ExtractionController::enterProfilePhase(uint8_t index, uint32_t now) {
  phaseIndex_ = index;
  enterPhase(stateOfPhase(index), now);
}

// One pass, in this order: the flow sensor, the duration, the no-flow safety, the end of the phase (from the
// phase table), the countdowns for the screen, the volume and the target volume, the maximum duration.
void ExtractionController::update(uint32_t now, uint16_t targetVolumeMl) {
  // The sensors are read (the flow sensor is shared with the rest of the machine). The water of the OPV is estimated while the pump
  // runs at full power under pressure (not with the flow limit: the level of the pump is then lowered, its flow drops by design),
  // once the pump has settled
  const bool fullPressure = (state_ == EXTRACTION_RUNNING && !pumpRegulated()) || state_ == EXTRACTION_MANUAL;
  volume_->update(now, fullPressure && (uint32_t)(now - phaseStartedAt_) >= OUT_ESTIMATE_SETTLE_MS);

  // The scale is lost during the extraction (no weight any more, or the cup was taken): it goes on with the flow sensors, which have
  // counted since the start (no jump of the water; the cup becomes In - Out - loss). Never the other way: the target must stay compared
  // with the same measure.
  if (volume_ == &scaleVolume_ && isActive() && !scaleVolume_.healthy(now)) {
    volume_ = &flowVolume_;
    scaleLost_ = true;
    DEBUG_PRINTLN(F("Scale lost: the flow sensors go on"));
  }

  // The pressure says when the puck is full: only an AUTO extraction counts from there (not MANUAL, the flush, the warm up)
  if (!manual_ && !isWarming() && !paused_ &&
      (state_ == EXTRACTION_PREINFUSION || state_ == EXTRACTION_PREINFUSION_WAIT || state_ == EXTRACTION_RUNNING)) {
    flowVolume_.watchPressure(now, pressureBar_, pressureValid_);
  }

  settle(now);

  if (!isActive()) {
    return;
  }
  if (paused_) {
    if ((uint32_t)(now - pausedAt_) >= NO_WATER_PAUSE_MAX_MS) {
      endedBy(END_NO_WATER);              // nobody came back: the extraction ends, the standby can come
      stop(EXTRACTION_ERROR_NO_WATER);    // the valve closes (the pump is already off)
    }
    return;   // no water: nothing runs, nothing counts until resume()
  }

  if (pumpRegulated()) {
    regulatePump(now);   // the level that holds the flow or the pressure of the phase (FlowLimit.h, PressureControl.h)
  }

  uint8_t flags = flagsOf(state_);
  const uint32_t elapsedSeconds = (uint32_t)(now - startedAt_) / 1000UL;

  if (!(flags & PHASE_FLUSH)) {
    // A flush is not an extraction: its duration is not counted
    durationSeconds_ = (uint16_t)min(elapsedSeconds, (uint32_t)UINT16_MAX);
  }

  // ----- No-flow safety: the pump runs but the water does not enter the boiler -----
  if (flags & PHASE_FLOW_CHECK) {
    const float in = flow_.getVolumeIn();
    if (in - flowCheckMl_ >= NO_FLOW_MIN_ML) {
      flowCheckMl_ = in;
      flowCheckAt_ = now;
    } else if ((uint32_t)(now - flowCheckAt_) >= NO_FLOW_TIMEOUT_MS) {
      if (state_ == EXTRACTION_PREINFUSION || state_ == EXTRACTION_RUNNING) {
        pause(now);   // AUTO / profile: waits for the start button (not MANUAL, the flush, the warm up: they stop)
        return;
      }
      endedBy(END_NO_WATER);
      stop(EXTRACTION_ERROR_NO_WATER);
      return;
    }
  }

  // ----- End of the phase: its duration has elapsed (profile), or its pumped volume is reached (the pre-infusion) -----
  const uint32_t limitMs = phaseLimitMs();
  bool phaseOver = (flags & PHASE_TIMED) && limitMs > 0 && (uint32_t)(now - phaseStartedAt_) >= limitMs;
  if (!(flags & PHASE_FLUSH) && !isWarming()) {
    // "pumped": the water that went into the boiler (In - Out) since the start of THIS phase, as in GaggiMate
    const ProfileTarget *pumped = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PUMPED);
    if (pumped && targetReached(*pumped, volume_->waterMl() - phaseStartWaterMl_)) {
      phaseOver = true;
    }
    // The pressure (filtered) and the flow (In - Out) targets, after the first moment of the phase (PROFILE_TARGET_SETTLE_MS). A
    // pressure target is never reached without a pressure that can be trusted: the phase ends on its duration.
    if ((uint32_t)(now - phaseStartedAt_) >= PROFILE_TARGET_SETTLE_MS) {
      const ProfileTarget *pressure = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PRESSURE);
      if (pressure && pressureValid_ && targetReached(*pressure, pressureBar_)) {
        phaseOver = true;
      }
      const ProfileTarget *flowTarget = profile_.phases[phaseIndex_].find(PROFILE_TARGET_FLOW);
      if (flowTarget && targetReached(*flowTarget, volume_->waterRateMlPerSec())) {
        phaseOver = true;
      }
    }
    // "Auto" pre-infusion: the puck resists (the flow In - Out has dropped, see PuckResistance.h). At its timeout without that, the
    // extraction is NOT lost (asked by the user 2026-12-06; it stopped before): a puck that does not resist enough, a coarse grind or no
    // OPV pressure. It goes on at once with the extraction (the wait is skipped: nothing was soaked), up to the target volume.
    if (profile_.phases[phaseIndex_].find(PROFILE_TARGET_RESISTANCE)) {
      if (puck_.tick(now, volume_->waterRateMlPerSec())) {
        DEBUG_PRINT(F("Puck resists, peak ml/s ")); DEBUG_PRINTLN(puck_.peak());
        phaseOver = true;
      } else if (phaseOver) {
        degraded_ = true;   // the puck did not resist: its loss is not a normal one, no CAL
        uint8_t next = (uint8_t)(phaseIndex_ + 1);
        while (next < profile_.phaseCount && profile_.phases[next].kind == PROFILE_KIND_PREINFUSION && !profile_.phases[next].pumpRuns()) {
          next++;   // the wait (pump off) is not done
        }
        if (next < profile_.phaseCount) {
          phaseOver = false;
          enterProfilePhase(next, now);
          flags = flagsOf(state_);
        } else {   // (no phase after it in the profile: the end of the extraction, as for the last phase)
          endedBy(END_TIMER);
          stop(EXTRACTION_FINISHED);
          return;
        }
      }
    }
  }
  if (phaseOver) {
    if (!(flags & PHASE_FLUSH) && (uint8_t)(phaseIndex_ + 1) < profile_.phaseCount) {
      enterProfilePhase(phaseIndex_ + 1, now);   // the next phase of the profile
      flags = flagsOf(state_);
    } else {
      // The last phase ended by its duration, or the flush is over
      if (!(flags & PHASE_FLUSH)) {
        endedBy(END_TIMER);
      }
      completed_ = true;
      stop(EXTRACTION_FINISHED);
      return;
    }
  }

  // ----- Countdowns shown on the screen (rounded up: 5, 4, 3...) -----
  // PREINFUSION: millilitres left to send. Phases with a countdown: seconds left.
  phaseSecondsLeft_ = 0;
  preinfusionMlLeft_ = 0;
  if (state_ == EXTRACTION_PREINFUSION) {
    const ProfileTarget *pumped = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PUMPED);
    const float sent = volume_->waterMl() - phaseStartWaterMl_;
    if (pumped) {
      const float left = pumped->value - sent;
      preinfusionMlLeft_ = (left > 0.0f) ? (uint16_t)(left + 0.999f) : 0;
    } else {
      preinfusionMlLeft_ = (sent > 0.0f) ? (uint16_t)sent : 0;   // "Auto": nothing to count down, the water sent counts up
    }
  } else if (flags & PHASE_COUNTDOWN) {
    phaseSecondsLeft_ = secondsLeft(phaseLimitMs(), now);
  }

  if (flags & PHASE_FLUSH) {
    return;   // the volume of the extraction is final
  }

  // The warm up ends on its volume, a little before it as an extraction (the water of the stop fills the rest)
  if (isWarming() && carriedMl_ + volume_->cupLiveMl(true) + volume_->anticipationMl() >= (float)warmMl_) {
    completed_ = true;
    stop(EXTRACTION_FINISHED);
    return;
  }

  // ----- Volume in the cup, and target volume -----
  // The volume is updated in every phase (the pre-infusion water is counted), but only RUNNING ends
  // on the target volume.
  // The target is checked on every pass, with the volume counted so far (the pulses not yet converted included), and the pump
  // stops a little BEFORE it: the water that still comes after the stop fills the rest (see StopDelay.h).
  // The volume target of the profile is the one of the settings, given on every pass.
  // Any phase of a profile may have it (its value is always the volume of the menu); the AUTO profile has it in RUNNING only.
  ProfileTarget *volumetric = manual_ ? 0 : profile_.phases[phaseIndex_].find(PROFILE_TARGET_VOLUMETRIC);
  if (volumetric) {
    volumetric->value = (float)targetVolumeMl;
    if (targetReached(*volumetric, volume_->cupLiveMl(manual_) + volume_->anticipationMl())) {
      endedBy(END_TARGET);
      completed_ = true;
      finish(now);
      return;
    }
  }

  if ((uint32_t)(now - lastVolumeAt_) >= VOLUME_PERIOD_MS) {
    lastVolumeAt_ = now;
    volumeMl_ = cupVolumeMl();
    predictWaterEnd(now, volumetric);
  }

  // ----- Maximum extraction duration guard -----
  if (elapsedSeconds > (uint32_t)DURATION_MAX) {
    endedBy(END_MAX_TIME);
    stop(EXTRACTION_ERROR);
  }
}

// One step of WaterEnd: what is left before the target volume, or before the end of the last phase when it has a duration;
// the volume of the warm up
void ExtractionController::predictWaterEnd(uint32_t now, const ProfileTarget *volumetric) {
  if (isWarming()) {
    waterEnd_.step(max((float)warmMl_ - carriedMl_ - volume_->cupLiveMl(true) - volume_->anticipationMl(), 0.0f),
                   volume_->cupRateMlPerSec(), -1.0f, WARM_END_S);
    return;
  }
  if (state_ != EXTRACTION_RUNNING && state_ != EXTRACTION_MANUAL) {
    waterEnd_.reset();   // the pre-infusion
    return;
  }
  float mlLeft = -1.0f;
  if (volumetric) {
    mlLeft = max(volumetric->value - volume_->cupLiveMl(manual_) - volume_->anticipationMl(), 0.0f);
  }
  float secondsLeft = -1.0f;
  const uint32_t limitMs = phaseLimitMs();
  if (limitMs > 0 && (uint8_t)(phaseIndex_ + 1) >= profile_.phaseCount) {
    const uint32_t elapsedMs = (uint32_t)(now - phaseStartedAt_);
    secondsLeft = elapsedMs < limitMs ? (limitMs - elapsedMs) / 1000.0f : 0.0f;
  }
  waterEnd_.step(mlLeft, volume_->cupRateMlPerSec(), secondsLeft);
}

// Seconds left in a phase that started at phaseStartedAt_, rounded up; 0 once it has elapsed
uint16_t ExtractionController::secondsLeft(uint32_t phaseDurationMs, uint32_t now) const {
  const uint32_t phaseElapsedMs = (uint32_t)(now - phaseStartedAt_);
  if (phaseElapsedMs >= phaseDurationMs) {
    return 0;
  }
  return (uint16_t)((phaseDurationMs - phaseElapsedMs + 999UL) / 1000UL);
}

// Flow of the water that has to be heated, used by the model of the boiler (heating/BoilerControl.h): In - Out, never below 0. In is the flow of the
// pump; the part that goes back through the OPV valve (Out) does not go through the boiler, so it takes no heat. With In alone
// the heater was given up to 40 % too much power in a long extraction (the OPV opens when the puck gives way: 67 ml of 172 ml on
// 2026-11-24) and the temperature went over the setpoint. The flow sensors return mL/min.
float ExtractionController::inflowMlPerSec() {
  return isActive() ? netFlowMlPerSec() : 0.0f;
}

float ExtractionController::netFlowMlPerSec() {
  const float net = volume_->waterRateMlPerSec();
  return net > 0.0f ? net : 0.0f;
}

// The volume in the cup (see FlowVolume::cupMl); netMl_ keeps In - Out for the calibration
uint16_t ExtractionController::cupVolumeMl() {
  netMl_ = volume_->waterMl() + carriedMl_;
  if (carriedMl_ > 0.0f) {
    return (uint16_t)(max(netMl_, 0.0f) + 0.5f);   // a warm up after a flush: all the water, no loss
  }
  return volume_->cupMl(manual_);
}

// Called on every pass. After the pump stopped at the end of the main phase, STOP_SETTLE_MS later the water that came after
// it is known (StopDelay learns from it): the volume of the extraction is brought up to date (it was taken when the pump stopped,
// before this water).
void ExtractionController::settle(uint32_t now) {
  if (!volume_->settlePending()) {
    return;
  }
  // The pump started again (flush, warm up) or a new extraction began: the water that comes is not the one of the stop any more
  if (state_ != EXTRACTION_FINISHED) {
    volume_->cancelSettle();
    return;
  }
  if (!volume_->settle(now)) {
    return;
  }

  volumeMl_ = cupVolumeMl();   // with the water that came after the stop (also brings netMl_ up to date)
  finalInMl_ = volume_->inMl();
  finalOutMl_ = volume_->outMl();
  settled_ = true;
}

// Enter a phase: the profile gives the state of the pump and of the valve. The valve is opened BEFORE the
// pump is started, so the pump never pushes against a closed valve. Stopping the pump is the opposite:
// pump first.
void ExtractionController::enterPhase(ExtractionState phase, uint32_t now) {
  state_ = phase;
  phaseStartedAt_ = now;
  waterEnd_.reset();
  phaseStartWaterMl_ = volume_->waterMl();   // the "pumped" target of this phase counts from here
  constantFlowMlPerS_ = 0.0f;                // a CONSTANT_FLOW pump measures its flow in each phase (not again after a pause)
  constantFlowStartMl_ = -1.0f;

  const uint8_t flags = flagsOf(phase);
  const bool valveOpen = (flags & PHASE_VALVE) != 0;

  // The no-flow safety watches the pump phases: its reference restarts each time the pump starts
  if (flags & PHASE_FLOW_CHECK) {
    flowCheckMl_ = flow_.getVolumeIn();
    flowCheckAt_ = now;
  }

  if (flags & PHASE_PUMP) {
    startPhasePump(phase, now, valveOpen);
  } else {
    setPump(0);
    setValve(valveOpen);   // PREINFUSION_WAIT keeps it open: the pressure is held in the puck
  }

  // What the screen shows at once: the volume of the pre-infusion, the duration of a phase with a countdown
  if (phase == EXTRACTION_PREINFUSION) {
    const ProfileTarget *pumped = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PUMPED);
    preinfusionMlLeft_ = pumped ? (uint16_t)pumped->value : 0;   // "Auto": 0 ml sent so far
    puck_.begin(now);                                          // (used only by a phase that ends when the puck resists)
  }
  if (flags & PHASE_COUNTDOWN) {
    phaseSecondsLeft_ = phaseDurationSeconds(phase);
  }

  DEBUG_PRINT(F("Phase ")); DEBUG_PRINTLN(phase);
}

// The pump of a phase starts (the valve opened first): its level from the regulation, the profile, or full for the flush and the warm up
void ExtractionController::startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen) {
  setValve(valveOpen);
  if (pumpRegulated()) {
    beginRegulation(now);   // the level of the pump comes from the regulation from now on
  } else if (phase == EXTRACTION_FLUSHING || phase == EXTRACTION_WARMING) {
    setPump(PUMP_LEVEL_FULL);
  } else {
    setPump(profile_.phases[phaseIndex_].pump.level);
  }
}

// No water while the pump of an AUTO / profile extraction runs (asked by the user 2026-12-06: the coffee is not lost): the pump stops,
// the valve stays as it is, nothing else changes. The drop blinks (hasNoWaterError()) until resume() (the start button).
void ExtractionController::pause(uint32_t now) {
  paused_ = true;
  pausedAt_ = now;
  waterEnd_.reset();   // judged afresh after it
  degraded_ = true;   // its loss is not a normal one: no CAL
  setPump(0);
  DEBUG_PRINTLN(F("No water: paused"));
}

// The extraction goes on where it stopped, in the same phase: its time, the duration and the maximum duration do not count the pause,
// the water already sent counts. The no-flow safety watches again from now. Returns the length of the pause (0: not paused).
uint32_t ExtractionController::resume(uint32_t now) {
  if (!paused_) {
    return 0;
  }
  paused_ = false;
  const uint32_t pausedMs = (uint32_t)(now - pausedAt_);
  startedAt_ += pausedMs;
  phaseStartedAt_ += pausedMs;
  lastVolumeAt_ = now;
  flowCheckMl_ = flow_.getVolumeIn();
  flowCheckAt_ = now;
  if (state_ == EXTRACTION_PREINFUSION) {
    puck_.begin(now);   // "Auto": the pump starts again, its flow is judged afresh
  }
  startPhasePump(state_, now, (flagsOf(state_) & PHASE_VALVE) != 0);
  DEBUG_PRINTLN(F("Resumed"));
  return pausedMs;
}

// The relays are active high. The pump SSR is after the dimmer: it is on whenever the pump runs, at any level; the level itself is
// sent to the dimmer by the machine (pumpLevel()).
void ExtractionController::setPump(uint8_t level) {
  pumpLevel_ = level;
  digitalWrite(pumpPin_, level > 0 ? HIGH : LOW);
}

void ExtractionController::setValve(bool open) {
  digitalWrite(valvePin_, open ? HIGH : LOW);
}

// ------------------------------------------------------------
// The regulation of the pump (FLOW and PRESSURE pumps of the profiles)

bool ExtractionController::autoProfile() const {
  return profile_.id != 0 && strcmp(profile_.id, "current_auto") == 0;
}

bool ExtractionController::pumpRegulated() const {
  if (!isActive() || isFlush() || isWarming() || manual_) {
    return false;
  }
  return profile_.phases[phaseIndex_].pump.mode != PROFILE_PUMP_LEVEL;
}

float ExtractionController::pumpSetpoint(uint32_t now) const {
  if (!pumpRegulated()) {
    return 0.0f;
  }
  const ProfilePhase &phase = profile_.phases[phaseIndex_];
  if (phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
    return constantFlowMlPerS_;
  }
  const float target = phase.pump.mode == PROFILE_PUMP_PRESSURE ? phase.pump.pressureBar : phase.pump.flowMlPerS;
  if (phase.transitionSeconds <= 0.0f) {
    return target;
  }
  const float fraction = (uint32_t)(now - phaseStartedAt_) / (phase.transitionSeconds * 1000.0f);
  return phaseStartSetpoint_ + (target - phaseStartSetpoint_) * transitionProgress(phase.transition, fraction);
}

float ExtractionController::pressureSetpoint(uint32_t now) const {
  return pumpRegulated() && profile_.phases[phaseIndex_].pump.mode == PROFILE_PUMP_PRESSURE ? pumpSetpoint(now) : 0.0f;
}

// The setpoints of the previous phase are kept for the transitions that are not adaptive (GaggiMate: they start from the setpoint of
// the pump, the adaptive ones from the measure). The level of the pump goes on as it is: no jump between two phases.
void ExtractionController::beginRegulation(uint32_t now) {
  const ProfilePhase &phase = profile_.phases[phaseIndex_];
  const bool pressureMode = phase.pump.mode == PROFILE_PUMP_PRESSURE;
  const float measured = pressureMode ? (pressureValid_ ? pressureBar_ : 0.0f) : volume_->waterRateMlPerSec();
  phaseStartSetpoint_ = phase.adaptive ? measured : (pressureMode ? lastPressureSetpoint_ : lastFlowSetpoint_);

  const uint8_t levelNow = pumpLevel_;   // the pump of the previous phase (0 at the start of the extraction)
  const float flowStart = phase.pump.mode == PROFILE_PUMP_FLOW ? pumpSetpoint(now) : phase.pump.flowMlPerS;
  flowLimit_.begin(flowStart > 0.0f ? flowStart : 1.0f, now, flow_.getVolumeIn(), levelNow > 0 ? (float)levelNow : -1.0f);
  // The pressure: a PRESSURE pump goes on from the level the pump has (or, when it was off, from the feedforward of its setpoint). The
  // pressure limit of a FLOW pump is a ceiling that starts at the level the pump has (open when it was off): under the limit it opens at
  // once (the error is large), at the limit it holds the pressure without a jump.
  if (pressureMode) {
    pressureControl_.begin(levelNow > 0 ? driveOfPumpLevel(levelNow) : PRESSURE_FF_PERCENT_PER_BAR * pumpSetpoint(now));
  } else {
    pressureControl_.begin(levelNow > 0 ? driveOfPumpLevel(levelNow) : 100.0f);
  }
  controlAt_ = now;   // the grid of the steps starts here
  lastControlAt_ = now;
  levelSentAt_ = now;

  if (phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
    if (constantFlowMlPerS_ > 0.0f) {
      // After a pause: the flow measured before it is held again, from the level of the limit (the pump was off)
      flowLimit_.begin(constantFlowMlPerS_, now, flowVolume_.waterMl(), levelNow > 0 ? (float)levelNow : -1.0f);
      setPump(flowLimit_.level());
    } else {
      setPump(PUMP_LEVEL_FULL);   // the flow the pump gives at full power is measured first (regulateConstantFlow())
    }
    return;
  }

  if (pressureMode && !pressureValid_) {
    setPump(PUMP_LEVEL_FULL);
  } else if (pressureMode) {
    setPump(pumpLevelOfDrive(pressureControl_.drive()));
  } else {
    setPump(flowLimit_.level());
  }
}

// The steps are on a fixed grid, one every PRESSURE_CONTROL_PERIOD_MS from the start of the regulation (asked by the user 2026-12-09):
// the next one is due one period after this one was DUE, not after the pass that ran it, so a long pass of the loop delays one step
// and never shifts the ones after it. A step late by a whole period or more (a pass longer than the period) is not caught up with a
// burst of steps: the grid starts again from now. The controllers get the real time since the last step (dt).
void ExtractionController::regulatePump(uint32_t now) {
  if ((uint32_t)(now - controlAt_) < PRESSURE_CONTROL_PERIOD_MS) {
    return;
  }
  controlAt_ += PRESSURE_CONTROL_PERIOD_MS;   // this step was due then
  if ((uint32_t)(now - controlAt_) >= PRESSURE_CONTROL_PERIOD_MS) {
    controlAt_ = now;   // a period or more behind: back on a grid from now
  }
  const float dt = (uint32_t)(now - lastControlAt_) / 1000.0f;
  lastControlAt_ = now;

  const ProfilePhase &phase = profile_.phases[phaseIndex_];
  const float setpoint = pumpSetpoint(now);
  uint8_t level;

  if (phase.pump.mode == PROFILE_PUMP_CONSTANT_FLOW) {
    level = regulateConstantFlow(now);
    // The pressure limit, as for a FLOW pump
    if (phase.pump.pressureBar > 0.0f && pressureValid_) {
      const uint8_t pressureLevel = pumpLevelOfDrive(pressureControl_.step(phase.pump.pressureBar, pressureBar_, pressureRate_, dt));
      level = pressureLevel < level ? pressureLevel : level;
    }
  } else if (phase.pump.mode == PROFILE_PUMP_FLOW) {
    lastFlowSetpoint_ = setpoint;
    flowLimit_.setLimit(setpoint);
    level = flowLimit_.tick(now, flow_.getVolumeIn());
    // The pressure limit: the lower of the two levels (the pressure controller is a ceiling that climbs to 100 % under the limit)
    if (phase.pump.pressureBar > 0.0f && pressureValid_) {
      const uint8_t pressureLevel = pumpLevelOfDrive(pressureControl_.step(phase.pump.pressureBar, pressureBar_, pressureRate_, dt));
      level = pressureLevel < level ? pressureLevel : level;
    }
  } else {
    lastPressureSetpoint_ = setpoint;
    if (!pressureValid_) {
      level = PUMP_LEVEL_FULL;   // no transducer: the pump as before it, the OPV limits the pressure
    } else {
      level = pumpLevelOfDrive(pressureControl_.step(setpoint, pressureBar_, pressureRate_, dt));
    }
    // The flow limit: the lower of the two levels
    if (phase.pump.flowMlPerS > 0.0f) {
      const uint8_t flowLevel = flowLimit_.tick(now, flow_.getVolumeIn());
      level = flowLevel < level ? flowLevel : level;
    }
  }
  // A new level at most every PUMP_LEVEL_HOLD_MS (the dimmer reads each write back: a level that changes on every write is never
  // confirmed), at once to stop the pump
  if (level != pumpLevel_ && ((uint32_t)(now - levelSentAt_) >= PUMP_LEVEL_HOLD_MS || level == 0)) {
    levelSentAt_ = now;
    setPump(level);
  }
}

// A CONSTANT_FLOW pump (the "Constant Flow" profile, asked by the user 2026-12-08). The flow through the puck is In - Out: the water that
// goes back through the OPV does not go through the coffee. The pump runs at full power while the puck settles (CONSTANT_FLOW_SETTLE_MS),
// then In - Out is averaged over CONSTANT_FLOW_MEASURE_MS: that is the flow the pump can push through this puck. The pump then goes
// straight to CONSTANT_FLOW_START_LEVEL (above it the level hardly changes the flow) and the measured flow is a
// ceiling held by FlowLimit on In - Out: when the puck erodes and resists less, the flow would rise and the level of the pump is lowered
// (the pressure drops, the OPV closes first); under it the level climbs back up to 100 %.
uint8_t ExtractionController::regulateConstantFlow(uint32_t now) {
  const float net = flowVolume_.waterMl();   // In - Out (the flow sensors, also in a weighed extraction)
  if (constantFlowMlPerS_ > 0.0f) {
    return flowLimit_.tick(now, net);
  }

  const uint32_t inPhase = (uint32_t)(now - phaseStartedAt_);
  if (inPhase < CONSTANT_FLOW_SETTLE_MS) {
    return PUMP_LEVEL_FULL;
  }
  if (constantFlowStartMl_ < 0.0f) {
    constantFlowStartMl_ = net;
    constantFlowStartAt_ = now;
    return PUMP_LEVEL_FULL;
  }
  const uint32_t measured = (uint32_t)(now - constantFlowStartAt_);
  if (measured < CONSTANT_FLOW_MEASURE_MS) {
    return PUMP_LEVEL_FULL;
  }

  // The flow to hold: at least the lowest flow limit of the menu (under it the no-flow safety could stop a slow puck), at most the cap
  // of the phase (the LIMIT of the menu), if there is one
  float flow = (net - constantFlowStartMl_) * 1000.0f / (float)measured;
  const float lowest = FLOW_LIMIT_MIN_TENTHS / 10.0f;
  flow = flow < lowest ? lowest : flow;
  const float cap = profile_.phases[phaseIndex_].pump.flowMlPerS;
  if (cap > 0.0f && flow > cap) {
    flow = cap;
  }
  constantFlowMlPerS_ = flow;
  lastFlowSetpoint_ = flow;   // a FLOW phase after it that is not adaptive starts from it
  flowLimit_.begin(flow, now, net, (float)CONSTANT_FLOW_START_LEVEL);
  DEBUG_PRINT(F("Constant flow, ml/s ")); DEBUG_PRINTLN(flow);
  return flowLimit_.tick(now, net);
}
