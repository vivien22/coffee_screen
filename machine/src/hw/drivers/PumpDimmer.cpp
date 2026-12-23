// PumpDimmer.cpp: see PumpDimmer.h

#include "PumpDimmer.h"
#include <stdio.h>
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../platform/I2cBus.h"

static const uint8_t REG_COMMAND = 0x01;
static const uint8_t REG_LEVEL = 0x10;
static const uint8_t REG_FREQUENCY = 0x20;
static const uint8_t COMMAND_RESET = 0x01;

static const uint8_t READ_STEPS = 4;   // a register read: address, byte, address, byte

// A time that has come (works across the wrap of millis())
static bool reached(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

static bool goodFrequency(uint8_t hz) { return hz >= 45 && hz <= 65; }

void PumpDimmer::begin() {
  i2cBusBegin();
  const uint32_t now = millis();
  nextAt_ = now;
  checkAt_ = now;
  answerAt_ = now;
}

bool PumpDimmer::ready(uint32_t now) const {
  return !silent_ && frequencyGood_ && goodFrequency(frequency_) && (uint32_t)(now - frequencyAt_) < DIMMER_OFFLINE_MS;
}

void PumpDimmer::start(Operation operation) {
  operation_ = operation;
  step_ = 0;
  operations_++;
}

void PumpDimmer::fail(uint32_t now) {
  operation_ = OP_NONE;
  lost_++;
  if (missed_ < 255) {
    missed_++;
  }
  // Frames must have been lost, not only time spent: a pass of the loop that comes late is not a silence
  if (!silent_ && missed_ >= DIMMER_SILENT_MISSED && reached(now, answerAt_ + DIMMER_SILENT_MS)) {
    silent_ = true;
    silences_++;
    frequencyGood_ = false;
  }
  if (silent_) {
    applied_ = -1;   // it will be set again when the module is back
  }
  nextAt_ = now + (silent_ ? DIMMER_SILENT_RETRY_MS : DIMMER_RETRY_MS);
}

// The operation gave a value
void PumpDimmer::succeed(uint8_t value, uint32_t now) {
  const Operation operation = operation_;
  const bool sensible = operation == OP_FREQUENCY ? (value == 0 || goodFrequency(value)) : value <= 100;
  if (!sensible) {
    fail(now);
    return;
  }
  operation_ = OP_NONE;
  answerAt_ = now;
  missed_ = 0;
  silent_ = false;

  if (operation == OP_FREQUENCY) {
    // One 0 right after a good reading proves nothing, and a reset stops the pump for DIMMER_RESET_WAIT_MS: the next reading decides.
    // Before any good one (a module that started before the mains) or after a silence, the first 0 is enough.
    const bool firstZero = value == 0 && frequencyGood_ && frequency_ != 0;
    frequency_ = value;
    if (firstZero) {
      return;
    }
    if (value != 0) {
      frequencyGood_ = true;
      frequencyAt_ = now;
    } else if (!resetDone_ || (uint32_t)(now - resetAt_) >= DIMMER_RESET_EVERY_MS) {
      resetDone_ = true;
      resetAt_ = now;
      nextAt_ = now + DIMMER_STEP_MS;
      resetPending_ = true;   // sent on a next pass: one transaction per pass
    }
    return;
  }

  const int16_t expected = operation == OP_SET ? (int16_t)sentLevel_ : applied_;
  const bool matches = expected >= 0 && abs((int)value - (int)expected) <= DIMMER_LEVEL_TOLERANCE;
  if (operation == OP_SET && matches) {
    applied_ = sentLevel_;
  } else if (!matches) {
    applied_ = -1;   // the module does not have the level (it restarted, or it is not ready): it is set again
    nextAt_ = now + DIMMER_RETRY_MS;
  }
}

// The next transaction of the operation
void PumpDimmer::step(uint32_t now) {
  if (operation_ == OP_SET && step_ == 0) {
    sentLevel_ = target_;
    applied_ = -1;   // not known until it is read back
    const uint8_t data[] = {REG_LEVEL, sentLevel_};
    if (!i2cBusWrite(I2C_ADDRESS_DIMMER, data, sizeof data)) {
      fail(now);
      return;
    }
    step_ = 1;
    nextAt_ = now + DIMMER_SET_WAIT_MS;
    return;
  }

  // The read: steps 0 to 3, after the write for OP_SET
  const uint8_t readStep = operation_ == OP_SET ? step_ - 1 : step_;
  const uint8_t reg = operation_ == OP_FREQUENCY ? REG_FREQUENCY : REG_LEVEL;
  if (readStep % 2 == 0) {
    if (!i2cBusWrite(I2C_ADDRESS_DIMMER, &reg, 1)) {
      fail(now);
      return;
    }
  } else {
    uint8_t value;
    if (!i2cBusRead(I2C_ADDRESS_DIMMER, &value, 1)) {
      fail(now);
      return;
    }
    if (readStep == READ_STEPS - 1) {
      succeed(value, now);   // the second byte is the one of this register
      return;
    }
  }
  step_++;
  nextAt_ = now + DIMMER_STEP_MS;
}

bool PumpDimmer::update(uint32_t now) {
  // A new level does not wait for the read back of the old one
  if (operation_ == OP_SET && step_ > 0 && sentLevel_ != target_) {
    start(OP_SET);
    nextAt_ = now;
  }
  if (!reached(now, nextAt_)) {
    return false;
  }

  if (resetPending_) {
    resetPending_ = false;
    const uint8_t data[] = {REG_COMMAND, COMMAND_RESET};
    if (i2cBusWrite(I2C_ADDRESS_DIMMER, data, sizeof data)) {
      resets_++;
      applied_ = -1;                            // it restarts at 0 %
      nextAt_ = now + DIMMER_RESET_WAIT_MS;
      answerAt_ = now + DIMMER_RESET_WAIT_MS;   // not a silence while it restarts
    } else {
      nextAt_ = now + DIMMER_RETRY_MS;
    }
    return true;
  }

  if (operation_ == OP_NONE) {
    if (applied_ != (int16_t)target_ && !(applied_ < 0 && setTurnTaken_ && reached(now, checkAt_))) {
      setTurnTaken_ = true;
      start(OP_SET);   // the level first: the pump waits for it
    } else if (reached(now, checkAt_)) {
      setTurnTaken_ = false;
      checkAt_ = now + DIMMER_CHECK_MS;
      // the level is compared with the one confirmed: nothing to compare when there is none
      start(checkLevel_ && applied_ >= 0 ? OP_LEVEL : OP_FREQUENCY);
      checkLevel_ = !checkLevel_;
    } else {
      return false;
    }
  }
  step(now);
  return true;
}

void PumpDimmer::takeStatus(uint32_t now, char *line, uint16_t size) const {
  char frequency[24];
  if (frequencyGood_) {
    snprintf(frequency, sizeof(frequency), " %lu ms ago", (unsigned long)(now - frequencyAt_));
  } else {
    snprintf(frequency, sizeof(frequency), " (no good one)");
  }
  snprintf(line, size,
           "DIMMER I2C ready %d%s | %d Hz%s | level %d %% asked %d %% | last answer %lu ms ago | operations %lu lost %lu"
           " | bus recoveries %d | resets %d | silences %d",
           (int)ready(now), silent_ ? " SILENT" : "", (int)frequency_, frequency, (int)applied_, (int)target_,
           reached(now, answerAt_) ? (unsigned long)(now - answerAt_) : 0UL, (unsigned long)operations_, (unsigned long)lost_,
           (int)i2cBusRecoveries(), (int)resets_, (int)silences_);
}
