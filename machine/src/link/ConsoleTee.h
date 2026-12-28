/*
  ConsoleTee: where the console says everything on the ESP32: the USB port as before, and the ring the web server reads.

  The ring always has room. The USB port has room as long as its reader follows; one that stalls is waited for STALL_MS at most, then left behind (its text
  is lost, as on a budget that is spent) until it reads again: a forgotten terminal must not hold back what the network is told, nor the loop.
  No Arduino here but the clock: test/test_link_console.cpp.
*/

#pragma once
#include <Arduino.h>
#include "../hw/platform/ConsoleOut.h"
#include "ConsoleRing.h"

class ConsoleTee : public ConsoleDestination {
  public:
    static const uint32_t STALL_MS = 50;   // half of what a pass may wait while the pump runs (CONSOLE_PASS_BUSY_MS)

    ConsoleTee(ConsoleDestination &usb, ConsoleRing &ring) : usb_(usb), ring_(ring) {}

    int room() override {
      const int room = usb_.room();
      if (room > 0) {
        full_ = false;
        return room;
      }
      if (!full_) {
        full_ = true;
        since_ = millis();
      }
      return stalled() ? ROOM_ALONE : 0;
    }

    void write(const uint8_t *text, size_t size) override {
      ring_.write(text, size);
      if (!full_) {
        usb_.write(text, size);
      }
    }

    void flush() override { usb_.flush(); }

  private:
    static const int ROOM_ALONE = 1024;   // more than any line

    bool stalled() const { return (uint32_t)(millis() - since_) >= STALL_MS; }

    ConsoleDestination &usb_;
    ConsoleRing &ring_;
    bool full_ = false;      // no room at the last question, since since_
    uint32_t since_ = 0;
};
