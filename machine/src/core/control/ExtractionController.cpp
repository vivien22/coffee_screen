// ExtractionController.cpp: phases of an extraction and its safeties (no flow, maximum duration); the volume comes from core/volume/.

#include "ExtractionController.h"
#include "../../common/config/Config.h"

// ------------------------------------------------------------
// The phases come from the profile (ShotProfile.h, Profiles.h, docs/profiles/current_auto.json):
//
//   phase              pump  valve  ends on                      then
//   (no water in PREINFUSION or RUNNING: paused, the pump off and the valve as it is, until the start button: resume())
//   PREINFUSION        on    open   its volume (or the timeout)  PREINFUSION_WAIT (RUNNING if the wait is 0)
//                                   "Auto": the puck resists
//                                   (at the timeout: RUNNING, the wait is skipped)
//   PREINFUSION_WAIT   off   open   the wait time                RUNNING
//                                   (both: the target volume, reached before the main phase: finish(), FINISHED)
//   RUNNING            on    open   the target volume            finish(): FINISHED
//                                   its duration (last phase)    endOnDuration(): FINISHED
//   MANUAL             on    open   a push                       FINISHED          (a utility: as its phases say, one after the other)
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
  startedAt_(0),
  phaseStartedAt_(0),
  phaseStartWaterMl_(0.0f),
  lastVolumeAt_(0),
  phaseSecondsLeft_(0),
  preinfusionTenths_(0),
  manual_(false)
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

// Clears the no-water error (the user pushed the start button).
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
  outcome_.begin();
  onDemand_.newExtraction();
  lastVolumeAt_ = now;

  return true;
}

// AUTO extraction: pre-infusion (if its volume is not 0), then the main extraction up to the target volume.
void ExtractionController::start(uint32_t pressTime, const MenuValues &values, const ShotProfile *source) {
  // The profile with the settings of the user: a pre-infusion volume of 0 removes the pre-infusion and the wait, a wait of 0 removes the wait
  startProfile(pressTime, source ? makeMenuProfile(*source, values) : makeAutoProfile(values));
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
  if (profile.phaseCount == 0 || !beginExtraction_(pressTime, !profile.utility)) {   // (a utility: no cup to weigh)
    return;
  }

  manual_ = true;
  profile_ = profile;
  descaling_ = profile.unheated;
  enterProfilePhase(0, millis());
}

float ExtractionController::timedProgress(uint32_t now) const {
  if (state_ != EXTRACTION_MANUAL || (countedLimitMs() == 0 && !profile_.utility)) {
    return -1.0f;
  }
  if (profile_.utility) {
    if (const ProfileTarget *pumped = phase().find(PROFILE_TARGET_PUMPED)) {
      return constrain((cup_.source().waterMl() - phaseStartWaterMl_) / pumped->value, 0.0f, 1.0f);
    }
    return phaseLimitMs() == 0 ? 0.0f : timePartClosed(phaseMs(now), phaseLimitMs(), ARC_CLOSED_MS);   // (0: it waits for the start button)
  }
  return timePart(countedMs(now), countedLimitMs());
}

uint32_t ExtractionController::countedMs(uint32_t now) const {
  return min(phaseMs(now), phaseLimitMs()) + (countsProgramme() ? profile_.secondsBefore(phaseIndex_) * 1000UL : 0);
}

uint32_t ExtractionController::countedLimitMs() const {
  return countsProgramme() ? profile_.secondsBefore(profile_.phaseCount) * 1000UL : phaseLimitMs();
}

// The reason why the extraction ended, with the phase it was in: the first reason is kept
void ExtractionController::endedBy(EndReason reason) {
  outcome_.endedBy(reason, state_);
}

void ExtractionController::pressureFault() {
  if (isActive()) {
    endedBy(END_OVERPRESSURE);
    stop(EXTRACTION_ERROR_NO_WATER);   // the pump off, then the valve closed
  }
  pump_.lock();   // the cooldown, or nothing: off too
  state_ = EXTRACTION_ERROR_NO_WATER;
}

void ExtractionController::pumpFault(EndReason reason) {
  if (pump_.level() == 0) {
    return;
  }
  if (descaling_ && pauseProgramme(millis(), reason == END_BUTTONS ? PAUSE_NO_BUTTONS : PAUSE_NO_DIMMER)) {
    return;
  }
  if (isActive()) {
    endedBy(reason);
    stop(EXTRACTION_ERROR);
  } else {
    pump_.stopPump();   // the cooldown
  }
}

