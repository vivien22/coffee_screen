/**
  This file is part of the CJMCU-111 rotary button demo distribution
  (https://github.com/ChrisPHL/CJMCU-111-rotary-button-demo).
  Copyright (c) 2020 Christian Pohl, aka ChrisPHL, www.chpohl.de.

  Packaged as a library from the demo code (ISR counting logic unchanged, except that a left
  turn started then cancelled is no longer counted as a push; press start time, push duration
  and short / double / long push events added).

  Phantom pushes (2026-11-29, since the pump dimmer: its switching and its UART on D0 / D1 next to the encoder): a glitch on Ga
  could start a push, and when the interrupt of its end was lost the state stayed "pressed", which update() took for a held
  (long) push, or the next edge for a push. And a glitch UP while the button was held cut one push in two (a double push read as a
  triple one or more). Now: a push must last isrGxDebounceDuration_ (30 ms); its release counts only once Ga has stayed up for
  kReleaseMs (20 ms): Ga down again before that is the same push going on. update() and read() poll the pins (poll()): the poll
  confirms a press it sees still down, ends the releases, and a press whose pins are back up without an interrupt is counted only
  if a poll had confirmed it (a real push), else forgotten (a glitch). A held push is reported only once confirmed.

  Filters of the short push (2026-12-08, asked by the user: a turn stopped half way through a detent was read as a push):
  - a push whose press starts less than ENCODER_PUSH_AFTER_TURN_MS (300 ms) after the last counted detent is rejected;
  - a push is cancelled when Gb moves (any edge) between the press and the release, or within ENCODER_PUSH_GB_QUIET_MS (100 ms)
    after the release: a push is registered once those 100 ms have passed with Gb still (Ga up kReleaseMs, then Gb quiet).
  Both are counted (takeStats(), console letter e) to tune them on the machine. A long push (held longPushMs) is reported while it
  is held and is not concerned by the first rule.

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, version 3.

  This program is distributed in the hope that it will be useful, but
  WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
  General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef CJMCU111_H
#define CJMCU111_H

#include <Arduino.h>
#include <stdio.h>
#include "../config/Config.h"   // ENCODER_PUSH_AFTER_TURN_MS, ENCODER_PUSH_GB_QUIET_MS

// Uncomment to output a signal on two pins during the ISR (for oscilloscope analysis)
//#define CJMCU_111_DEBUG 1

// Push events returned by CJMCU111::update()
enum PushEvent {
  PUSH_NONE,     // nothing happened
  PUSH_SHORT,    // one short push (reported after the double push delay)
  PUSH_DOUBLE,   // two short pushes in a row
  PUSH_LONG      // push held for longPushMs (reported as soon as the delay has elapsed, button still held)
};

class CJMCU111 {
  public:
    // pinGa and pinGb must be interrupt pins (D2 and D3 on Nano / Uno)
    // longPushMs:   a push held this long (ms) is a long push, reported when the delay
    //               has elapsed (the release that follows is not reported again)
    // doublePushMs: max delay (ms) between two short pushes for a double push.
    //               A short push is reported once this delay has passed, 0 disables the double push.
    CJMCU111(byte pinGa = 2, byte pinGb = 3, unsigned int longPushMs = 800, unsigned int doublePushMs = 350);

    // Call in setup()
    void begin();

    // --- Recommended: rotation + classified push events ---
    // Call it on every loop(): the delay for a short push is checked here.
    // left, right: detents turned left / right since the last call.
    // event: PUSH_NONE, PUSH_SHORT, PUSH_DOUBLE or PUSH_LONG (one event per call).
    // Returns true if there was a rotation or a push event.
    bool update(byte &left, byte &right, PushEvent &event);

    // How long (ms) the button has been held toward a long push, as of the last update(): 0 when it is not held (or not confirmed
    // yet), and 0 again once the long push has been reported, until the release. For the progress arc of the hold.
    unsigned long holdProgressMs() const { return holdMs_; }

    // Time (millis() value) at which the button was pressed for the push behind the last
    // event returned by update(). A short push is reported after the double push delay:
    // use this time instead of millis() to start a timer exactly when the button was pressed.
    unsigned long eventPressTime() const;

    // The counters of the filters since the last call (then reset): short pushes accepted, pushes rejected because they
    // started less than ENCODER_PUSH_AFTER_TURN_MS after a detent, pushes cancelled by a move of Gb (only a press that had lasted
    // longer than the glitch filter counts: the start of every left turn moves Gb at once)
    static void takeStats(unsigned long &accepted, unsigned long &rejectedAfterTurn, unsigned long &rejectedGb);

    // The same as one line for the serial console ("ENCODER pushes 3 | rejected after turn 12 | rejected gb 5"), the counters reset
    static size_t takeStatusLine(char *line, size_t size);

    // --- Raw reading (do not mix with update()) ---
    // Returns true if there was a rotation or a push since the last call.
    // left, right: detents turned left / right; push: number of pushes.
    // Counters are reset after reading.
    bool read(byte &left, byte &right, byte &push);

    // Same, and also returns the duration (ms) of the last push, measured from
    // press to release. Use it to tell a short push from a long push.
    bool read(byte &left, byte &right, byte &push, unsigned long &pushDurationMs);

  private:
    friend struct CJMCU111TestAccess;   // the host tests (test/test_encoder.cpp): the state of the decoder

    // Only one instance is possible: the ISR and its state are static
    static void isrGx();

    static byte rotaryPinGa_;
    static byte rotaryPinGb_;

#ifdef CJMCU_111_DEBUG
    static byte rotaryIsrDebugPinA_;
    static byte rotaryIsrDebugPinB_;
#endif

    enum RotationInputStatus {
      kRotationStatusWaiting, // Ga: HIGH and Gb: HIGH
      kRotationStatusStartLorPush, // Ga: FALLING, Gb: HIGH
      kRotationStatusStartR, // Ga: HIGH, Gb: FALLING
      kRotationStatusTurningL, // Ga: RISING, Gb: LOW
      kRotationStatusTurningR, // Ga: LOW, Gb: RISING
      kRotationStatusWaitForFinishL, // Ga: RISING, Gb: LOW
      kRotationStatusWaitForFinishR, // Ga: LOW, Gb RISING
      kRotationStatusReleasing, // Ga: RISING after a push, Gb: HIGH; the push counts once Ga stayed up kReleaseMs
    };

    static volatile RotationInputStatus rotationStatus_;

    static volatile bool rotaryInputDetected_;
    static volatile byte rotationCountL_;
    static volatile byte rotationCountR_;
    static volatile byte rotaryPushCount_;
    static volatile unsigned long rotaryPushDuration_; // msec, last push
    static volatile unsigned long rotaryPressStart_;   // time (ms) the button was pressed
    static volatile unsigned long rotaryPushPressTime_; // time (ms) the last registered push was pressed
    static volatile bool rotaryPressCandidate_;        // true while Ga stays LOW and Gb HIGH after a fresh press
    static volatile bool rotaryPressConfirmed_;        // a poll saw the press still down (it is not a glitch)

    static const byte isrGxDebounceDuration_ = 30; // msec: a push shorter than this is a glitch (was 2 in the demo)
    static const byte kReleaseMs = 20;             // msec: Ga up this long ends a push (shorter: a glitch, the push goes on)
    static volatile unsigned long rotaryReleaseAt_; // time Ga went up (kRotationStatusReleasing)
    static void confirmPush(unsigned long releasedAt);   // Ga stayed up kReleaseMs: the push waits for Gb to stay still
    static void noteGbEdge(byte level, unsigned long now);
    static unsigned int pushLongMs_;                      // longPushMs of the instance (for the count of short pushes)

    // Filters (ISR and poll(), interrupts off)
    static volatile byte rotaryGbLevel_;               // Gb as last seen: any change is an edge
    static volatile bool rotaryHasDetent_;             // a detent was counted since begin()
    static volatile unsigned long rotaryLastDetentAt_; // time (ms) of the last counted detent
    static volatile bool rotaryPressAfterTurn_;        // the press in progress started too soon after a detent
    static volatile bool rotaryPushPending_;           // a push waits for ENCODER_PUSH_GB_QUIET_MS of still Gb after its release
    static volatile unsigned long rotaryPendingReleaseAt_;
    static volatile unsigned long rotaryPendingPressAt_;
    static volatile unsigned long rotaryPushesAccepted_;
    static volatile unsigned long rotaryRejectedAfterTurn_;
    static volatile unsigned long rotaryRejectedGb_;

    // The pins read by the main loop: see the comment at the top. Called by update().
    static void poll();

    static volatile unsigned long isrGxTime_;
    static volatile unsigned long isrGxLastTime_;

    // Push classification (main context only, used by update())
    unsigned int longPushThresholdMs_;
    unsigned int doublePushWindowMs_;
    bool shortPushPending_;            // a short push is waiting to know if a second one follows
    unsigned long shortPushTime_;      // time (ms) of the pending short push
    PushEvent queuedPushEvent_;        // event to return on the next update() call
    unsigned long holdMs_ = 0;          // see holdProgressMs()
    bool longPushReported_;            // long push already reported while held: ignore its release
    unsigned long eventPressMs_;       // press time of the push behind the last event
    unsigned long shortPushPressMs_;   // press time of the pending short push
    unsigned long queuedEventPressMs_; // press time of the queued event
    unsigned long lastReadPushPressMs_;// press time of the last push read from the ISR

    // True while the button is held down; heldMs = time since the press, pressStartMs = time of the press
    bool pushHeld(unsigned long &heldMs, unsigned long &pressStartMs);
};

#endif
