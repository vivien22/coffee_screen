/**
  This file is part of the CJMCU-111 rotary button demo distribution
  (https://github.com/ChrisPHL/CJMCU-111-rotary-button-demo).
  Copyright (c) 2020 Christian Pohl, aka ChrisPHL, www.chpohl.de.

  Packaged as a library from the demo code (ISR counting logic unchanged;
  press start time, push duration and short / double / long push events added).
  License: GNU General Public License v3 (see CJMCU111.h).
*/

#include "CJMCU111.h"

byte CJMCU111::rotaryPinGa_ = 2;
byte CJMCU111::rotaryPinGb_ = 3;

#ifdef CJMCU_111_DEBUG
byte CJMCU111::rotaryIsrDebugPinA_ = 4;
byte CJMCU111::rotaryIsrDebugPinB_ = 5;
#endif

volatile CJMCU111::RotationInputStatus CJMCU111::rotationStatus_ = CJMCU111::kRotationStatusWaiting;

volatile bool CJMCU111::rotaryInputDetected_ = false;
volatile byte CJMCU111::rotationCountL_ = 0;
volatile byte CJMCU111::rotationCountR_ = 0;
volatile byte CJMCU111::rotaryPushCount_ = 0;
volatile unsigned long CJMCU111::rotaryPushDuration_ = 0;
volatile unsigned long CJMCU111::rotaryPressStart_ = 0;
volatile unsigned long CJMCU111::rotaryPushPressTime_ = 0;
volatile bool CJMCU111::rotaryPressCandidate_ = false;
volatile bool CJMCU111::rotaryPressConfirmed_ = false;
volatile unsigned long CJMCU111::rotaryReleaseAt_ = 0;

unsigned int CJMCU111::pushLongMs_ = 800;
volatile byte CJMCU111::rotaryGbLevel_ = HIGH;
volatile bool CJMCU111::rotaryHasDetent_ = false;
volatile unsigned long CJMCU111::rotaryLastDetentAt_ = 0;
volatile bool CJMCU111::rotaryPressAfterTurn_ = false;
volatile bool CJMCU111::rotaryPushPending_ = false;
volatile unsigned long CJMCU111::rotaryPendingReleaseAt_ = 0;
volatile unsigned long CJMCU111::rotaryPendingPressAt_ = 0;
volatile unsigned long CJMCU111::rotaryPushesAccepted_ = 0;
volatile unsigned long CJMCU111::rotaryRejectedAfterTurn_ = 0;
volatile unsigned long CJMCU111::rotaryRejectedGb_ = 0;

volatile unsigned long CJMCU111::isrGxTime_ = 0;
volatile unsigned long CJMCU111::isrGxLastTime_ = 0;


CJMCU111::CJMCU111(byte pinGa, byte pinGb, unsigned int longPushMs, unsigned int doublePushMs) {
  rotaryPinGa_ = pinGa;
  rotaryPinGb_ = pinGb;
  longPushThresholdMs_ = longPushMs;
  pushLongMs_ = longPushMs;
  doublePushWindowMs_ = doublePushMs;
  shortPushPending_ = false;
  shortPushTime_ = 0;
  queuedPushEvent_ = PUSH_NONE;
  longPushReported_ = false;
  eventPressMs_ = 0;
  shortPushPressMs_ = 0;
  queuedEventPressMs_ = 0;
  lastReadPushPressMs_ = 0;
}

void CJMCU111::begin() {
  rotationStatus_ = kRotationStatusWaiting;
  rotaryHasDetent_ = false;
  rotaryPressAfterTurn_ = false;
  rotaryPushPending_ = false;

  pinMode(rotaryPinGa_, INPUT_PULLUP);
  pinMode(rotaryPinGb_, INPUT_PULLUP);
  rotaryGbLevel_ = digitalRead(rotaryPinGb_);

#ifdef CJMCU_111_DEBUG
  pinMode(rotaryIsrDebugPinA_, OUTPUT);
  digitalWrite(rotaryIsrDebugPinA_, HIGH);
  pinMode(rotaryIsrDebugPinB_, OUTPUT);
  digitalWrite(rotaryIsrDebugPinB_, HIGH);
#endif

  attachInterrupt(digitalPinToInterrupt(rotaryPinGa_), isrGx, CHANGE);
  attachInterrupt(digitalPinToInterrupt(rotaryPinGb_), isrGx, CHANGE);
}

//===========

