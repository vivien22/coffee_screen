/*
  CJMCU111: the CJMCU-111 module, a mechanical rotary encoder with a push switch.

  Rewritten on 2026-12-22 from the datasheet and the tests; an earlier version came from the CJMCU-111 demo of Christian Pohl (GPL v3) and is no longer used.

  THE SIGNALS. The rotation and the push share two lines, Ga and Gb, pulled up and active LOW. (Ga,Gb) goes:
    one detent to the left:   (1,1) -> (0,1) -> (0,0) -> (1,0) -> (1,1)
    one detent to the right:  (1,1) -> (1,0) -> (0,0) -> (0,1) -> (1,1)
    a push:                   (1,1) -> (0,1) -> (1,1)
  So a left turn begins exactly like a push: only what follows tells them apart (Gb goes low: a turn; Ga comes back up and Gb has
  never moved: a push). The contacts bounce, and the pump dimmer switches the mains next to the wires: glitches of about 1 ms on Ga
  and lost interrupts are normal life here.

  THE ROTATION. Each change of the lines is looked up in a quadrature table, which says one step to the left, one to the right, or
  "impossible" (both lines changed at once: an edge was missed). The steps are added up from rest to rest: a full turn of the cycle
  is a detent; a cycle that comes back the way it went adds up to nothing; a cycle with a missed edge is not trusted, and dropped.

  THE PUSH. The rule of the user: a missed push is better than a false one. A push goes through these filters:
  - it lasts at least 30 ms without a break: anything shorter is a glitch;
  - it ends once Ga has stayed up for 20 ms: Ga low again before that is the same push going on, so that a glitch while the button is
    held does not cut one push in two;
  - Gb does not move between the press and ENCODER_PUSH_GB_QUIET_MS after the release: a move of Gb means that the knob is turning;
  - it does not start less than ENCODER_PUSH_AFTER_TURN_MS after a detent: a turn stopped half way through the next detent looks like
    a push.
  The pushes that the last two reject are counted, to tune them on the machine (takeStats(), console letter e).

  THE HOLD (its progress, and the long push at its end) is given while the button is down: what Gb does after the release is not known
  yet. So the two filters are applied to what comes before the press: no detent for ENCODER_PUSH_AFTER_TURN_MS, and no move of Gb for
  ENCODER_PUSH_GB_QUIET_MS. Else the press is no hold until its release, however long it lasts: a knob left between two detents stays
  there, and would become a long push if the time started to count later. What no filter can tell from a push is a FIRST detent to the
  left, from rest, that stops half way: only the move of Gb that follows says so, and ends the hold.

  INTERRUPTS AND POLL. The interrupt routine follows the edges with their exact time, so that a turn is not missed while the loop is
  busy. update() and read() also look at the lines at each call, because an interrupt can be lost. What only the poll has seen is
  trusted less. When the interrupt of a release is lost, a poll finds the lines up with nobody having said so: the press counts only if
  an earlier poll had seen it still down at least 20 ms after its start, and if 30 ms have passed since that start. Otherwise it is
  forgotten, as a glitch whose end was lost. The long push and the progress of the hold wait for a press seen down for 30 ms.

  There is one encoder in the firmware: the decoder is static, and shared by the objects of this class.
*/

#pragma once
#include <Arduino.h>
#include <stdio.h>
#include "../../common/config/Config.h"   // ENCODER_PUSH_AFTER_TURN_MS, ENCODER_PUSH_GB_QUIET_MS

// What update() says of the push button
enum PushEvent {
  PUSH_NONE,     // nothing new
  PUSH_SHORT,    // one short push, given once a second one can no longer make it a double push
  PUSH_DOUBLE,   // two short pushes in a row
  PUSH_LONG      // the button has been held for longPushMs, and still is
};