// Normal end of an AUTO extraction (target volume reached, or the user pushed), before its main phase too.
void ExtractionController::finish(uint32_t now) {
  if (state_ != EXTRACTION_PREINFUSION &&
      state_ != EXTRACTION_PREINFUSION_WAIT &&
      state_ != EXTRACTION_RUNNING) {
    return;
  }

  // The stop delay is learned from it, on every profile and under a flow limit too: it follows the settings in use (decided by the user
  // 2026-12-23). Each source wants a flow strong enough to learn from (STOP_LEARN_MIN_ML_PER_S; the scale has its own, on the weight).
  endAndCountDrops(now, true);
}

void ExtractionController::endAndCountDrops(uint32_t now, bool teaches) {
  // What the sensors count after the pump stops is measured (see settle()), for the main phase only
  const bool measureTail = (state_ == EXTRACTION_RUNNING);
  const float netAtStop = cup_.source().waterLiveMl();
  const float rateAtStop = cup_.source().waterRateMlPerSec();

  stop(EXTRACTION_FINISHED);
  outcome_.finishedNormally = measureTail && teaches;   // stopped before its main phase, the cup still fills uncounted: it corrects no loss

  if (measureTail) {
    cup_.source().beginSettle(now, netAtStop, rateAtStop, teaches);
  }
}

// The last phase is over by its duration. The result of a coffee gets its last drops and the fall of its pressure, as on its target (asked by the owner
// 2026-12-29), but it teaches nothing: an extraction that stops on the time probably had a problem (decided by the user 2026-12-24).
// "Manual", "Time" and a utility (EXTRACTION_MANUAL) have no drops to count.
void ExtractionController::endOnDuration(uint32_t now) {
  descaling_ = false;   // (its last phase ends here once it has its water, else it pauses: waterTooSlow())
  endedBy(END_TIMER);
  endAndCountDrops(now, false);
}

void ExtractionController::startFlush(uint32_t now, uint16_t seconds) {
  if (isActive() || state_ == EXTRACTION_ERROR_NO_WATER || seconds == 0) {
    return;
  }
  onDemand_.beginFlush(seconds, cup_.source().waterLiveMl());   // not a reset: the values of the last extraction are kept
  flushTenths_ = 0;
  lastVolumeAt_ = now;
  enterPhase(EXTRACTION_FLUSHING, now);
}

// Counted like a MANUAL extraction (the water that goes in, no loss removed), ended by its volume (see update())
void ExtractionController::startWarm(uint32_t pressTime, uint16_t ml) {
  float flushedMl = 0.0f, flushedPart = 0.0f;
  const bool fromFlush = isFlush();
  const uint32_t flushStartedAt = phaseStartedAt_;
  if (fromFlush) {
    // read before the counters restart (beginExtraction_)
    flushedMl = onDemand_.flushedMl(cup_.source().waterLiveMl());
    flushedPart = onDemandProgress(millis());
    state_ = EXTRACTION_IDLE;   // replaces the flush: the pump and the valve stay on (enterPhase() below)
  }
  if (!beginExtraction_(pressTime, false)) {
    return;
  }
  onDemand_.beginWarm(ml, flushedMl, flushedPart);
  outcome_.volumeMl = flushedMl;
  if (fromFlush) {
    startedAt_ = flushStartedAt;   // the time of the flush is part of the duration too
    outcome_.durationSeconds = (uint16_t)((uint32_t)(millis() - startedAt_) / 1000UL);
  }
  manual_ = true;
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
  blind_ = false;
  phaseSecondsLeft_ = 0;
  preinfusionTenths_ = 0;

  pump_.off();   // pump first, valve second

  if (!flushing) {
    cup_.source().end();

    // Final values
    outcome_.durationSeconds = (uint16_t)((uint32_t)(millis() - startedAt_) / 1000UL);
    outcome_.volumeMl = cupVolumeMl();
    outcome_.finalInMl = cup_.source().inMl();
    outcome_.finalOutMl = cup_.source().outMl();
  }
}

