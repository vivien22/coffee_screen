// CJMCU111.cpp: the rotation and the push of the CJMCU-111 encoder, told apart on its two lines (the principles are in CJMCU111.h).
//
// All the times are differences of unsigned numbers: they stay right when millis() goes back to 0, after 49 days.

#include "CJMCU111.h"

// The step from the lines before (row) to the lines now (column), each written Ga Gb: -1 to the left, +1 to the right
const int8_t CJMCU111::kStepTable[4][4] = {
  //            to 00        to 01        to 10        to 11
  /* 00 */ {           0,          +1,          -1, kMissedEdge },
  /* 01 */ {          -1,           0, kMissedEdge,          +1 },
  /* 10 */ {          +1, kMissedEdge,           0,          -1 },
  /* 11 */ { kMissedEdge,          -1,          +1,           0 },
};

uint8_t CJMCU111::gaPin_;
uint8_t CJMCU111::gbPin_;

volatile uint8_t CJMCU111::lines_ = CJMCU111::kLinesRest;
volatile int8_t CJMCU111::steps_ = 0;
volatile bool CJMCU111::edgeMissed_ = false;
volatile byte CJMCU111::left_ = 0;
volatile byte CJMCU111::right_ = 0;
volatile unsigned long CJMCU111::detentMs_ = 0;
volatile unsigned long CJMCU111::gbMovedMs_ = 0;

volatile CJMCU111::PressState CJMCU111::press_ = CJMCU111::NOT_PRESSED;
volatile bool CJMCU111::confirmed_ = false;
volatile bool CJMCU111::seenDown_ = false;
volatile bool CJMCU111::longGiven_ = false;
volatile bool CJMCU111::afterTurn_ = false;
volatile bool CJMCU111::holdRefused_ = false;
volatile unsigned long CJMCU111::pressMs_ = 0;
volatile unsigned long CJMCU111::releaseMs_ = 0;

volatile bool CJMCU111::quietWait_ = false;
volatile bool CJMCU111::quietAfterTurn_ = false;
volatile unsigned long CJMCU111::quietPressMs_ = 0;
volatile unsigned long CJMCU111::quietReleaseMs_ = 0;

volatile uint8_t CJMCU111::queueFirst_ = 0;
volatile uint8_t CJMCU111::queueCount_ = 0;
volatile unsigned long CJMCU111::queuePressMs_[CJMCU111::kQueueSize] = {};
volatile unsigned long CJMCU111::queueReleaseMs_[CJMCU111::kQueueSize] = {};
volatile bool CJMCU111::queueAfterTurn_[CJMCU111::kQueueSize] = {};

volatile unsigned long CJMCU111::accepted_ = 0;
volatile unsigned long CJMCU111::rejectedAfterTurn_ = 0;
volatile unsigned long CJMCU111::rejectedGb_ = 0;
volatile unsigned long CJMCU111::holdsRefused_ = 0;

CJMCU111::CJMCU111(byte pinGa, byte pinGb, unsigned int longPushMs, unsigned int doublePushMs) :
  pinGa_(pinGa),
  pinGb_(pinGb),
  longPushMs_(longPushMs),
  doublePushMs_(doublePushMs)
{
}

void CJMCU111::begin() {
  pinMode(pinGa_, INPUT_PULLUP);
  pinMode(pinGb_, INPUT_PULLUP);

  noInterrupts();
  gaPin_ = pinGa_;
  gbPin_ = pinGb_;

  // The lines may not be at rest (a button held at power-up, a knob between two detents): what is going on then is not the start of
  // anything, and nothing counts before both lines have been up.
  lines_ = (uint8_t)((digitalRead(gaPin_) == HIGH ? 0b10 : 0) | (digitalRead(gbPin_) == HIGH ? kGbBit : 0));
  steps_ = 0;
  edgeMissed_ = lines_ != kLinesRest;
  left_ = 0;
  right_ = 0;
  detentMs_ = millis() - ENCODER_PUSH_AFTER_TURN_MS;   // no turn before the first push
  gbMovedMs_ = millis() - ENCODER_PUSH_GB_QUIET_MS;

  press_ = NOT_PRESSED;
  quietWait_ = false;
  queueCount_ = 0;
  interrupts();

  attachInterrupt(digitalPinToInterrupt(pinGa_), onEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(pinGb_), onEdge, CHANGE);
}

