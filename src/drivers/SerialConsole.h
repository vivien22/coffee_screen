/*
  SerialConsole: a few one-letter commands on the USB serial line of the machine (115200 baud), so that what is inside the
  machine can be read without flashing another program. The machine says nothing by itself: it only answers a command.

    j   prints the journal of the last extractions (the text that tools/journal_view.py and tools/journal_viewer.html read: "JOURNAL",
        one line per extraction, the last one first, then one "CURVE" line per extraction that has its flow curve, "END")

    p   prints one line of the performance trace (drivers/Perf.h): the longest pass of the loop, the longest drawing and the data flash
        block operations since the last p, then a line "BOOT ..." with the causes of the last starts (settings/BootLog.h), e.g. "PERF loop max 12.3 ms | screen max 9.8 ms | flash 3 ops max 45.1 ms", then starts it again

    d   prints one line of the state of the pump dimmer (drivers/PumpDimmer.h), e.g. "DIMMER I2C ready 1 | 50 Hz 420 ms ago | level
        100 % asked 100 % | last answer 120 ms ago | operations 5310 lost 0 | bus recoveries 0 | resets 0 | silences 0"; the console
        only notes the letter (dimmerAsked()), the machine prints it

    s   the settings (settings/RemoteSettings.h), a LINE: "s" and a newline prints the list, "s <name> <value>" changes one. The
        console only collects the line (takeSettingsLine()), the machine answers it

  Only "s <name> <value>" writes anything. Use tools/journal_view.py --port COM<n> for the charts.
*/

#pragma once
#include <Arduino.h>
#include "../settings/Journal.h"

class SerialConsole {
  public:
    // Opens the serial line.
    void begin();

    // Call on every loop pass: answers the commands received since the last pass. idle: nothing runs (no pump), a long answer
    // may then keep the loop away longer than the watchdog allows.
    void update(const Journal &journal, bool idle = true);

    // True once after the letter d was received
    bool dimmerAsked() { const bool asked = dimmerAsked_; dimmerAsked_ = false; return asked; }

    // True once after the letter p was received (the machine adds its line about the restarts, settings/BootLog.h)
    bool perfAsked() { const bool asked = perfAsked_; perfAsked_ = false; return asked; }

    // The rest of a line that started with s, once its newline came ("" or " temp 93"), else 0. Given once.
    const char *takeSettingsLine() {
      if (!lineReady_) return 0;
      lineReady_ = false;
      return line_;
    }

    // Prints one curve line ("CURVE #12 500 ms 84 | in 0,5,14,20 | out 0,0,0,2", see JournalFormat.h), piece by piece: no line buffer.
    // update() calls it for each curve of the journal; it is public because the journal never gives back an empty curve (the test uses it).
    static void printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples);

  private:
    bool dimmerAsked_ = false;
    bool perfAsked_ = false;

    char line_[32];
    uint8_t length_ = 0;
    bool collecting_ = false;   // an s was received: what follows is its line, not commands
    bool lineReady_ = false;
};
