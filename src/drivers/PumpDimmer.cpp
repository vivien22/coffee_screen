// PumpDimmer.cpp: see PumpDimmer.h

#include "PumpDimmer.h"
#include <Arduino.h>
#include "../Config.h"
#include "../platform/DimmerBus.h"

static const uint8_t REG_COMMAND = 0x01;
static const uint8_t REG_LEVEL = 0x10;
static const uint8_t REG_FREQUENCY = 0x20;
static const uint8_t COMMAND_RESET = 0x01;

static const uint8_t READ_STEPS = 4;   // a register read: address, byte, address, byte

// A time that has come (works across the wrap of millis())
static bool reached(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

static bool goodFrequency(uint8_t hz) { return hz >= 45 && hz <= 65; }

void PumpDimmer::begin() {
  dimmerBusBegin();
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
    frequency_ = value;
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
    if (!dimmerBusWrite(data, sizeof data)) {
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
    if (!dimmerBusWrite(&reg, 1)) {
      fail(now);
      return;
    }
  } else {
    const int value = dimmerBusRead();
    if (value < 0) {
      fail(now);
      return;
    }
    if (readStep == READ_STEPS - 1) {
      succeed((uint8_t)value, now);   // the second byte is the one of this register
      return;
    }
  }
  step_++;
  nextAt_ = now + DIMMER_STEP_MS;
}

void PumpDimmer::update(uint32_t now) {
  // A new level does not wait for the read back of the old one
  if (operation_ == OP_SET && step_ > 0 && sentLevel_ != target_) {
    start(OP_SET);
    nextAt_ = now;
  }
  if (!reached(now, nextAt_)) {
    return;
  }

  if (resetPending_) {
    resetPending_ = false;
    const uint8_t data[] = {REG_COMMAND, COMMAND_RESET};
    if (dimmerBusWrite(data, sizeof data)) {
      resets_++;
      applied_ = -1;                            // it restarts at 0 %
      nextAt_ = now + DIMMER_RESET_WAIT_MS;
      answerAt_ = now + DIMMER_RESET_WAIT_MS;   // not a silence while it restarts
    } else {
      nextAt_ = now + DIMMER_RETRY_MS;
    }
    return;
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
      return;
    }
  }
  step(now);
}

void PumpDimmer::printStatus(uint32_t now) const {
  Serial.print("DIMMER I2C ready ");
  Serial.print((int)ready(now));
  Serial.print(silent_ ? " SILENT" : "");
  Serial.print(" | ");
  Serial.print((int)frequency_);
  Serial.print(" Hz");
  if (frequencyGood_) {
    Serial.print(" ");
    Serial.print((unsigned long)(now - frequencyAt_));
    Serial.print(" ms ago");
  } else {
    Serial.print(" (no good one)");
  }
  Serial.print(" | level ");
  Serial.print((int)applied_);
  Serial.print(" % asked ");
  Serial.print((int)target_);
  Serial.print(" % | last answer ");
  Serial.print(reached(now, answerAt_) ? (unsigned long)(now - answerAt_) : 0UL);
  Serial.print(" ms ago | operations ");
  Serial.print((unsigned long)operations_);
  Serial.print(" lost ");
  Serial.print((unsigned long)lost_);
  Serial.print(" | bus recoveries ");
  Serial.print((int)dimmerBusRecoveries());
  Serial.print(" | resets ");
  Serial.print((int)resets_);
  Serial.print(" | silences ");
  Serial.print((int)silences_);
  Serial.println("");
}