class CJMCU111 {
  public:
    // pinGa, pinGb: two pins with an external interrupt
    // longPushMs:   how long (ms) the button is held for a long push
    // doublePushMs: the longest time (ms) from the release of a push to the next press for a double push. A short push is given only
    //               after that time; 0 = no double push, a short push is given as soon as it is sure.
    CJMCU111(byte pinGa, byte pinGb, unsigned int longPushMs = 800, unsigned int doublePushMs = 350);

    // Call in setup(): the pins, the interrupts, the decoder at rest
    void begin();

    // --- The usual reading: the detents and the kind of push. Call it on every pass, the delays are watched here ---
    // left, right: the detents since the last call. event: one event per call.
    // Returns true if there was a detent or an event.
    bool update(byte &left, byte &right, PushEvent &event);

    // How long (ms) the button has been held toward a long push, as of the last update(), longPushMs at most: 0 when it is not held or
    // not sure yet, 0 when the knob was turning just before, and 0 from the long push to the release. For the arc that fills during the
    // hold.
    unsigned long holdProgressMs() const { return holdMs_; }

    // When (millis()) the button was pressed for the last event given by update(), the first press for a double push. An event comes
    // later than the press: a timer that starts with the gesture starts from this time.
    unsigned long eventPressTime() const { return eventPressMs_; }

    // The counters of the filters since the last call, then zero: the short pushes accepted, those rejected because they started too
    // soon after a detent, and those cancelled by a move of Gb (the press had lasted 30 ms: the start of a left turn is not one)
    static void takeStats(unsigned long &accepted, unsigned long &rejectedAfterTurn, unsigned long &rejectedGb);

    // The same as a line for the console, "ENCODER pushes 3 | rejected after turn 12 | rejected gb 5 |
    // holds refused 2". Returns its length. The last one: the presses of 30 ms or more that could not become a hold (a short push
    // rejected after a turn is one of them too).
    static size_t takeStatusLine(char *line, size_t size);

    // --- The raw reading, not to be mixed with update() ---
    // The detents and the pushes (short or long) since the last call. Returns true if there was any.
    bool read(byte &left, byte &right, byte &push);

    // The same, with the duration (ms) of the last push, from the press to the release (left as it is when there was no push)
    bool read(byte &left, byte &right, byte &push, unsigned long &pushDurationMs);

  private:
    friend struct CJMCU111TestAccess;   // test/test_encoder.cpp

    // Who looks at the lines: the interrupt knows when they changed, the poll only that they did since the last look
    enum Observer : uint8_t { BY_INTERRUPT, BY_POLL };

    // The button, as far as Ga tells
    enum PressState : uint8_t {
      NOT_PRESSED,
      PRESSED,     // Ga is low and Gb has not moved
      RELEASING    // Ga is up again, for less than kReleaseStableMs: this may be a glitch of a button still held
    };

    // A push that went through the filters of the lines. What kind of push it is, the loop decides (it knows the delays).
    struct Push {
      unsigned long pressMs;
      unsigned long releaseMs;
      bool afterTurn;    // it started too soon after a detent
    };

    // What update() needs to know of the push in progress, copied while the interrupts are masked
    struct Hold {
      bool possible;            // a press is in progress, or a push waits for the quiet time of Gb: a push may still come
      unsigned long pressMs;    // when that one was pressed
      unsigned long heldMs;     // how long the button has been held toward a long push; 0: not held, not sure, refused, or already given
      bool longDue;             // the long push is to be given
    };

    // The two lines as a number of 2 bits, Ga then Gb
    static constexpr uint8_t kGbBit = 0b01;
    static constexpr uint8_t kLinesRest = 0b11;
    static constexpr uint8_t kLinesPush = 0b01;     // Ga low, Gb high

    static constexpr int8_t kStepsPerDetent = 4;
    static constexpr int8_t kMissedEdge = 2;        // in the table: both lines changed, the direction is unknown
    static const int8_t kStepTable[4][4];           // [lines before][lines now]

    static constexpr unsigned long kPressStableMs = 30;     // shorter is a glitch
    static constexpr unsigned long kReleaseStableMs = 20;   // Ga up for less is a glitch of a button still held