bool CJMCU111::pushHeld(unsigned long &heldMs, unsigned long &pressStartMs) {
  noInterrupts(); // the status (enum) and the time are multi-byte values
  bool held = rotaryPressCandidate_ && rotaryPressConfirmed_ && (rotationStatus_ == kRotationStatusStartLorPush);
  pressStartMs = rotaryPressStart_;
  interrupts();
  heldMs = held ? (millis() - pressStartMs) : 0;
  return held;
}

unsigned long CJMCU111::eventPressTime() const {
  return eventPressMs_;
}

bool CJMCU111::update(byte &left, byte &right, PushEvent &event) {
  left = 0;
  right = 0;
  event = PUSH_NONE;

  // an event queued by the previous call goes first (rotation is kept for the next call)
  if (queuedPushEvent_ != PUSH_NONE) {
    event = queuedPushEvent_;
    eventPressMs_ = queuedEventPressMs_;
    queuedPushEvent_ = PUSH_NONE;
    return true;
  }

  poll();

  // state of the button first, then the counters: a release between the two is not lost
  unsigned long heldMs = 0;
  unsigned long pressStartMs = 0;
  bool held = pushHeld(heldMs, pressStartMs);
  holdMs_ = (held && !longPushReported_) ? heldMs : 0;   // (updated again below when the long push is reported now)

  byte push = 0;
  unsigned long pushDurationMs = 0;
  read(left, right, push, pushDurationMs);

  if (longPushReported_) {
    if (push) {
      // release of a long push already reported while held: ignore it
      longPushReported_ = false;
      push--;
    } else if (!held && rotationStatus_ != kRotationStatusReleasing && !rotaryPushPending_) {
      // the press ended without a push (rotation while pressed); while it is releasing or waiting for Gb to stay still, its push is still to come
      longPushReported_ = false;
    }
  }

  if (push) {
    unsigned long now = millis();
    if (push >= 2) {
      // two pushes registered since the last call: double push
      shortPushPending_ = false;
      event = PUSH_DOUBLE;
      eventPressMs_ = lastReadPushPressMs_;
    } else if (pushDurationMs >= longPushThresholdMs_) {
      // long push not seen while held (update() was not called in time): report it on release
      if (shortPushPending_) {
        shortPushPending_ = false;
        event = PUSH_SHORT;
        eventPressMs_ = shortPushPressMs_;
        queuedPushEvent_ = PUSH_LONG;
        queuedEventPressMs_ = lastReadPushPressMs_;
      } else {
        event = PUSH_LONG;
        eventPressMs_ = lastReadPushPressMs_;
      }
    } else if (shortPushPending_ && (now - shortPushTime_) < doublePushWindowMs_) {
      shortPushPending_ = false;
      event = PUSH_DOUBLE;
      eventPressMs_ = lastReadPushPressMs_;
    } else {
      if (shortPushPending_) {
        // previous short push, not followed in time
        event = PUSH_SHORT;
        eventPressMs_ = shortPushPressMs_;
      }
      shortPushPending_ = true;
      shortPushTime_ = now;
      shortPushPressMs_ = lastReadPushPressMs_;
    }
  } else if (held && !longPushReported_ && heldMs >= longPushThresholdMs_) {
    // the button has been held long enough: report the long push now
    longPushReported_ = true;
    holdMs_ = 0;
    if (shortPushPending_) {
      shortPushPending_ = false;
      event = PUSH_SHORT;
      eventPressMs_ = shortPushPressMs_;
      queuedPushEvent_ = PUSH_LONG;
      queuedEventPressMs_ = pressStartMs;
    } else {
      event = PUSH_LONG;
      eventPressMs_ = pressStartMs;
    }
  }

  // a short push alone: report it once the double push delay has passed
  if (event == PUSH_NONE && shortPushPending_ && (millis() - shortPushTime_) >= doublePushWindowMs_) {
    shortPushPending_ = false;
    event = PUSH_SHORT;
    eventPressMs_ = shortPushPressMs_;
  }

  return left || right || event != PUSH_NONE;
}

// Equivalent of the "if (rotaryInputDetected_) { ... }" block in the demo's loop()
bool CJMCU111::read(byte &left, byte &right, byte &push) {
  unsigned long pushDurationMs;
  return read(left, right, push, pushDurationMs);
}

bool CJMCU111::read(byte &left, byte &right, byte &push, unsigned long &pushDurationMs) {
  poll();
  if (!rotaryInputDetected_) return false;

  noInterrupts(); // necessary when reading a multi-byte variable from the ISR
  left = rotationCountL_;
  right = rotationCountR_;
  push = rotaryPushCount_;
  pushDurationMs = rotaryPushDuration_;
  lastReadPushPressMs_ = rotaryPushPressTime_;
  rotationCountL_ = 0;
  rotationCountR_ = 0;
  rotaryPushCount_ = 0;
  rotaryPushDuration_ = 0;
  rotaryInputDetected_ = false;
  interrupts();
  return true;
}

