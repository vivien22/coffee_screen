// ExtractionController.cpp: phases of an extraction, safeties (no flow, maximum duration) and the volume estimate.

#include "ExtractionController.h"
#include "../../common/config/Config.h"
#include "../../common/config/Debug.h"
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
ExtractionController::ExtractionController(uint8_t pumpPin, uint8_t valvePin, FlowSensor &flow, CupCounter &cup) :
  pump_(pumpPin, valvePin),
  flow_(flow),
  cup_(cup),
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
  pump_.begin();
}

void ExtractionController::setCooldownPump(bool valveOpen, bool pumpOn) {
  if (isActive()) {
    return;
  }
  pump_.run(valveOpen, pumpOn ? PUMP_LEVEL_FULL : 0);
}

void ExtractionController::setValveByHand(bool open) {
  if (isActive()) {
    return;
  }
  pump_.run(open, 0);
}

void ExtractionController::setCalibrationPump(bool valveOpen, uint8_t level) {
  if (isActive()) {
    return;
  }
  pump_.run(valveOpen, level);
}

void ExtractionController::setNoWaterError() {
  if (!isActive()) {
    state_ = EXTRACTION_ERROR_NO_WATER;
  }
}

// Clears the no-water error (the user did a long push).
void ExtractionController::clearError() {
  if (state_ == EXTRACTION_ERROR_NO_WATER && !pump_.locked()) {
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

  // The source of the cup: the scale if a weight came a moment ago (kept to the end, see CupCounter::update()), else the flow
  // sensors; the measure of the previous stop ends on the source that had it, the counters restart
  cup_.start(now, weigh);
  pump_.newExtraction();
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
  cup_.useFirstDrop(profile_.countsFirstDrop());   // read from the phases as they will run (ShotProfile.h)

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
  }
  pump_.lock();   // the cooldown, or nothing: off too
  state_ = EXTRACTION_ERROR_NO_WATER;
}

void ExtractionController::pumpFault() {
  if (pump_.level() == 0) {
    return;
  }
  if (isActive()) {
    endedBy(END_DIMMER);
    stop(EXTRACTION_ERROR);
  } else {
    pump_.stopPump();   // the cooldown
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
  const float netAtStop = cup_.source().waterLiveMl();
  const float rateAtStop = cup_.source().waterRateMlPerSec();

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
    cup_.source().beginSettle(now, netAtStop, rateAtStop, learn);
  }

}

void ExtractionController::startFlush(uint32_t now, uint16_t seconds) {
  if (isActive() || state_ == EXTRACTION_ERROR_NO_WATER || seconds == 0) {
    return;
  }
  flushSeconds_ = seconds;
  completed_ = false;
  flushStartWaterMl_ = cup_.source().waterLiveMl();   // not a reset: the values of the last extraction are kept
  enterPhase(EXTRACTION_FLUSHING, now);
}