// ---------- The decoder ----------

void CJMCU111::onEdge() {
  observe(BY_INTERRUPT, millis());
}

void CJMCU111::observe(Observer observer, unsigned long now) {
  // An interrupt comes at the edge itself: a delay that had passed before it is over, whatever this edge is. The poll does not know
  // when the lines changed, maybe within the delay: for it the change goes first, and may cancel the push.
  if (observer == BY_INTERRUPT) {
    settle(now);
  }

  const uint8_t before = lines_;
  const uint8_t lines = (uint8_t)((digitalRead(gaPin_) == HIGH ? 0b10 : 0) | (digitalRead(gbPin_) == HIGH ? kGbBit : 0));

  if (lines != before) {
    lines_ = lines;

    if ((lines ^ before) & kGbBit) {
      gbMovedMs_ = now;
      cancelByGb(now);
    } else {
      followGa(lines, observer, now);
    }
    followRotation(before, lines, now);

  } else if (observer == BY_INTERRUPT && press_ == PRESSED && !confirmed_) {
    // An edge, and yet the same lines: they moved and came back in between. The press known so far may be an old glitch whose end was
    // lost: its time does not count for this one.
    startPress(now);
  }

  if (observer == BY_POLL) {
    if (press_ == PRESSED) {
      const unsigned long downMs = now - pressMs_;

      if (downMs >= kSeenDownMs) seenDown_ = true;

      if (downMs >= kPressStableMs && !confirmed_) {
        confirmed_ = true;
        if (holdRefused_) holdsRefused_ = holdsRefused_ + 1;
      }
    }

    settle(now);
  }
}

void CJMCU111::followRotation(uint8_t before, uint8_t lines, unsigned long now) {
  const int8_t step = kStepTable[before][lines];

  if (step == kMissedEdge) {
    edgeMissed_ = true;
  } else if (!edgeMissed_) {
    steps_ = (int8_t)(steps_ + step);
  }

  if (lines != kLinesRest) {
    return;
  }

  // Back at rest: a detent if the cycle went all the way round
  if (!edgeMissed_ && steps_ == -kStepsPerDetent) {
    if (left_ < 255) left_ = (byte)(left_ + 1);
    detentMs_ = now;
  } else if (!edgeMissed_ && steps_ == kStepsPerDetent) {
    if (right_ < 255) right_ = (byte)(right_ + 1);
    detentMs_ = now;
  }

  steps_ = 0;
  edgeMissed_ = false;
}

// Ga moved alone. With Gb low this is the middle of a turn, and says nothing of the button.
void CJMCU111::followGa(uint8_t lines, Observer observer, unsigned long now) {
  if (lines == kLinesPush) {
    if (press_ == RELEASING) {
      press_ = PRESSED;   // Ga was not up for long enough: the same push goes on
    } else {
      startPress(now);
    }
    return;
  }

  if (lines == kLinesRest && press_ == PRESSED) {
    // The time of the press is known for sure when the interrupt gives its end. When the poll finds the lines up, the end was lost,
    // some time ago: a poll must have seen the press down before (kSeenDownMs), or it is a glitch.
    const bool known = observer == BY_INTERRUPT || seenDown_;
    const bool lasted = confirmed_ || (known && now - pressMs_ >= kPressStableMs);

    confirmed_ = lasted;
    releaseMs_ = now;
    press_ = lasted ? RELEASING : NOT_PRESSED;
  }
}

void CJMCU111::startPress(unsigned long now) {
  press_ = PRESSED;
  confirmed_ = false;
  seenDown_ = false;
  longGiven_ = false;
  pressMs_ = now;
  afterTurn_ = now - detentMs_ < ENCODER_PUSH_AFTER_TURN_MS;

  // Decided once, for the whole press: a knob that stays between two detents must not become a hold later
  holdRefused_ = afterTurn_ || now - gbMovedMs_ < ENCODER_PUSH_GB_QUIET_MS;
}