// Ga stayed up kReleaseMs: the push is over (interrupts off). It is rejected when it started too soon after a turn (a long push
// is kept: holding it is deliberate); else it waits ENCODER_PUSH_GB_QUIET_MS after its release for Gb to stay still (poll()).
void CJMCU111::confirmPush(unsigned long releasedAt) {
  const unsigned long pressedAt = rotaryPressStart_;
  rotaryPressCandidate_ = false;
  rotaryPressConfirmed_ = false;
  if (rotaryPressAfterTurn_ && (releasedAt - pressedAt) < pushLongMs_) {
    ++rotaryRejectedAfterTurn_;
    return;
  }
  rotaryPushPending_ = true;
  rotaryPendingReleaseAt_ = releasedAt;
  rotaryPendingPressAt_ = pressedAt;
}

// Gb changed (interrupts off): it cancels the push in progress, or the one waiting for Gb to stay still. A press shorter than the
// glitch filter is not counted as a rejected push: the start of every left turn moves Gb a few ms after Ga.
void CJMCU111::noteGbEdge(byte level, unsigned long now) {
  rotaryGbLevel_ = level;
  if (rotaryPushPending_) {
    rotaryPushPending_ = false;
    ++rotaryRejectedGb_;
  }
  if (rotaryPressCandidate_) {
    rotaryPressCandidate_ = false;
    if ((now - rotaryPressStart_) > isrGxDebounceDuration_) {
      ++rotaryRejectedGb_;
    }
  }
}

void CJMCU111::takeStats(unsigned long &accepted, unsigned long &rejectedAfterTurn, unsigned long &rejectedGb) {
  noInterrupts();
  accepted = rotaryPushesAccepted_;
  rejectedAfterTurn = rotaryRejectedAfterTurn_;
  rejectedGb = rotaryRejectedGb_;
  rotaryPushesAccepted_ = 0;
  rotaryRejectedAfterTurn_ = 0;
  rotaryRejectedGb_ = 0;
  interrupts();
}

size_t CJMCU111::takeStatusLine(char *line, size_t size) {
  unsigned long accepted, afterTurn, gb;
  takeStats(accepted, afterTurn, gb);
  const int n = snprintf(line, size, "ENCODER pushes %lu | rejected after turn %lu | rejected gb %lu", accepted, afterTurn, gb);
  return n < 0 ? 0 : (size_t)n < size ? (size_t)n : size - 1;
}

void CJMCU111::poll() {
  noInterrupts();
  const byte a = digitalRead(rotaryPinGa_);
  const byte b = digitalRead(rotaryPinGb_);
  const unsigned long now = millis();
  if (b != rotaryGbLevel_) {
    noteGbEdge(b, now);   // an edge whose interrupt was lost
  }
  if (rotationStatus_ == kRotationStatusStartLorPush && rotaryPressCandidate_) {
    if (LOW == a && HIGH == b) {
      rotaryPressConfirmed_ = true;   // still down: a real press
    } else if (HIGH == a && HIGH == b) {
      // back up, and the interrupt of the release was lost: a push only if a poll had seen it down long enough
      if (rotaryPressConfirmed_ && (now - isrGxLastTime_) > isrGxDebounceDuration_) {
        rotationStatus_ = kRotationStatusReleasing;
        rotaryReleaseAt_ = now;
      } else {
        rotationStatus_ = kRotationStatusWaiting;
        rotaryPressCandidate_ = false;
        rotaryPressConfirmed_ = false;
      }
    }
  } else if (rotationStatus_ == kRotationStatusReleasing) {
    if (HIGH == a && HIGH == b) {
      if (now - rotaryReleaseAt_ >= kReleaseMs) {
        confirmPush(rotaryReleaseAt_);   // up long enough: the push is over
        rotationStatus_ = kRotationStatusWaiting;
      }
    } else if (LOW == a && HIGH == b) {
      rotationStatus_ = kRotationStatusStartLorPush;   // down again (its interrupt lost): the same push goes on
    }
  }
  if (rotaryPushPending_ && (now - rotaryPendingReleaseAt_) >= ENCODER_PUSH_GB_QUIET_MS) {
    // Gb stayed still after the release: the push counts
    rotaryPushPending_ = false;
    ++rotaryPushCount_;
    rotaryPushDuration_ = rotaryPendingReleaseAt_ - rotaryPendingPressAt_;   // press -> release, msec
    rotaryPushPressTime_ = rotaryPendingPressAt_;
    rotaryInputDetected_ = true;
    if (rotaryPushDuration_ < pushLongMs_) {
      ++rotaryPushesAccepted_;
    }
  }
  interrupts();
}