// Counted like a MANUAL extraction (the water that goes in, no loss removed), ended by its volume (see update())
void ExtractionController::startWarm(uint32_t pressTime, uint16_t ml) {
  float flushedMl = 0.0f, flushedPart = 0.0f;
  const bool fromFlush = isFlush();
  const uint32_t flushStartedAt = phaseStartedAt_;
  if (fromFlush) {
    // read before the counters restart (beginExtraction_)
    flushedMl = max(cup_.source().waterLiveMl() - flushStartWaterMl_, 0.0f);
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

  pump_.off();   // pump first, valve second

  if (!flushing) {
    cup_.source().end();

    // Final values
    durationSeconds_ = (uint16_t)((uint32_t)(millis() - startedAt_) / 1000UL);
    volumeMl_ = cupVolumeMl();
    finalInMl_ = cup_.source().inMl();
    finalOutMl_ = cup_.source().outMl();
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
    done = (cup_.source().waterLiveMl() - phaseStartWaterMl_) / pumped->value;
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
    done = warmedMl() / (float)warmMl_;   // what ends the warm up (see update())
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

// One pass, in this order: the flow sensor, the pause, the pump regulation, the duration, the no-flow safety (waterMissing()), the end of
// the phase (phaseOver(), puckTimedOut(), nextPhaseOrEnd()), the countdowns for the screen, the warm up and the target volume
// (targetVolumeReached()), the volume, the maximum duration (tooLong()). A step that ends the extraction returns true: the pass is over.
void ExtractionController::update(uint32_t now, uint16_t targetVolumeMl) {
  // The sensors are read (the flow sensor is shared with the rest of the machine). The water of the OPV is estimated while the pump
  // runs at full power under pressure (not with the flow limit: the level of the pump is then lowered, its flow drops by design),
  // once the pump has settled
  const bool fullPressure = (state_ == EXTRACTION_RUNNING && !pumpRegulated()) || state_ == EXTRACTION_MANUAL;
  // Then, while something runs, the fall back to the flow sensors if the scale is lost (CupCounter::update())
  cup_.update(now, fullPressure && (uint32_t)(now - phaseStartedAt_) >= OUT_ESTIMATE_SETTLE_MS, isActive());

  // The pressure says when the puck is full: only an AUTO extraction counts from there (not MANUAL, the flush, the warm up)
  if (!manual_ && !isWarming() && !paused_ &&
      (state_ == EXTRACTION_PREINFUSION || state_ == EXTRACTION_PREINFUSION_WAIT || state_ == EXTRACTION_RUNNING)) {
    cup_.watchPuck(now, now - startedAt_, pressureBar_, pressureValid_);   // the time of the extraction, its pauses left out
  }

  settle(now);

  if (!isActive()) {
    return;
  }
  if (pauseExpired(now)) {
    return;
  }

  if (pumpRegulated() && pump_.stepDue(now)) {
    pump_.step(pumpCommand(now), pumpMeasures(), now);   // the level that holds the flow or the pressure of the phase
  }

  uint8_t flags = flagsOf(state_);
  const uint32_t elapsedSeconds = (uint32_t)(now - startedAt_) / 1000UL;

  if (!(flags & PHASE_FLUSH)) {
    // A flush is not an extraction: its duration is not counted
    durationSeconds_ = (uint16_t)min(elapsedSeconds, (uint32_t)UINT16_MAX);
  }

  // Each step that may end the extraction (or pause it) returns true: the pass is over. `flags` is read again by the steps that
  // change the phase, and the following steps use the new ones.
  if (waterMissing(now)) {
    return;
  }

  bool phaseEnded = phaseOver(now, flags);
  if (puckTimedOut(now, flags, phaseEnded)) {
    return;
  }
  if (nextPhaseOrEnd(now, flags, phaseEnded)) {
    return;
  }

  updateCountdowns(now, flags);

  if (flags & PHASE_FLUSH) {
    return;   // the volume of the extraction is final
  }

  ProfileTarget *volumetric = 0;
  if (targetVolumeReached(now, targetVolumeMl, volumetric)) {
    return;
  }

  if ((uint32_t)(now - lastVolumeAt_) >= VOLUME_PERIOD_MS) {
    lastVolumeAt_ = now;
    volumeMl_ = cupVolumeMl();
    predictWaterEnd(now, volumetric);
  }

  tooLong(elapsedSeconds);   // the last step: nothing follows
}

// The pause for lack of water: nothing runs and nothing counts until resume(), so the pass is over (true). A pause nobody ends stops
// the extraction after NO_WATER_PAUSE_MAX_MS.
bool ExtractionController::pauseExpired(uint32_t now) {
  if (!paused_) {
    return false;
  }
  if ((uint32_t)(now - pausedAt_) >= NO_WATER_PAUSE_MAX_MS) {
    endedBy(END_NO_WATER);              // nobody came back: the extraction ends, the standby can come
    stop(EXTRACTION_ERROR_NO_WATER);    // the valve closes (the pump is already off)
  }
  return true;   // no water: nothing runs, nothing counts until resume()
}

// ----- No-flow safety: the pump runs but the water does not enter the boiler -----
// True when the extraction was paused or stopped for lack of water.
bool ExtractionController::waterMissing(uint32_t now) {
  if (!(flagsOf(state_) & PHASE_FLOW_CHECK)) {
    return false;
  }
  const float in = flow_.getVolumeIn();

  // A regulated pump that its regulation has stopped (level 0: the pressure is over the setpoint or the limit of the phase, a choked
  // puck) moves no water by design: that time is not "no water". The reference follows meanwhile, so the safety counts again from the
  // moment the pump runs again (a tank that emptied meanwhile is found NO_FLOW_TIMEOUT_MS later). Only the regulated phases: a pump off
  // by the profile has no flow check, and MANUAL, the warm up and the levels of a profile never give 0 while they run.
  if (pumpRegulated() && pump_.level() == 0) {
    flowCheckMl_ = in;
    flowCheckAt_ = now;
    return false;
  }

  if (in - flowCheckMl_ >= NO_FLOW_MIN_ML) {
    flowCheckMl_ = in;
    flowCheckAt_ = now;
  } else if ((uint32_t)(now - flowCheckAt_) >= NO_FLOW_TIMEOUT_MS) {
    if (state_ == EXTRACTION_PREINFUSION || state_ == EXTRACTION_RUNNING) {
      pause(now);   // AUTO / profile: waits for the start button (not MANUAL, the flush, the warm up: they stop)
      return true;
    }
    endedBy(END_NO_WATER);
    stop(EXTRACTION_ERROR_NO_WATER);
    return true;
  }
  return false;
}

// ----- End of the phase: its duration has elapsed (profile), or its pumped volume is reached (the pre-infusion) -----
// Only reads: true when the phase is over by its duration or by one of its targets (not the volume target, see targetVolumeReached()).
bool ExtractionController::phaseOver(uint32_t now, uint8_t flags) const {
  const uint32_t limitMs = phaseLimitMs();
  bool over = (flags & PHASE_TIMED) && limitMs > 0 && (uint32_t)(now - phaseStartedAt_) >= limitMs;
  if (!(flags & PHASE_FLUSH) && !isWarming()) {
    // "pumped": the water that went into the boiler (In - Out) since the start of THIS phase, as in GaggiMate
    const ProfileTarget *pumped = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PUMPED);
    if (pumped && targetReached(*pumped, cup_.source().waterMl() - phaseStartWaterMl_)) {
      over = true;
    }
    // The pressure (filtered) and the flow (In - Out) targets, after the first moment of the phase (PROFILE_TARGET_SETTLE_MS). A
    // pressure target is never reached without a pressure that can be trusted: the phase ends on its duration.
    if ((uint32_t)(now - phaseStartedAt_) >= PROFILE_TARGET_SETTLE_MS) {
      const ProfileTarget *pressure = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PRESSURE);
      if (pressure && pressureValid_ && targetReached(*pressure, pressureBar_)) {
        over = true;
      }
      const ProfileTarget *flowTarget = profile_.phases[phaseIndex_].find(PROFILE_TARGET_FLOW);
      if (flowTarget && targetReached(*flowTarget, cup_.source().waterRateMlPerSec())) {
        over = true;
      }
    }
  }
  return over;
}

// "Auto" pre-infusion: the puck resists (the flow In - Out has dropped, see PuckResistance.h). At its timeout without that, the
// extraction is NOT lost (asked by the user 2026-12-06): a puck that does not resist enough, a coarse grind or no
// OPV pressure. It goes on at once with the extraction (the wait is skipped: nothing was soaked), up to the target volume.
// puck_.tick() is called on EVERY pass of an "Auto" phase, even when the phase is already over. `phaseEnded` is the answer of phaseOver():
// it becomes true when the puck resists, false when the next phase was entered here (`flags` are read again then). True when the extraction
// ended (no phase after the pre-infusion).
bool ExtractionController::puckTimedOut(uint32_t now, uint8_t &flags, bool &phaseEnded) {
  if ((flags & PHASE_FLUSH) || isWarming() || !profile_.phases[phaseIndex_].find(PROFILE_TARGET_RESISTANCE)) {
    return false;
  }
  if (puck_.tick(now, cup_.source().waterRateMlPerSec())) {
    DEBUG_PRINT(F("Puck resists, peak ml/s ")); DEBUG_PRINTLN(puck_.peak());
    phaseEnded = true;
  } else if (phaseEnded) {
    degraded_ = true;   // the puck did not resist: its loss is not a normal one, no CAL
    uint8_t next = (uint8_t)(phaseIndex_ + 1);
    while (next < profile_.phaseCount && profile_.phases[next].kind == PROFILE_KIND_PREINFUSION && !profile_.phases[next].pumpRuns()) {
      next++;   // the wait (pump off) is not done
    }
    if (next < profile_.phaseCount) {
      phaseEnded = false;
      enterProfilePhase(next, now);
      flags = flagsOf(state_);
    } else {   // (no phase after it in the profile: the end of the extraction, as for the last phase)
      endedBy(END_TIMER);
      stop(EXTRACTION_FINISHED);
      return true;
    }
  }
  return false;
}

// The phase is over: the next phase of the profile, or the end of the extraction (true) for the last phase and for the flush.
bool ExtractionController::nextPhaseOrEnd(uint32_t now, uint8_t &flags, bool phaseEnded) {
  if (!phaseEnded) {
    return false;
  }
  if (!(flags & PHASE_FLUSH) && (uint8_t)(phaseIndex_ + 1) < profile_.phaseCount) {
    enterProfilePhase(phaseIndex_ + 1, now);   // the next phase of the profile
    flags = flagsOf(state_);
    return false;
  }
  // The last phase ended by its duration, or the flush is over
  if (!(flags & PHASE_FLUSH)) {
    endedBy(END_TIMER);
  }
  completed_ = true;
  stop(EXTRACTION_FINISHED);
  return true;
}

// ----- Countdowns shown on the screen (rounded up: 5, 4, 3...) -----
// PREINFUSION: millilitres left to send. Phases with a countdown: seconds left.
void ExtractionController::updateCountdowns(uint32_t now, uint8_t flags) {
  phaseSecondsLeft_ = 0;
  preinfusionMlLeft_ = 0;
  if (state_ == EXTRACTION_PREINFUSION) {
    const ProfileTarget *pumped = profile_.phases[phaseIndex_].find(PROFILE_TARGET_PUMPED);
    const float sent = cup_.source().waterMl() - phaseStartWaterMl_;
    if (pumped) {
      const float left = pumped->value - sent;
      preinfusionMlLeft_ = (left > 0.0f) ? (uint16_t)(left + 0.999f) : 0;
    } else {
      preinfusionMlLeft_ = (sent > 0.0f) ? (uint16_t)sent : 0;   // "Auto": nothing to count down, the water sent counts up
    }
  } else if (flags & PHASE_COUNTDOWN) {
    phaseSecondsLeft_ = secondsLeft(phaseLimitMs(), now);
  }
}

// The end on a volume: the warm up on its volume, an AUTO extraction on its target volume (true when it ended). `volumetric` is the
// volume target of the phase in progress (0 without), for the prediction of the end of the water.
// The warm up ends a little before its volume as an extraction does (the water of the stop fills the rest).
// The target is checked on EVERY pass, with the volume counted so far (the pulses not yet converted included), and the pump
// stops a little BEFORE it: the water that still comes after the stop fills the rest (see StopDelay.h).
// The volume target of the profile is the one of the settings, given on every pass. Any phase of a profile may have it (its value is
// always the volume of the menu); the AUTO profile has it in RUNNING only. The volume is updated in every phase (the pre-infusion
// water is counted), but only RUNNING ends on the target volume.
bool ExtractionController::targetVolumeReached(uint32_t now, uint16_t targetVolumeMl, ProfileTarget *&volumetric) {
  if (isWarming() && warmedMl() >= (float)warmMl_) {
    completed_ = true;
    stop(EXTRACTION_FINISHED);
    return true;
  }

  volumetric = manual_ ? 0 : profile_.phases[phaseIndex_].find(PROFILE_TARGET_VOLUMETRIC);
  if (volumetric) {
    volumetric->value = (float)targetVolumeMl;
    if (targetReached(*volumetric, cup_.source().cupLiveMl(manual_) + cup_.source().anticipationMl())) {
      endedBy(END_TARGET);
      completed_ = true;
      finish(now);
      return true;
    }
  }
  return false;
}

// ----- Maximum extraction duration guard -----
bool ExtractionController::tooLong(uint32_t elapsedSeconds) {
  if (elapsedSeconds > (uint32_t)DURATION_MAX) {
    endedBy(END_MAX_TIME);
    stop(EXTRACTION_ERROR);
    return true;
  }
  return false;
}

// One step of WaterEnd: what is left before the target volume, or before the end of the last phase when it has a duration;
// the volume of the warm up
void ExtractionController::predictWaterEnd(uint32_t now, const ProfileTarget *volumetric) {
  if (isWarming()) {
    waterEnd_.step(max((float)warmMl_ - warmedMl(), 0.0f),
                   cup_.source().cupRateMlPerSec(), -1.0f, WARM_END_S);
    return;
  }
  if (state_ != EXTRACTION_RUNNING && state_ != EXTRACTION_MANUAL) {
    waterEnd_.reset();   // the pre-infusion
    return;
  }
  float mlLeft = -1.0f;
  if (volumetric) {
    mlLeft = max(volumetric->value - cup_.source().cupLiveMl(manual_) - cup_.source().anticipationMl(), 0.0f);
  }
  float secondsLeft = -1.0f;
  const uint32_t limitMs = phaseLimitMs();
  if (limitMs > 0 && (uint8_t)(phaseIndex_ + 1) >= profile_.phaseCount) {
    const uint32_t elapsedMs = (uint32_t)(now - phaseStartedAt_);
    secondsLeft = elapsedMs < limitMs ? (limitMs - elapsedMs) / 1000.0f : 0.0f;
  }
  waterEnd_.step(mlLeft, cup_.source().cupRateMlPerSec(), secondsLeft);
}

// Seconds left in a phase that started at phaseStartedAt_, rounded up; 0 once it has elapsed
uint16_t ExtractionController::secondsLeft(uint32_t phaseDurationMs, uint32_t now) const {
  const uint32_t phaseElapsedMs = (uint32_t)(now - phaseStartedAt_);
  if (phaseElapsedMs >= phaseDurationMs) {
    return 0;
  }
  return (uint16_t)((phaseDurationMs - phaseElapsedMs + 999UL) / 1000UL);
}

// Flow of the water that has to be heated, used by the model of the boiler (boiler/BoilerControl.h): In - Out, never below 0. In is the flow of the
// pump; the part that goes back through the OPV valve (Out) does not go through the boiler, so it takes no heat. With In alone
// the heater was given up to 40 % too much power in a long extraction (the OPV opens when the puck gives way: 67 ml of 172 ml on
// 2026-11-24) and the temperature went over the setpoint. The flow sensors return mL/min.
float ExtractionController::inflowMlPerSec() {
  return isActive() ? netFlowMlPerSec() : 0.0f;
}

float ExtractionController::netFlowMlPerSec() {
  const float net = cup_.source().waterRateMlPerSec();
  return net > 0.0f ? net : 0.0f;
}

// The volume in the cup (see FlowVolume::cupMl); netMl_ keeps In - Out for the calibration
uint16_t ExtractionController::cupVolumeMl() {
  netMl_ = cup_.source().waterMl() + carriedMl_;
  if (carriedMl_ > 0.0f) {
    return (uint16_t)(max(netMl_, 0.0f) + 0.5f);   // a warm up after a flush: all the water, no loss
  }
  return cup_.source().cupMl(manual_);
}

// Called on every pass. After the pump stopped at the end of the main phase, STOP_SETTLE_MS later the water that came after
// it is known (StopDelay learns from it): the volume of the extraction is brought up to date (it was taken when the pump stopped,
// before this water).
void ExtractionController::settle(uint32_t now) {
  if (!cup_.source().settlePending()) {
    return;
  }
  // The pump started again (flush, warm up) or a new extraction began: the water that comes is not the one of the stop any more
  if (state_ != EXTRACTION_FINISHED) {
    cup_.source().cancelSettle();
    return;
  }
  if (!cup_.source().settle(now)) {
    return;
  }

  volumeMl_ = cupVolumeMl();   // with the water that came after the stop (also brings netMl_ up to date)
  finalInMl_ = cup_.source().inMl();
  finalOutMl_ = cup_.source().outMl();
  settled_ = true;
}

// Enter a phase: the profile gives the state of the pump and of the valve (PumpController keeps the order of the relays).
void ExtractionController::enterPhase(ExtractionState phase, uint32_t now) {
  state_ = phase;
  phaseStartedAt_ = now;
  waterEnd_.reset();
  phaseStartWaterMl_ = cup_.source().waterMl();   // the "pumped" target of this phase counts from here
  pump_.newPhase();                          // a CONSTANT_FLOW pump measures its flow in each phase (see beginRegulation() for a pause)

  const uint8_t flags = flagsOf(phase);
  const bool valveOpen = (flags & PHASE_VALVE) != 0;

  // The no-flow safety watches the pump phases: its reference restarts each time the pump starts
  if (flags & PHASE_FLOW_CHECK) {
    flowCheckMl_ = flow_.getVolumeIn();
    flowCheckAt_ = now;
  }

  if (flags & PHASE_PUMP) {
    startPhasePump(phase, now, valveOpen, false);
  } else {
    pump_.run(valveOpen, 0);   // PREINFUSION_WAIT keeps it open: the pressure is held in the puck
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
void ExtractionController::startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen, bool resumed) {
  if (pumpRegulated()) {
    beginRegulation(now, valveOpen, resumed);   // the level of the pump comes from the regulation from now on
  } else if (phase == EXTRACTION_FLUSHING || phase == EXTRACTION_WARMING) {
    pump_.run(valveOpen, PUMP_LEVEL_FULL);
  } else {
    pump_.run(valveOpen, profile_.phases[phaseIndex_].pump.level);
  }
}

// No water while the pump of an AUTO / profile extraction runs (asked by the user 2026-12-06: the coffee is not lost): the pump stops,
// the valve stays as it is, nothing else changes. The drop blinks (hasNoWaterError()) until resume() (the start button).
void ExtractionController::pause(uint32_t now) {
  paused_ = true;
  pausedAt_ = now;
  waterEnd_.reset();   // judged afresh after it
  degraded_ = true;   // its loss is not a normal one: no CAL
  pump_.stopPump();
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
  startPhasePump(state_, now, (flagsOf(state_) & PHASE_VALVE) != 0, true);
  DEBUG_PRINTLN(F("Resumed"));
  return pausedMs;
}

// ------------------------------------------------------------
// The regulated pumps of the profiles (FLOW, PRESSURE, CONSTANT_FLOW): what the phase asks for, pump/PumpController.h does it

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
    return pump_.constantFlow();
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
// the pump, the adaptive ones from the measure). After a pause every transition keeps its start, as its time goes on where it stopped:
// taken again, from the last setpoint (already on the way) the setpoint would jump ahead, and from the measure (fallen during the
// pause) it would jump back.
void ExtractionController::beginRegulation(uint32_t now, bool valveOpen, bool resumed) {
  const ProfilePhase &phase = profile_.phases[phaseIndex_];
  const bool pressureMode = phase.pump.mode == PROFILE_PUMP_PRESSURE;
  if (!resumed) {
    const float measured = pressureMode ? (pressureValid_ ? pressureBar_ : 0.0f) : cup_.source().waterRateMlPerSec();
    const float last = pressureMode ? pump_.lastPressureSetpoint() : pump_.lastFlowSetpoint();
    phaseStartSetpoint_ = phase.adaptive ? measured : last;
  }
  pump_.beginRegulation(valveOpen, pumpCommand(now), pumpMeasures(), now);
}

PumpCommand ExtractionController::pumpCommand(uint32_t now) const {
  const ProfilePump &pump = profile_.phases[phaseIndex_].pump;
  PumpCommand command;
  command.mode = pump.mode == PROFILE_PUMP_PRESSURE ? PUMP_HOLD_PRESSURE :
                 pump.mode == PROFILE_PUMP_FLOW ? PUMP_HOLD_FLOW : PUMP_HOLD_CONSTANT_FLOW;
  command.setpoint = pumpSetpoint(now);
  command.pressureLimit = pump.pressureBar;
  command.flowLimit = pump.flowMlPerS;
  command.phaseMs = (uint32_t)(now - phaseStartedAt_);
  return command;
}

PumpMeasures ExtractionController::pumpMeasures() {
  PumpMeasures measures;
  measures.pressureBar = pressureBar_;
  measures.pressureRate = pressureRate_;
  measures.pressureValid = pressureValid_;
  measures.inMl = flow_.getVolumeIn();
  measures.netMl = cup_.sensorWaterMl();   // the flow sensors, also in a weighed extraction
  return measures;
}