// Gb moved: the knob is turning, what looked like a push was not one
void CJMCU111::cancelByGb(unsigned long now) {
  if (quietWait_) {
    quietWait_ = false;
    rejectedGb_ = rejectedGb_ + 1;
  }

  if (press_ != NOT_PRESSED) {
    // The start of every left turn comes here after a few ms, and is not a push that was rejected; neither is a push that was given
    // as a long one.
    const bool lasted = confirmed_ || now - pressMs_ >= kPressStableMs;

    if (lasted && !longGiven_) {
      rejectedGb_ = rejectedGb_ + 1;
    }
    press_ = NOT_PRESSED;
  }
}

void CJMCU111::settle(unsigned long now) {
  // First the older push, so that its place is free for the next one
  if (quietWait_ && now - quietReleaseMs_ >= ENCODER_PUSH_GB_QUIET_MS) {
    quietWait_ = false;
    queuePush(quietPressMs_, quietReleaseMs_, quietAfterTurn_);
  }

  if (press_ != RELEASING || now - releaseMs_ < kReleaseStableMs) {
    return;
  }
  press_ = NOT_PRESSED;   // the release is real

  // The long push has already been given. And no finger pushes twice within the quiet time of the first push: such a second one is a
  // bounce, and is forgotten.
  if (longGiven_ || quietWait_) {
    return;
  }

  if (now - releaseMs_ >= ENCODER_PUSH_GB_QUIET_MS) {   // the loop was busy: both delays are over
    queuePush(pressMs_, releaseMs_, afterTurn_);
    return;
  }

  quietWait_ = true;
  quietPressMs_ = pressMs_;
  quietReleaseMs_ = releaseMs_;
  quietAfterTurn_ = afterTurn_;
}

void CJMCU111::queuePush(unsigned long pressMs, unsigned long releaseMs, bool afterTurn) {
  if (queueCount_ >= kQueueSize) {
    return;   // a missed push is better than a false one
  }
  const uint8_t place = (uint8_t)((queueFirst_ + queueCount_) % kQueueSize);

  queuePressMs_[place] = pressMs;
  queueReleaseMs_[place] = releaseMs;
  queueAfterTurn_[place] = afterTurn;
  queueCount_ = (uint8_t)(queueCount_ + 1);
}

// ---------- What the loop takes from the decoder ----------

void CJMCU111::takeDetents(byte &left, byte &right) {
  left = left_;
  right = right_;
  left_ = 0;
  right_ = 0;
}

bool CJMCU111::takePush(Push &push) {
  noInterrupts();
  const bool any = queueCount_ > 0;

  if (any) {
    const uint8_t place = queueFirst_;

    push.pressMs = queuePressMs_[place];
    push.releaseMs = queueReleaseMs_[place];
    push.afterTurn = queueAfterTurn_[place];
    queueFirst_ = (uint8_t)((place + 1) % kQueueSize);
    queueCount_ = (uint8_t)(queueCount_ - 1);
  }
  interrupts();

  return any;
}

CJMCU111::Hold CJMCU111::lookAtHold(unsigned long now) const {
  Hold hold;

  // The push that waits for the quiet time is older than the press in progress: it is the next one to come
  hold.possible = quietWait_ || press_ != NOT_PRESSED;
  hold.pressMs = quietWait_ ? quietPressMs_ : pressMs_;

  // While the release is not sure yet, the hold stays where it was
  const bool held = press_ != NOT_PRESSED && confirmed_ && !holdRefused_ && !longGiven_;
  hold.heldMs = held ? (press_ == PRESSED ? now : releaseMs_) - pressMs_ : 0;

  // The button must be down now: a long push is given while it is held
  hold.longDue = held && press_ == PRESSED && hold.heldMs >= longPushMs_;
  return hold;
}

bool CJMCU111::accept(const Push &push, bool isLong) {
  if (isLong) {
    return !push.afterTurn;   // (the counters are those of the short pushes)
  }

  noInterrupts();
  if (push.afterTurn) {
    rejectedAfterTurn_ = rejectedAfterTurn_ + 1;
  } else {
    accepted_ = accepted_ + 1;
  }
  interrupts();

  return !push.afterTurn;
}

// ---------- The usual reading ----------