void CJMCU111::isrGx() {
  /*
     This routine relies on not being interrupted by another (higher prioritzed) interrupt.
     This should be the case for the Arduino hardware.
  */
#ifdef CJMCU_111_DEBUG
  digitalWrite(rotaryIsrDebugPinA_, LOW);
#endif

  byte rotationInputA = digitalRead(rotaryPinGa_);
  byte rotationInputB = digitalRead(rotaryPinGb_);

  isrGxTime_ = millis();

  if (rotationInputB != rotaryGbLevel_) {
    noteGbEdge(rotationInputB, isrGxTime_);   // any edge of Gb cancels a push in progress or waiting
  }

  switch (rotationStatus_) {
    case kRotationStatusWaiting:
      if (HIGH == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusStartR;
      }
      else if (LOW == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusStartLorPush;
        isrGxLastTime_ = isrGxTime_; // debounce
        rotaryPressStart_ = isrGxTime_;
        rotaryPressCandidate_ = true;
        rotaryPressConfirmed_ = false;
        rotaryPressAfterTurn_ = rotaryHasDetent_ && (isrGxTime_ - rotaryLastDetentAt_) < ENCODER_PUSH_AFTER_TURN_MS;
      }
      break;

    case kRotationStatusStartLorPush:
      if (HIGH == rotationInputA && HIGH == rotationInputB) {
        // A push is Ga LOW then HIGH again while Gb never moved. If the knob started a left turn
        // (both LOW) and came back, the candidate was cancelled: it is not a push. Too short: a glitch.
        // Else it ends once Ga has stayed up kReleaseMs (poll()), a glitch up meanwhile does not cut it in two.
        if (rotaryPressCandidate_ && (isrGxTime_ - isrGxLastTime_) > isrGxDebounceDuration_) {
          rotationStatus_ = kRotationStatusReleasing;
          rotaryReleaseAt_ = isrGxTime_;
        } else {
          rotationStatus_ = kRotationStatusWaiting;
          rotaryPressCandidate_ = false;
          rotaryPressConfirmed_ = false;
        }
      }
      else if (LOW == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusTurningL;
        rotaryPressCandidate_ = false;
      }
      break;

    case kRotationStatusReleasing:
      if (LOW == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusStartLorPush;   // down again within kReleaseMs: the same push goes on
      }
      else if (HIGH == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusStartR;          // a right turn starts: Gb moved, the push is cancelled (noteGbEdge)
      }
      else if (LOW == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusWaiting;         // Gb moved: the push is cancelled
      }
      break;

    case kRotationStatusStartR:
      if (HIGH == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusWaiting;
      }
      else if (LOW == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusTurningR;
      }
      break;

    case kRotationStatusTurningL:
      if (LOW == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusStartLorPush;
      }
      else if (HIGH == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusWaitForFinishL;
      }
      break;

    case kRotationStatusTurningR:
      if (HIGH == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusStartR;
      }
      else if (LOW == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusWaitForFinishR;
      }
      break;

    case kRotationStatusWaitForFinishL:
      if (LOW == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusTurningL;
      }
      else if (HIGH == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusWaiting;
        rotationCountR_ = 0;
        ++rotationCountL_;
        rotaryInputDetected_ = true;
        isrGxLastTime_ = isrGxTime_; // debounce
        rotaryHasDetent_ = true;
        rotaryLastDetentAt_ = isrGxTime_;
      }
      break;

    case kRotationStatusWaitForFinishR:
      if (LOW == rotationInputA && LOW == rotationInputB) {
        rotationStatus_ = kRotationStatusTurningR;
      }
      else if (HIGH == rotationInputA && HIGH == rotationInputB) {
        rotationStatus_ = kRotationStatusWaiting;
        rotationCountL_ = 0;
        ++rotationCountR_;
        rotaryInputDetected_ = true;
        isrGxLastTime_ = isrGxTime_;
        rotaryHasDetent_ = true;
        rotaryLastDetentAt_ = isrGxTime_;
      }
      break;
  }

#ifdef CJMCU_111_DEBUG
  digitalWrite(rotaryIsrDebugPinA_, HIGH);
#endif
}