float ExtractionController::onDemandProgress(uint32_t now) {
  if (isFlush()) {
    return onDemand_.flushProgress(phaseMs(now));
  }
  if (isWarming()) {
    return onDemand_.warmProgress(warmedMl());   // what ends the warm up (see update())
  }
  return 0.0f;
}

uint32_t ExtractionController::phaseLimitMs() const {
  return phaseDurationSeconds(state_) * 1000UL;
}

// The duration of a phase (s): the profile's, or the time of the flush; none for the warm up
uint16_t ExtractionController::phaseDurationSeconds(ExtractionState phase) const {
  if (phase == EXTRACTION_FLUSHING) {
    return onDemand_.flushSeconds();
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

// One pass, in this order: the source of the volume, the pause, the pump regulation, the duration, the no-flow safety (waterMissing()), the end of
// the phase (phaseOver(), puckTimedOut(), waterTooSlow(), nextPhaseOrEnd()), the countdowns for the screen, the warm up and the target volume
// (targetVolumeReached()), the volume, the maximum duration (tooLong()). A step that ends the extraction returns true: the pass is over.
void ExtractionController::update(uint32_t now, uint16_t targetVolumeMl) {
  // The source of the volume follows the scale (the flow sensor was read by the machine at the start of the pass). Then, while
  // something runs, the fall back to the flow sensors if the scale is lost (CupCounter::update())
  cup_.update(now, isActive());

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
  blockedWay_.tick(now, flow_.getVolumeInPulsed(), flow_.getVolumeOut());
  if (wandClosed()) {   // the pump would climb to the OPV, near the overpressure lock
    pauseProgramme(now, PAUSE_WAND_CLOSED);
    return;
  }

  if (pumpRegulated() && pump_.stepDue(now)) {
    if (PhaseSetpoint::followsWater(phase())) {
      setpoint_.follow(phase(), rampWater());
    }
    pump_.step(pumpCommand(now), pumpMeasures(), now);   // the level that holds the flow or the pressure of the phase
  }
  limitBlindPump();

  uint8_t flags = flagsOf(state_);
  const uint32_t elapsedSeconds = (uint32_t)(now - startedAt_) / 1000UL;

  if (!(flags & PHASE_FLUSH)) {
    // A flush is not an extraction: its duration is not counted
    outcome_.durationSeconds = (uint16_t)min(elapsedSeconds, (uint32_t)UINT16_MAX);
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
  if (waterTooSlow(now, phaseEnded) || nextPhaseOrEnd(now, flags, phaseEnded)) {
    return;
  }

  updateCountdowns(now, flags);

  const bool volumeDue = (uint32_t)(now - lastVolumeAt_) >= VOLUME_PERIOD_MS;
  if (flags & PHASE_FLUSH) {   // its own water: the volume of the extraction is final
    if (volumeDue) {
      lastVolumeAt_ = now;
      flushTenths_ = (uint16_t)(onDemand_.flushedMl(cup_.source().waterLiveMl()) * 10.0f + 0.5f);
    }
    return;
  }

  ProfileTarget *volumetric = 0;
  if (targetVolumeReached(now, targetVolumeMl, volumetric)) {
    return;
  }

  if (volumeDue) {
    lastVolumeAt_ = now;
    outcome_.volumeMl = cupVolumeMl();
    predictWaterEnd(now, volumetric);
  }

  tooLong(elapsedSeconds);   // the last step: nothing follows
}

// The pause for lack of water, or by the hand: nothing runs and nothing counts until resume(), so the pass is over (true). A pause nobody ends stops
// the extraction after NO_WATER_PAUSE_MAX_MS, but where the programme of a utility waits for the owner, and never "Descale".
bool ExtractionController::pauseExpired(uint32_t now) {
  if (!paused_) {
    return false;
  }
  if (!descaling_ && !waitsForOwner() && (uint32_t)(now - pausedAt_) >= NO_WATER_PAUSE_MAX_MS) {
    if (pauseReason_ != PAUSE_NO_WATER) {
      endedBy(END_USER);
      stop(EXTRACTION_FINISHED);
      return true;
    }
    endedBy(END_NO_WATER);              // nobody came back: the extraction ends, the standby can come
    stop(EXTRACTION_ERROR_NO_WATER);    // the valve closes (the pump is already off)
  }
  return true;
}

// ----- No-flow safety: the pump runs but the water does not enter the boiler (NoFlowWatch.h says so, this decides) -----
// True when the extraction was paused or stopped for lack of water.
bool ExtractionController::waterMissing(uint32_t now) {
  if (!(flagsOf(state_) & PHASE_FLOW_CHECK)) {
    return false;
  }

  // A regulated pump held at 0 by its own regulation is not "no water". Only the regulated phases: a pump off by the profile has no
  // flow check, and MANUAL, the warm up and the levels of a profile never give 0 while they run. Nor is a blind basket that holds:
  // hardly any water has to flow for that. But not in a phase that ends on its water: no basket belongs there, and without a pressure to trust a tank
  // that empties looks like one (BlockedWay.h).
  const bool basketKeepsIt = basketHolds() && !phase().find(PROFILE_TARGET_PUMPED);
  const bool pumpHeld = pumpRegulated() && (pump_.level() == 0 || basketKeepsIt);
  if (!noFlow_.missing(flow_.getVolumeInPulsed(), now, pumpHeld)) {
    return false;
  }

  if (state_ == EXTRACTION_PREINFUSION || state_ == EXTRACTION_RUNNING || wandPhase() || descaling_) {
    pause(now);   // AUTO / profile: waits for the start button (not MANUAL, the flush, the warm up: they stop), and "Descale", whose acid is in the boiler
    return true;
  }
  endedBy(END_NO_WATER);
  stop(EXTRACTION_ERROR_NO_WATER);
  return true;
}

// ----- End of the phase: its duration has elapsed (profile), or its pumped volume is reached (the pre-infusion) -----
// Only reads: true when the phase is over by its duration or by one of its targets (not the volume target, see targetVolumeReached()).
// In a programme that is blind the pump is slower: the phase gets more time for its water or its pressure, but not once the basket holds.
bool ExtractionController::phaseOver(uint32_t now, uint8_t flags) const {
  const uint32_t limitMs = basketHolds() ? phaseLimitMs() : phaseLongestMs();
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

// "Auto" pre-infusion: the puck resists (the pressure has risen, or without it the flow has dropped, see PuckResistance.h). At its timeout without that, the
// extraction is NOT lost (asked by the user 2026-12-06): a puck that does not resist enough, a coarse grind or no
// OPV pressure. It goes on at once with the extraction (the wait is skipped: nothing was soaked), up to the target volume.
// puck_.tick() is called on EVERY pass of an "Auto" phase, even when the phase is already over. `phaseEnded` is the answer of phaseOver():
// it becomes true when the puck resists, false when the next phase was entered here (`flags` are read again then). True when the extraction
// ended (no phase after the pre-infusion).
bool ExtractionController::puckTimedOut(uint32_t now, uint8_t &flags, bool &phaseEnded) {
  if ((flags & PHASE_FLUSH) || isWarming() || !profile_.phases[phaseIndex_].find(PROFILE_TARGET_RESISTANCE)) {
    return false;
  }
  if (puck_.tick(now, cup_.source().waterRateMlPerSec(), pressureBar_, pressureValid_)) {
    phaseEnded = true;
  } else if (phaseEnded && phaseLimitMs() > 0 && phaseMs(now) >= phaseLimitMs()) {   // (not another target of a JSON, a normal end)
    outcome_.degraded = true;   // the puck did not resist: its loss is not a normal one, no CAL
    uint8_t next = (uint8_t)(phaseIndex_ + 1);
    while (next < profile_.phaseCount && profile_.phases[next].kind == PROFILE_KIND_PREINFUSION && !profile_.phases[next].pumpRuns()) {
      next++;   // the wait (pump off) is not done
    }
    if (next < profile_.phaseCount) {
      phaseEnded = false;
      enterProfilePhase(next, now);
      flags = flagsOf(state_);
    } else {   // (no phase after it in the profile: the end of the extraction, as for the last phase)
      endOnDuration(now);
      return true;
    }
  }
  return false;
}

// A phase of a utility that reaches its duration before its water (a tap of the wand half closed, a tired pump): the programme does not go on without it, it
// pauses. The start button gives a whole duration to what is left; the time already used is taken off the duration of the programme (tooLong()).
bool ExtractionController::waterTooSlow(uint32_t now, bool phaseEnded) {
  if (!phaseEnded || state_ != EXTRACTION_MANUAL || !profile_.utility) {
    return false;
  }
  const ProfileTarget *pumped = phase().find(PROFILE_TARGET_PUMPED);
  if (!pumped || targetReached(*pumped, cup_.source().waterMl() - phaseStartWaterMl_)) {
    return false;
  }
  startedAt_ += (uint32_t)(now - phaseStartedAt_);
  phaseStartedAt_ = now;
  return pauseProgramme(now, PAUSE_LOW_FLOW);
}

// The phase is over: the next phase of the profile, or the end of the extraction (true) for the last phase and for the flush.
bool ExtractionController::nextPhaseOrEnd(uint32_t now, uint8_t &flags, bool phaseEnded) {
  if (!phaseEnded) {
    return false;
  }
  // The blind basket was forgotten: the water of this phase went straight to the tray, so would the next ones. A phase cut by a pause may have had no
  // time to build its pressure again: the next one tells. With the valve closed nothing goes to the basket, and a phase that ends on its water rinses the
  // grouphead: no basket there
  if (!(flags & PHASE_FLUSH) && profile_.utility && phase().valve && phase().pumpRuns() && !phase().find(PROFILE_TARGET_PUMPED) && !phaseCut_ && !basketHolds()) {
    endedBy(END_NO_BASKET);
    stop(EXTRACTION_ERROR);
    return true;
  }
  if (!(flags & PHASE_FLUSH) && (uint8_t)(phaseIndex_ + 1) < profile_.phaseCount) {
    enterProfilePhase(phaseIndex_ + 1, now);   // the next phase of the profile
    flags = flagsOf(state_);
    return false;
  }
  // The last phase ended by its duration, or the flush is over
  if (flags & PHASE_FLUSH) {
    stop(EXTRACTION_FINISHED);
  } else {
    endOnDuration(now);
  }
  return true;
}

// ----- Countdowns shown on the screen (rounded up: 5, 4, 3...) -----
// PREINFUSION: tenths of ml left to send. Phases with a countdown: seconds left.
void ExtractionController::updateCountdowns(uint32_t now, uint8_t flags) {
  phaseSecondsLeft_ = 0;
  preinfusionTenths_ = 0;
  if (state_ == EXTRACTION_PREINFUSION) {
    preinfusionTenths_ = preinfusionTenthsShown(phase(), cup_.source().waterMl() - phaseStartWaterMl_);   // "Auto": the water sent, counting up
  } else if (state_ == EXTRACTION_MANUAL && phase().find(PROFILE_TARGET_PUMPED)) {   // a utility: as the pre-infusion, the time passes
    preinfusionTenths_ = preinfusionTenthsShown(phase(), cup_.source().waterMl() - phaseStartWaterMl_);
    phaseSecondsLeft_ = (uint16_t)(phaseMs(now) / 1000UL);
  } else if (flags & PHASE_COUNTDOWN) {
    phaseSecondsLeft_ = secondsLeftRoundedUp(countedLimitMs(), countedMs(now));
  }
}

// The end on a volume: the warm up on its volume, an AUTO extraction on its target volume (true when it ended). `volumetric` is the
// volume target of the phase in progress (0 without), for the prediction of the end of the water.
// The warm up ends a little before its volume as an extraction does (the water of the stop fills the rest).
// The target is checked on EVERY pass, with the volume counted so far (the pulses not yet converted included), and the pump
// stops a little BEFORE it: the water that still comes after the stop fills the rest (see StopDelay.h).
// The volume target of the profile is the one of the settings, given on every pass. Any phase of a profile may have it (its value is
// always the volume of the menu); a phase of the pre-infusion without one is watched with the one of the main phase that follows
// (ShotProfile::volumeTarget()): a puck that lets everything through fills the cup before the main phase. finish() then learns nothing.
bool ExtractionController::targetVolumeReached(uint32_t now, uint16_t targetVolumeMl, ProfileTarget *&volumetric) {
  if (isWarming() && onDemand_.warmDone(warmedMl())) {
    stop(EXTRACTION_FINISHED);
    return true;
  }

  volumetric = manual_ ? 0 : profile_.volumeTarget(phaseIndex_);
  if (volumetric) {
    volumetric->value = (float)targetVolumeMl;
    if (targetReached(*volumetric, cup_.source().cupLiveMl(manual_) + cup_.source().anticipationMl())) {
      endedBy(END_TARGET);
      finish(now);
      return true;
    }
  }
  return false;
}

// ----- Maximum extraction duration guard: of a utility, its own duration (the longest it may last when it is blind) -----
// Each phase of "Descale" ends or pauses on its own duration: only a loop that hung could come here. It pauses, for a whole duration more.
bool ExtractionController::tooLong(uint32_t elapsedSeconds) {
  const bool programme = state_ == EXTRACTION_MANUAL && profile_.utility;
  const uint32_t programmeSeconds = (profile_.secondsBefore(profile_.phaseCount) + UTILITY_TIME_MARGIN_S) * (blind_ ? UTILITY_BLIND_STRETCH : 1UL);
  if (elapsedSeconds > (programme ? programmeSeconds : (uint32_t)DURATION_MAX)) {
    if (descaling_) {
      startedAt_ = millis();
      return pauseProgramme(startedAt_);
    }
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
    waterEnd_.step(onDemand_.warmLeftMl(warmedMl()), cup_.source().cupRateMlPerSec(), -1.0f, WARM_END_S);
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

// The volume in the cup, not rounded (see FlowVolume::cupMl); outcome_.netMl keeps In - Out for the calibration
float ExtractionController::cupVolumeMl() {
  outcome_.netMl = cup_.source().waterMl() + onDemand_.carriedMl();
  if (onDemand_.carriedMl() > 0.0f) {
    return max(outcome_.netMl, 0.0f);   // a warm up after a flush: all the water, no loss
  }
  return cup_.source().cupMl(manual_);
}

// Called on every pass. After the pump stopped at the end of the main phase, STOP_SETTLE_MS later (SCALE_SETTLE_MS weighed) the water that came after
// it is known (StopDelay learns from it if that end may teach): the volume of the extraction is brought up to date (it was taken when the pump stopped,
// before this water).
void ExtractionController::settle(uint32_t now) {
  if (!cup_.source().settlePending()) {
    return;
  }
  // The pump started again (flush, warm up) or a new extraction began: the water that comes is not the one of the stop any more
  if (state_ != EXTRACTION_FINISHED) {
    cup_.source().cancelSettle();
    outcome_.settleCut = true;   // the volume of that extraction stays the one at the stop of the pump: it teaches nothing (calibratable())
    return;
  }
  if (!cup_.source().settle(now)) {
    return;
  }

  outcome_.volumeMl = cupVolumeMl();   // with the water that came after the stop (also brings outcome_.netMl up to date)
  outcome_.finalInMl = cup_.source().inMl();
  outcome_.finalOutMl = cup_.source().outMl();
}

// Enter a phase: the profile gives the state of the pump and of the valve (PumpController keeps the order of the relays).
void ExtractionController::enterPhase(ExtractionState phase, uint32_t now) {
  state_ = phase;
  phaseStartedAt_ = now;
  waterEnd_.reset();
  pressureTurns_ = 0;
  phaseCut_ = false;
  phaseStartWaterMl_ = cup_.source().waterMl();   // the "pumped" target of this phase counts from here
  pump_.newPhase();                          // a CONSTANT_FLOW pump measures its flow in each phase (see beginRegulation() for a pause)

  const uint8_t flags = flagsOf(phase);
  const bool valveOpen = (flags & PHASE_VALVE) != 0;

  // The no-flow safety watches the pump phases: its reference restarts each time the pump starts
  if (flags & PHASE_FLOW_CHECK) {
    noFlow_.restart(flow_.getVolumeInPulsed(), now);
  }

  if (flags & PHASE_PUMP) {
    startPhasePump(phase, now, valveOpen, false);
  } else {
    pump_.run(valveOpen, 0);   // PREINFUSION_WAIT keeps it open: the pressure is held in the puck
    if (phase == EXTRACTION_MANUAL && phaseLimitMs() == 0) {
      // A phase of a utility that waits for the start button (does nothing for another profile). What for: the next phase tells, its water goes out by the
      // steam wand or, the valve open, by the grouphead
      const uint8_t next = (uint8_t)(phaseIndex_ + 1);
      pauseProgramme(now, next < profile_.phaseCount && profile_.phases[next].valve ? PAUSE_CLOSE_WAND : PAUSE_FILL_TANK);
    }
  }

  if (phase == EXTRACTION_PREINFUSION) {
    puck_.begin(now);   // (used only by a phase that ends when the puck resists)
  }
  updateCountdowns(now, flags);   // the screen shows at once the volume of the pre-infusion, the seconds of a phase with a countdown
}

// The pump of a phase starts (the valve opened first): its level from the regulation, the profile, or full for the flush and the warm up
void ExtractionController::startPhasePump(ExtractionState phase, uint32_t now, bool valveOpen, bool resumed) {
  blockedWay_.restart(now, flow_.getVolumeInPulsed(), flow_.getVolumeOut());
  if (wandClosed()) {   // still, or the pressure of before: paused (again) without the pump
    pauseProgramme(now, PAUSE_WAND_CLOSED);
    return;
  }
  if (pumpRegulated()) {
    beginRegulation(now, valveOpen, resumed);   // the level of the pump comes from the regulation from now on
  } else if (phase == EXTRACTION_FLUSHING || phase == EXTRACTION_WARMING) {
    pump_.run(valveOpen, PUMP_LEVEL_FULL);
  } else {
    pump_.run(valveOpen, profile_.phases[phaseIndex_].pump.level);
  }
  limitBlindPump();
}

// On every pass, as the transducer may be lost in the middle of a phase. Once it is back, a pump that regulates a pressure holds it again, another one
// keeps this level to the end of its phase.
void ExtractionController::limitBlindPump() {
  if (pressureValid_ || state_ != EXTRACTION_MANUAL || !profile_.utility || !phase().pumpRuns()) {
    return;
  }
  blind_ = true;
  if (pump_.level() > UTILITY_BLIND_LEVEL) {
    pump_.run(phase().valve, UTILITY_BLIND_LEVEL);
  }
}

// No water while the pump of an AUTO / profile extraction runs (asked by the user 2026-12-06: the coffee is not lost): the pump stops,
// the valve stays as it is, nothing else changes. The drop blinks (hasNoWaterError()) until resume() (the start button).
void ExtractionController::pause(uint32_t now) {
  paused_ = true;
  pauseReason_ = PAUSE_NO_WATER;
  pausedAt_ = now;
  waterEnd_.reset();   // judged afresh after it
  outcome_.degraded = true;   // its loss is not a normal one: no CAL
  pump_.stopPump();
}

// The programme of a utility paused, by the start button or by itself (the header says how)
bool ExtractionController::pauseProgramme(uint32_t now, PauseReason reason) {
  if (state_ != EXTRACTION_MANUAL || !profile_.utility) {
    return false;
  }
  if (paused_) {
    if (pauseReason_ == PAUSE_BY_HAND) {
      pauseReason_ = reason;   // a fault came meanwhile: said until the resume
    }
    return false;
  }
  paused_ = phaseCut_ = true;
  pauseReason_ = reason;
  pausedAt_ = now;
  waterEnd_.reset();
  pump_.run(false, 0);   // the pump first, then the valve: as at the end of a phase that pushes
  return true;
}

// The extraction goes on where it stopped, in the same phase: its time, the duration and the maximum duration do not count the pause,
// the water already sent counts. The no-flow safety watches again from now. A phase that waited for this push gives its place to the next one. Returns the length of the pause (0: not paused,
// or too soon in that wait).
uint32_t ExtractionController::resume(uint32_t now) {
  if (!paused_ || (descaling_ && waitsForOwner() && (uint32_t)(now - pausedAt_) < FILL_TANK_PUSH_IGNORED_MS)) {
    return 0;
  }
  paused_ = false;
  const uint32_t pausedMs = (uint32_t)(now - pausedAt_);
  startedAt_ += pausedMs;
  phaseStartedAt_ += pausedMs;
  lastVolumeAt_ = now;
  noFlow_.restart(flow_.getVolumeInPulsed(), now);
  if (state_ == EXTRACTION_PREINFUSION) {
    puck_.begin(now);   // "Auto": the pump starts again, the puck is judged afresh
  }
  if (waitsForOwner()) {
    enterProfilePhase(phaseIndex_ + 1, now);   // (never the last one: ProfileReader::checkUtility())
    return pausedMs;
  }
  startPhasePump(state_, now, (flagsOf(state_) & PHASE_VALVE) != 0, true);   // (level 0 in the WAIT of a utility: it stays off)
  return pausedMs;
}

// ------------------------------------------------------------
// The regulated pumps of the profiles (FLOW, PRESSURE, CONSTANT_FLOW): what the phase asks for, pump/PumpController.h does it

bool ExtractionController::pumpRegulated() const {
  if (!isActive() || isFlush() || isWarming()) {
    return false;
  }
  return PhaseSetpoint::regulated(phase());
}

float ExtractionController::pumpSetpoint(uint32_t now) const {
  return pumpRegulated() ? setpoint_.at(phase(), phaseMs(now), pump_.constantFlow()) : 0.0f;
}

float ExtractionController::pressureSetpoint(uint32_t now) const {
  return pumpRegulated() && PhaseSetpoint::holdsPressure(phase()) ? pumpSetpoint(now) : 0.0f;
}

bool ExtractionController::pressureAdjustable() const {
  return pumpRegulated() && !paused_ && pressureValid_ && phase().adjustable && PhaseSetpoint::holdsPressure(phase());
}

void ExtractionController::turnPressure(int16_t steps, uint32_t now) {
  if (steps == 0 || !pressureAdjustable()) {
    return;
  }

  // A turn never moves the pressure the other way: a profile may hold one that is outside the limits of the user
  float &target = profile_.phases[phaseIndex_].pump.pressureBar;
  const float asked = target + steps * PRESSURE_TURN_STEP_BAR;
  const float wanted = steps > 0 ? max(target, min(asked, (float)PRESSURE_TARGET_MAX_BAR)) : min(target, max(asked, (float)PRESSURE_TARGET_MIN_BAR));
  if (wanted != target) {
    setpoint_.turn(phase(), phaseMs(now));   // from where the setpoint is, before the change
    target = wanted;
  }

  pressureTurns_ = pressureTurns_ == UINT8_MAX ? 1 : pressureTurns_ + 1;   // (0 says that there was none)
}

// The transition of a new phase takes its start (PhaseSetpoint.h): the measure, or the last setpoint the pump had. After a pause it
// keeps the one it has.
void ExtractionController::beginRegulation(uint32_t now, bool valveOpen, bool resumed) {
  if (!resumed) {
    const bool pressureMode = PhaseSetpoint::holdsPressure(phase());
    const float measured = pressureMode ? (pressureValid_ ? pressureBar_ : 0.0f) : cup_.source().waterRateMlPerSec();
    const float last = pressureMode ? pump_.lastPressureSetpoint() : pump_.lastFlowSetpoint();
    setpoint_.begin(phase(), measured, last, PhaseSetpoint::followsWater(phase()) ? rampWater() : 0.0f);
  }
  pump_.beginRegulation(valveOpen, pumpCommand(now), pumpMeasures(), now);
}

// The cup is the one of the volume target and of the screen, from the same source (the scale, else the flow sensors): never negative, and 0
// until the pressure has held 1 bar. Not the live value of the end condition: the count made before 1 bar is taken back at 1 bar, and a
// ramp that never goes back would keep it. The water pumped is the one of the "pumped" target (phaseOver()).
float ExtractionController::rampWater() {
  if (phase().rampOver == PROFILE_RAMP_CUP) {
    return cup_.source().cupMl(manual_);
  }
  return cup_.source().waterMl() - phaseStartWaterMl_;
}

PumpCommand ExtractionController::pumpCommand(uint32_t now) const {
  return setpoint_.command(phase(), phaseMs(now), pump_.constantFlow());
}

PumpMeasures ExtractionController::pumpMeasures() {
  PumpMeasures measures;
  measures.pressureBar = pressureBar_;
  measures.pressureRate = pressureRate_;
  measures.pressureValid = pressureValid_;
  measures.inMl = flow_.getVolumeIn();
  measures.netMl = cup_.sensorWaterMl();   // the flow sensors, also in a weighed extraction
  measures.netMlPerS = cup_.source().waterRateMlPerSec();   // (the flow sensors too, whatever the source)
  measures.volumeAt = flow_.volumeAt();
  return measures;
}
