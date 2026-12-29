/*
  CrashTrial: the trial build of the ESP32 (env xiao_s3_crash, flag CRASH_TRIAL), to prove on the bench, on LEDs, that a crash and a blocked loop put the
  three SSRs off. IN NO OTHER BUILD: xiao_s3 and nano_r4 hold none of it (tools/check.sh looks into their images).

    x crash   the program stops at once (abort())
    x block   the main loop never comes back: the watchdog of the tasks ends it, WATCHDOG_MS rounded up, 6 s
    x bus     one transaction of the I2C bus gets no interrupt: the loop wakes its task (xiao_s3/BusWatch.h), nothing stops. No crash: any time

  Typed on the USB port only: a line of the network does not pass here. The first two are refused unless the pump, the heater and the valve are ON: with one of
  them off already, nothing would be proven for it. The two others that could block need no line: an i2c task stuck for good is under the same watchdog and ends
  in the same panic, and the loop sees its silence before (the contacts are lost); the tasks of the network drive no output.

  This build says it: its version ends with CRASH-TEST (Version.h), and a line comes on the console every 10 s.
  The word read is pure logic: test/test_xiao_platform.cpp. The faults themselves can only be tried on a board.
*/

#pragma once
#include <stdint.h>
#include <string.h>

class CrashTrialLine {
  public:
    enum Word { NOTHING, CRASH, BLOCK, BUS, UNKNOWN };

    // A character of the USB port. true: it belongs to a line x, the console must not see it (its letters are commands: the c of "crash"). lineStart: the
    // console is between two lines. `word`: what the line asked, once it is whole
    bool take(int character, bool lineStart, uint32_t now, Word &word) {
      word = NOTHING;
      if (open_ && now - lastAt_ >= FORGET_MS) {
        open_ = false;   // never ended
      }
      if (!open_) {
        if (!lineStart || character != 'x') {
          return false;
        }
        open_ = true;
        length_ = 0;
        lastAt_ = now;
        return true;
      }
      lastAt_ = now;
      if (character != '\n' && character != '\r') {
        if (length_ < sizeof(text_) - 1) {
          text_[length_++] = (char)character;
        }
        return true;
      }
      open_ = false;
      text_[length_] = '\0';
      word = strcmp(text_, " crash") == 0 ? CRASH : strcmp(text_, " block") == 0 ? BLOCK : strcmp(text_, " bus") == 0 ? BUS : UNKNOWN;
      return true;
    }

  private:
    static const uint32_t FORGET_MS = 5000;
    char text_[12] = "";   // longer than the words: a longer line is none of them
    size_t length_ = 0;
    uint32_t lastAt_ = 0;
    bool open_ = false;
};

// The next character of the USB port for the console, -1 if there is none; the lines x are taken out and done
int crashTrialRead(bool lineStart);
