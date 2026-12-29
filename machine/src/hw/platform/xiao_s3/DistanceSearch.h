/*
  DistanceSearch: which of two transports the ultrasonic sensor of the tank answers to. It has their ask() and take(), and is used as one of them.

  The mode of the sensor is a resistor soldered on its module, and each mode has its connector: nothing has to be set, the wiring is the setting. The two connectors
  share no pin, so one transport can be tried without disturbing the other.

  Until a distance has come, the measurements go to the two in turn: this finds a module that is slow to start, or plugged later. The one that gave a distance is
  kept, whatever single measurements fail. After SILENT_MAX failures in a row the search starts again, for a sensor moved to the other connector.

  take() goes to the transport that was asked last: a distance is never read from the other one.

  Pure logic (no Arduino): test/test_xiao_distance.cpp.
*/

#pragma once
#include <stdint.h>

template <class First, class Second>
class DistanceSearch {
  public:
    // 20 s of measurements. Well over the 3 failures after which the level is unknown (WATER_LEVEL_LOST), so that some bad echoes do not start a search; and a
    // search costs little to a sensor that is still there: one measurement out of two.
    static const uint8_t SILENT_MAX = 10;

    enum Mode : uint8_t { SEARCHING, FIRST, SECOND };
    Mode mode() const { return !found_ ? SEARCHING : onSecond_ ? SECOND : FIRST; }

    bool ask() {
      if (!found_) {
        onSecond_ = !onSecond_;
      }
      return heard(onSecond_ ? Second::ask() : First::ask());
    }

    bool take(uint32_t &mm) {
      const bool measured = heard(onSecond_ ? Second::take(mm) : First::take(mm));
      if (measured) {
        found_ = true;
        silent_ = 0;
      }
      return measured;
    }

  private:
    // An order that is acknowledged is no failure yet, but does not end a silence either: only a distance does. (found_ is still false during a search.)
    bool heard(bool answered) {
      if (!answered && found_ && ++silent_ >= SILENT_MAX) {
        found_ = false;
      }
      return answered;
    }

    bool found_ = false;
    bool onSecond_ = true;   // so that the first measurement goes to First
    uint8_t silent_ = 0;     // failures in a row, once found
};