bool CJMCU111::update(byte &left, byte &right, PushEvent &event) {
  // The time is read once the interrupts are masked: read before, it could be older than a press that an interrupt notes meanwhile,
  // and the difference would be huge
  noInterrupts();
  const unsigned long now = millis();

  observe(BY_POLL, now);
  takeDetents(left, right);
  const Hold hold = lookAtHold(now);
  interrupts();

  event = nextEvent(now, hold);

  holdMs_ = event == PUSH_LONG ? 0 : min(hold.heldMs, longPushMs_);

  return left > 0 || right > 0 || event != PUSH_NONE;
}

// One event, the oldest first: the pushes that are over, then the short one that waited for a second, then the hold in progress
PushEvent CJMCU111::nextEvent(unsigned long now, const Hold &hold) {
  Push push;

  while (takePush(push)) {
    // Held long enough for a long push, but released before any update() could say so (the loop was busy): it is too late for a long
    // push, which is given while the button is held, and it is not a short one.
    if (push.releaseMs - push.pressMs >= longPushMs_) {
      continue;
    }
    if (!accept(push, false)) {
      continue;
    }

    if (doublePushMs_ == 0) {
      eventPressMs_ = push.pressMs;
      return PUSH_SHORT;
    }

    if (firstWaits_ && push.pressMs - firstReleaseMs_ <= doublePushMs_) {
      firstWaits_ = false;
      eventPressMs_ = firstPressMs_;
      return PUSH_DOUBLE;
    }

    // This push is the first of a possible double push; the one that waited, if any, stays alone
    const bool alone = firstWaits_;
    if (alone) {
      eventPressMs_ = firstPressMs_;
    }
    firstWaits_ = true;
    firstPressMs_ = push.pressMs;
    firstReleaseMs_ = push.releaseMs;
    if (alone) {
      return PUSH_SHORT;
    }
  }

  if (firstWaits_) {
    // A second press that started in time is worth waiting for, until it is known what it is. If it is a long push, the first one
    // stays a short push, given now; the long one is given at the next call.
    const bool secondMayCome = hold.possible && !hold.longDue && hold.pressMs - firstReleaseMs_ <= doublePushMs_;

    if (secondMayCome || (!hold.longDue && now - firstReleaseMs_ <= doublePushMs_)) {
      return PUSH_NONE;
    }
    firstWaits_ = false;
    eventPressMs_ = firstPressMs_;
    return PUSH_SHORT;
  }

  if (hold.longDue) {
    longGiven_ = true;   // (one byte, and cleared by a new press only: no need to mask the interrupts)
    eventPressMs_ = hold.pressMs;
    return PUSH_LONG;
  }
  return PUSH_NONE;
}

// ---------- The raw reading ----------

bool CJMCU111::read(byte &left, byte &right, byte &push) {
  unsigned long durationMs = 0;
  return read(left, right, push, durationMs);
}

bool CJMCU111::read(byte &left, byte &right, byte &push, unsigned long &pushDurationMs) {
  noInterrupts();
  observe(BY_POLL, millis());
  takeDetents(left, right);
  interrupts();

  push = 0;
  Push one;

  while (takePush(one)) {
    const unsigned long durationMs = one.releaseMs - one.pressMs;

    if (accept(one, durationMs >= longPushMs_)) {
      if (push < 255) push++;
      pushDurationMs = durationMs;
    }
  }

  return left > 0 || right > 0 || push > 0;
}

// ---------- The counters of the filters ----------

void CJMCU111::takeStats(unsigned long &accepted, unsigned long &rejectedAfterTurn, unsigned long &rejectedGb) {
  noInterrupts();
  accepted = accepted_;
  rejectedAfterTurn = rejectedAfterTurn_;
  rejectedGb = rejectedGb_;

  accepted_ = 0;
  rejectedAfterTurn_ = 0;
  rejectedGb_ = 0;
  interrupts();
}

size_t CJMCU111::takeStatusLine(char *line, size_t size) {
  unsigned long accepted;
  unsigned long rejectedAfterTurn;
  unsigned long rejectedGb;
  takeStats(accepted, rejectedAfterTurn, rejectedGb);

  noInterrupts();
  const unsigned long holdsRefused = holdsRefused_;
  holdsRefused_ = 0;
  interrupts();

  return (size_t)snprintf(line, size, "ENCODER pushes %lu | rejected after turn %lu | rejected gb %lu | holds refused %lu", accepted,
                          rejectedAfterTurn, rejectedGb, holdsRefused);
}
