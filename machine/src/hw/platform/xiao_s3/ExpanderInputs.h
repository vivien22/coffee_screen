/*
  ExpanderInputs: the contacts behind the AW9523 (0x58): how it is configured, which of its readings are given to the loop (platform/Contacts.h),
  and what is given while there is none. The transactions are made by I2cTask.cpp.

  THE DANGER: an AW9523 that restarts alone (it is on the 3.3 V of the machine, the ESP32 on its own) has all its pins as outputs at 0, and a contact is
  closed at 0: it reads as "start pushed, steam on, machine on". So every read of the levels is followed by a read of the directions, in the same
  service, and the levels are used only if the directions are the ones that were written. In that order: a restart between the two is seen.

  The two registers of a port pair are read or written together, never more: the data sheet says that the next byte is "the other register",
  not the next address.

  The contacts are LOST when the directions are wrong, or after FAILURES_MAX reads in a row without an answer (one lost read is not: the last position
  stands, and it is asked again in the next slot). Then:
    - the chip is reset and configured again (about 30 ms when it answers at once), then tried every RETRY_MS;
    - a BUTTON (start, select) reads open, and stays so until it has been SEEN OPEN: nothing starts because a chip came back;
    - a SWITCH (steam, ON/OFF) keeps its last good position: a move of the switch is an order, a fault of the chip is not.
  lost(): no good reading for LOST_MS. The start button cannot stop the pump: see Contacts.h.

  Pure logic: test/test_xiao_expander.cpp.
*/

#pragma once
#include <stdint.h>
#include "../../../common/config/PinsXiao.h"

class ExpanderInputs {
  public:
    static const uint8_t REG_LEVELS = 0x00;       // P0, then P1
    static const uint8_t REG_OUTPUTS = 0x02;
    static const uint8_t REG_DIRECTIONS = 0x04;   // 1 = input
    static const uint8_t REG_INT_OFF = 0x06;      // 1 = this pin does not pull INT
    static const uint8_t REG_RESET = 0x7F;

    static const uint16_t BUTTONS = 1u << PIN_START_BUTTON | 1u << PIN_SELECT_BUTTON;
    static const uint16_t STEAM = 1u << PIN_STEAM_SWITCH;
    static const uint16_t CONTACTS = BUTTONS | STEAM | 1u << PIN_MACHINE_ON;
    static const uint16_t DIRECTIONS = 0xF9FF;    // all inputs but P1_1 and P1_2, the two spare outputs, at 0

    static const uint32_t RESET_WAIT_MS = 2;      // after the soft reset (the data sheet gives 1 us for the one of the pin)
    static const uint32_t SETTLE_MS = 6;          // 5 ms at least before the first read: the capacitor of 100 nF of the ON/OFF contact
    static const uint32_t POLL_MS = 10;           // INT wakes a read in the next slot; this is what is left if its wire is cut
    static const uint32_t RETRY_MS = 20;
    static const uint8_t FAILURES_MAX = 3;        // 7.5 ms, one per slot
    static const uint32_t LOST_MS = 500;          // well over what a restart costs, under the time in which a hand pushes again

    struct Write {
      uint8_t bytes[3];
      uint8_t length;
    };

    void begin(uint32_t now) { nextAt_ = lastGoodAt_ = now; }

    // ---------- What to do ----------
    bool due(uint32_t now, bool intLow) const { return (int32_t)(now - nextAt_) >= 0 || (intLow && step_ == STEP_READ && settled_); }
    uint32_t lateMs(uint32_t now) const { return (int32_t)(now - nextAt_) > 0 ? now - nextAt_ : 0; }
    bool configuring() const { return step_ != STEP_READ; }

    // The next write of the configuration: the outputs before the directions, so that no pin becomes an output at another level
    Write nextWrite() const {
      switch (step_) {
        case STEP_RESET:      return {{REG_RESET, 0, 0}, 2};
        case STEP_OUTPUTS:    return {{REG_OUTPUTS, 0, 0}, 3};
        case STEP_INTERRUPTS: return pair(REG_INT_OFF, (uint16_t)~CONTACTS);   // P1 never pulls INT, and both ports are read all the same
        default:              return pair(REG_DIRECTIONS, DIRECTIONS);
      }
    }

    void written(bool ok, uint32_t now) {
      if (!ok && step_ != STEP_RESET) {   // (the chip may restart before it acknowledges its reset: the next write tells whether it is there)
        step_ = STEP_RESET;
        nextAt_ = now + RETRY_MS;
        return;
      }
      nextAt_ = now + (step_ == STEP_RESET ? RESET_WAIT_MS : step_ == STEP_DIRECTIONS ? SETTLE_MS : 0);
      settled_ = false;
      failures_ = 0;
      step_ = (Step)(step_ + 1);
    }

    // The levels, then the directions; ok: both were answered
    void read(bool ok, uint16_t levels, uint16_t directions, uint32_t now) {
      if (!ok) {
        nextAt_ = now;
        failures_++;
        if (failures_ >= FAILURES_MAX) {
          lose(now);
        }
        return;
      }
      if (directions != DIRECTIONS) {
        lose(now);
        return;
      }
      failures_ = 0;
      settled_ = true;
      nextAt_ = now + POLL_MS;
      lastGoodAt_ = now;
      known_ = true;

      const uint16_t closed = (uint16_t)~levels & CONTACTS;
      openFirst_ &= closed;   // seen open: its next closing counts
      closed_ = closed & (uint16_t)~openFirst_;
    }

    // ---------- What the loop sees ----------
    uint16_t closed() const { return closed_; }   // one bit per contact
    bool known() const { return known_; }         // read well once since the start
    bool machineOff() const { return known_ && !(closed_ & 1u << PIN_MACHINE_ON); }   // (nothing read yet: on)
    bool lost(uint32_t now) const { return (uint32_t)(now - lastGoodAt_) >= LOST_MS; }

    // The loop starts without a first reading: a steam switch found closed later is its position at power-up, not a move that starts the steaming mode
    void startedBlind() {
      if (!known_) {
        openFirst_ |= STEAM;
      }
    }

  private:
    enum Step : uint8_t { STEP_RESET, STEP_OUTPUTS, STEP_INTERRUPTS, STEP_DIRECTIONS, STEP_READ };

    static Write pair(uint8_t reg, uint16_t value) { return {{reg, (uint8_t)value, (uint8_t)(value >> 8)}, 3}; }

    void lose(uint32_t now) {
      step_ = STEP_RESET;
      nextAt_ = now;
      settled_ = false;
      openFirst_ |= BUTTONS;
      closed_ &= (uint16_t)~BUTTONS;
    }

    Step step_ = STEP_RESET;
    uint32_t nextAt_ = 0;
    uint8_t failures_ = 0;             // reads in a row without an answer
    bool settled_ = false;             // read well since it was configured: INT means a change (while the pins settle it would hurry the first read)

    uint16_t closed_ = 0;
    uint16_t openFirst_ = BUTTONS;     // these read open until they are seen open (a button held at power-up does nothing)
    bool known_ = false;
    uint32_t lastGoodAt_ = 0;
};
