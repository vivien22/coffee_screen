// PumpDimmer.cpp: see PumpDimmer.h

#include "PumpDimmer.h"
#include <Arduino.h>
#include "../Config.h"

static const uint8_t FRAME_START = 0x02;
static const uint8_t ANSWER_OK = 0x00;

// A time that has come (works across the wrap of millis())
static bool reached(uint32_t now, uint32_t at) { return (int32_t)(now - at) >= 0; }

void PumpDimmer::begin() {
  Serial1.begin(DIMMER_BAUD);
}

bool PumpDimmer::ready(uint32_t now) const {
  return frequencyGood_ && frequency_ >= 45 && frequency_ <= 65 && (uint32_t)(now - frequencyAt_) < DIMMER_OFFLINE_MS;
}

void PumpDimmer::send(Exchange exchange, const uint8_t *frame, uint8_t length, uint8_t answerLength, uint32_t now) {
  while (Serial1.available()) {
    Serial1.read();   // what is left of an answer that came late
  }
  Serial1.write(frame, length);
  if (answerLength > 0) {
    exchanges_++;
  }
  exchange_ = exchange;
  answerLength_ = answerLength;
  received_ = 0;
  sentAt_ = now;
}

// The answer is complete, or its time is over
void PumpDimmer::finish(uint32_t now) {
  const bool ok = received_ == answerLength_ && answer_[0] == ANSWER_OK;
  switch (exchange_) {
    case EXCHANGE_SET:
      if (ok) {
        applied_ = sentLevel_;
      }
      break;
    case EXCHANGE_FREQUENCY:
      if (ok) {
        frequency_ = answer_[1];
        if (frequency_ >= 45 && frequency_ <= 65) {
          frequencyGood_ = true;
          frequencyAt_ = now;
        } else if (frequency_ == 0 && (!resetDone_ || (uint32_t)(now - resetAt_) >= DIMMER_RESET_EVERY_MS)) {
          // It answers but has not measured the mains (it started before the mains): it is reset and measures again
          static const uint8_t RESET[] = {FRAME_START, 0x58};
          send(EXCHANGE_RESET, RESET, sizeof RESET, 0, now);
          resetDone_ = true;
          resetAt_ = now;
          resets_++;
          applied_ = -1;   // it restarts at 0 %
          quietUntil_ = now + DIMMER_RESET_WAIT_MS;
          exchange_ = EXCHANGE_NONE;
          return;
        }
      }
      break;
    case EXCHANGE_LEVEL:
      if (ok && (int16_t)answer_[1] != applied_) {
        applied_ = -1;   // the module does not have the level it confirmed (it restarted): it is sent again
      }
      break;
    default:
      break;
  }
  exchange_ = EXCHANGE_NONE;
  if (!ok) {
    lost_++;
    quietUntil_ = now + DIMMER_RETRY_MS;
  }
}

void PumpDimmer::printStatus(uint32_t now) const {
  Serial.print("DIMMER ready ");
  Serial.print((int)ready(now));
  Serial.print(" | ");
  Serial.print((int)frequency_);
  Serial.print(" Hz");
  if (frequencyGood_) {
    Serial.print(" ");
    Serial.print((unsigned long)(now - frequencyAt_));
    Serial.print(" ms ago");
  } else {
    Serial.print(" (never good)");
  }
  Serial.print(" | level ");
  Serial.print((int)applied_);
  Serial.print(" % asked ");
  Serial.print((int)target_);
  Serial.print(" % | exchanges ");
  Serial.print((unsigned long)exchanges_);
  Serial.print(" lost ");
  Serial.print((unsigned long)lost_);
  Serial.print(" | resets ");
  Serial.print((int)resets_);
  Serial.println("");
}

void PumpDimmer::update(uint32_t now) {
  if (exchange_ != EXCHANGE_NONE) {
    while (Serial1.available()) {
      const int b = Serial1.read();
      if (received_ < sizeof answer_) {
        answer_[received_] = (uint8_t)b;
      }
      received_++;
    }
    if (received_ < answerLength_ && (uint32_t)(now - sentAt_) < DIMMER_ANSWER_MS) {
      return;   // the answer is on its way
    }
    finish(now);
    return;   // one exchange per pass
  }

  if (!reached(now, quietUntil_)) {
    return;
  }

  // The level first: the pump waits for it
  if (applied_ != (int16_t)target_) {
    sentLevel_ = target_;
    const uint8_t frame[] = {FRAME_START, 0x53, 0x00, sentLevel_};
    send(EXCHANGE_SET, frame, sizeof frame, 1, now);
    return;
  }

  if (reached(now, checkAt_)) {
    checkAt_ = now + DIMMER_CHECK_MS;
    if (checkLevel_) {
      static const uint8_t GET[] = {FRAME_START, 0x47, 0x00};
      send(EXCHANGE_LEVEL, GET, sizeof GET, 2, now);
    } else {
      static const uint8_t FREQUENCY[] = {FRAME_START, 0x52};
      send(EXCHANGE_FREQUENCY, FREQUENCY, sizeof FREQUENCY, 2, now);
    }
    checkLevel_ = !checkLevel_;
  }
}