    // A poll that sees the press still down this long after its start vouches for it, should the interrupt of its release be lost. It is
    // less than kPressStableMs because the poll comes when it can: the loop polls far more often than every 10 ms, so any real push (30
    // ms at least) is seen between 20 and 30 ms. A shorter low whose end is lost is forgotten: a missed push is better than a false one.
    static constexpr unsigned long kSeenDownMs = 20;

    // The pushes that wait for the loop. One takes 130 ms at least: 8 of them are more than a second without a single call.
    static constexpr uint8_t kQueueSize = 8;

    static void onEdge();                                          // the interrupt routine of both pins
    static void observe(Observer observer, unsigned long now);     // look at the lines, follow what changed
    static void followRotation(uint8_t before, uint8_t lines, unsigned long now);
    static void followGa(uint8_t lines, Observer observer, unsigned long now);
    static void startPress(unsigned long now);                     // (here it is decided whether it may become a hold)
    static void cancelByGb(unsigned long now);
    static void settle(unsigned long now);                         // the delays after a release
    static void queuePush(unsigned long pressMs, unsigned long releaseMs, bool afterTurn);

    static void takeDetents(byte &left, byte &right);              // (interrupts masked)
    static bool takePush(Push &push);                              // the oldest push of the queue, false when it is empty

    Hold lookAtHold(unsigned long now) const;                      // (interrupts masked)
    static bool accept(const Push &push, bool isLong);             // the filter "after a turn", and the counters
    PushEvent nextEvent(unsigned long now, const Hold &hold);

    // ---------- The decoder: written by the interrupt routine, touched by the loop with the interrupts masked only ----------
    static uint8_t gaPin_;                        // (the pins of the constructor, copied by begin() before the interrupts)
    static uint8_t gbPin_;

    static volatile uint8_t lines_;               // the lines at the last look
    static volatile int8_t steps_;                // the steps since rest: negative to the left
    static volatile bool edgeMissed_;             // this cycle is not trusted
    static volatile byte left_;                   // the detents that the loop has not read
    static volatile byte right_;
    static volatile unsigned long detentMs_;      // the last detent
    static volatile unsigned long gbMovedMs_;     // the last move of Gb: a turn, even one that gives no detent

    static volatile PressState press_;
    static volatile bool confirmed_;              // the press has been seen to last kPressStableMs
    static volatile bool seenDown_;               // a poll has seen the press still down after kSeenDownMs
    static volatile bool longGiven_;              // its long push was given: the release gives nothing
    static volatile bool afterTurn_;
    static volatile bool holdRefused_;            // the knob was turning just before: no progress and no long push until the release
    static volatile unsigned long pressMs_;
    static volatile unsigned long releaseMs_;

    // A push that is over and waits for the quiet time of Gb. It is kept apart from press_ because the second press of a quick double
    // push may start before the end of that time.
    static volatile bool quietWait_;
    static volatile bool quietAfterTurn_;
    static volatile unsigned long quietPressMs_;
    static volatile unsigned long quietReleaseMs_;

    static volatile uint8_t queueFirst_;
    static volatile uint8_t queueCount_;
    static volatile unsigned long queuePressMs_[kQueueSize];
    static volatile unsigned long queueReleaseMs_[kQueueSize];
    static volatile bool queueAfterTurn_[kQueueSize];

    static volatile unsigned long accepted_;
    static volatile unsigned long rejectedAfterTurn_;
    static volatile unsigned long rejectedGb_;
    static volatile unsigned long holdsRefused_;

    // ---------- The loop only ----------
    const uint8_t pinGa_;
    const uint8_t pinGb_;
    const unsigned long longPushMs_;
    const unsigned long doublePushMs_;

    bool firstWaits_ = false;            // a short push waits for a possible second one
    unsigned long firstPressMs_ = 0;
    unsigned long firstReleaseMs_ = 0;

    unsigned long holdMs_ = 0;
    unsigned long eventPressMs_ = 0;
};
