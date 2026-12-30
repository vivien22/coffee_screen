/*
  SerialConsole: a few one-letter commands on the USB serial line of the machine (115200 baud), so that what is inside the
  machine can be read without flashing another program. It answers a command; by itself the machine only says TARE, NEWSHOT, HELD FLOW,
  the "CAL ..." of a calibration that runs and, during an extraction, its samples "S ...", and with t 1 the steps of the boiler "T ..."
  (ConsoleEvents.h), never inside another answer.

    j   prints the journal of the last extractions (the text that tools/journal/journal_view.py and web/journal_viewer.html read: "JOURNAL",
        one line per extraction, the last one first, then one "CURVE" line per extraction that has its flow curve, "END")

    p   prints one line of the performance trace (platform/Perf.h): the longest pass of the loop, the longest drawing and the data flash
        block operations since the last p, then a line "BOOT ..." with the causes of the last starts (storage/BootLog.h), e.g. "PERF loop max 12.3 ms | screen max 9.8 ms | flash 3 ops max 45.1 ms", then starts it again

    v   prints the version of the firmware (src/Version.h), e.g. "VERSION 2fa2b4e+dirty 2026-12-09 18:42"; the ESP32 bridge asks it when
        the machine connects, then the time since the R4 started, e.g. "UPTIME 0 d 3 h 12 min 5 s (11525 s)"

    o   the valve by hand: "o 1" opens it, "o 0" closes it (only at rest, the pump off); the machine answers "VALVE open|closed|refused"

    t   the trace of the regulator of the boiler, a LINE: "t 1" turns it on, "t 0" off, "t" alone says what it is; the machine answers "TRACE on|off", or
        "ERR ..." for anything else. On: a line "T ..." for each step of the regulator, 4 per second, whatever the machine does (ConsoleEvents.h).
        Off after a restart, never written. It only reads: accepted at any time, during an extraction too

    d   prints one line of the state of the pump dimmer (drivers/PumpDimmer.h), e.g. "DIMMER I2C ready 1 | 50 Hz 420 ms ago | level
        100 % asked 100 % | last answer 120 ms ago | operations 5310 lost 0 | bus recoveries 0 | resets 0 | silences 0"; the console
        only notes the letter (dimmerAsked()), the machine prints it

    l   prints one line of the water level of the tank (drivers/WaterLevel.h), e.g. "WATER sensor 1 | level 72 % | distance 106 mm, last
        107 mm | readings 310 lost 0" (-1: not known; sensor 0: none was detected), and on the ESP32 how it is read; the console only notes the letter
        (waterAsked()), the machine prints it

    h   prints "HEAT <degrees C at the grouphead> <boiler 0/1>" ("-" without a valid temperature), for the button of the home page
        of the app; the console only notes the letter (heatAsked()), the machine prints it

    b   prints one line of the pressure transducer (drivers/PressureSensor.h): filtered pressure and rate, the last window of 20 ms
        (its ratio of the 5 V and its voltage), the min / max since the last b, the zero, the windows taken and lost, the faults, the stored pressure of the OPV;
        the console only notes the letter (pressureAsked()), the machine prints it

    e   prints one line of the filters of the encoder push (drivers/CJMCU111.h), e.g. "ENCODER pushes 3 | rejected after turn 12 |
        rejected gb 5 | holds refused 2": short pushes accepted, pushes rejected for starting less than ENCODER_PUSH_AFTER_TURN_MS after a
        turn, pushes cancelled by a move of Gb, presses of 30 ms or more that could not become a hold (no arc, no long push) because the
        knob was turning just before, since the last e; then starts the counters again. The console only notes the letter (encoderAsked()),
        the machine prints it

    c   the calibration of the pressure (pump/PressureCalibration.h), a LINE, only at rest: "c zero" takes the zero of the transducer
        (written to the data flash), "c opv [count] [save]", "c filter [level]" and "c flow [level] [scale|open]" RUN THE PUMP, the valve closed, "c stop" (or a button) stops them.
        count: that many measurements of the OPV in a row, then their mean, min and max.
        "save": the mean is also written to the data flash, once every measurement is complete.
        "scale": the return hose of the OPV is in a container on the scale, the water is weighed too.
        "open": the valve OPEN instead, no portafilter, the container on the scale under the grouphead.
        The console only collects the line, the machine answers with lines "CAL ..."

    g   a gesture of the user (ConsoleCommands.h), a LINE: "g start", "g stop", "g flush", "g warm", "g defaults", "g turn <-20..20>", "g push", "g long",
        "g steam 1|0". It RUNS THE PUMP: only an exact line acts, that began at the start of a line and did not stay unfinished for
        GESTURE_LINE_MS. The console only collects it (takeGestureLine()), the machine answers "OK ..." or "ERR ..."

    s   the settings (console/RemoteSettings.h), a LINE: "s" and a newline prints the list, "s <name> <value>" changes one,
        "s @<slot> defaults 1" puts those of a profile back to their defaults.
        The console only collects the line (takeSettingsLine()), the machine answers it

    w   a weight of the Bluetooth scale, a LINE: "w 36.4" (grams, a dot or a comma, may be negative). The phone app sends one for
        every weight the scale gives (~10 a second); the console only reads it (takeWeight()), the machine gives it to
        volume/Scale.h. The machine NEVER answers it: a host that stops reading can not block the USB write (see ConsoleOut.h).

    a   the battery of the scale, a LINE: "a 80" (percent, 0 to 100). The ESP32 bridge sends it once when the scale is there, before
        its first weight (takeBattery()); the machine shows it for SCALE_BATTERY_SHOW_MS. Never answered, as w

  "s <name> <value>", "c zero" and "c opv [count] save" write to the data flash; "o" moves the valve; "c opv", "c filter", "c flow" and "g" run the pump. The other
  letters only read. Use tools/journal/journal_view.py --port COM<n> for the charts.
*/

#pragma once
#include <Arduino.h>
#include "../common/model/ConsoleSource.h"
#include "../core/storage/Journal.h"
#include "../core/storage/JournalText.h"

class SerialConsole {
  public:
    ~SerialConsole();

    // Opens the serial line.
    void begin();

    // Another way in for the lines (the network of the ESP32); none on the R4
    void setSource(ConsoleSource *source) { source_ = source; }

    // Call on every loop pass: answers the commands received since the last pass. idle: nothing runs (no pump), a long answer
    // may then keep the loop away longer than the watchdog allows. The journal (j) is the exception: it is sent piece by piece, a
    // little in each pass and never waiting for the USB (see continueJournal() in SerialConsole.cpp).
    // journalTurn: the journal may go on in this pass (CoffeeMachine gives it every other pass, the screen draws in the others)
    void update(const Journal &journal, bool idle = true, bool journalTurn = true);

    // A journal is being sent (not all of it written yet)
    bool sendingJournal() const { return !journalDone() || journalOutSent_ < journalOutLength_; }

    // True once after the letter d was received
    bool dimmerAsked() { const bool asked = dimmerAsked_; dimmerAsked_ = false; return asked; }

    // True once after the letter l was received
    bool waterAsked() { const bool asked = waterAsked_; waterAsked_ = false; return asked; }

    // True once after the letter b was received
    bool pressureAsked() { const bool asked = pressureAsked_; pressureAsked_ = false; return asked; }

    // True once after the letter e was received
    bool heatAsked() { const bool asked = heatAsked_; heatAsked_ = false; return asked; }
    bool encoderAsked() { const bool asked = encoderAsked_; encoderAsked_ = false; return asked; }

    // True once after the letter p was received (the machine adds its line about the restarts, storage/BootLog.h)
    bool perfAsked() { const bool asked = perfAsked_; perfAsked_ = false; return asked; }

    // The rest of a line that started with s, once its newline came ("" or " temp 93"), else 0. Given once.
    const char *takeSettingsLine() {
      if (!lineReady_ || lineKind_ != 's') return 0;
      lineReady_ = false;
      return line_;
    }

    // The same for a line that started with c: the calibration of the pressure (" zero", " opv", " filter 80", " stop")
    const char *takeCalibrationLine() {
      if (!lineReady_ || lineKind_ != 'c') return 0;
      lineReady_ = false;
      return line_;
    }

    // The same for a line that started with o: the valve by hand (" 1" / " open", " 0" / " close")
    const char *takeValveLine() {
      if (!lineReady_ || lineKind_ != 'o') return 0;
      lineReady_ = false;
      return line_;
    }

    // The same for a line that started with t: the trace of the boiler (" 1", " 0", "")
    const char *takeTraceLine() {
      if (!lineReady_ || lineKind_ != 't') return 0;
      lineReady_ = false;
      return line_;
    }

    // The same for a line that started with g: a gesture (" start", " turn -3"). One that did not begin at the start of a line (noise before
    // it) starts with '?' instead of its space: it is answered as an error, never made
    const char *takeGestureLine() {
      if (!lineReady_ || lineKind_ != 'g') return 0;
      lineReady_ = false;
      return line_;
    }

    // True once for each weight line received ("w 36.4"), the last one when several came since the previous call: its grams
    bool takeWeight(float &grams) {
      if (!weightReady_) return false;
      weightReady_ = false;
      grams = weight_;
      return true;
    }

    // True once for each battery line received ("a 80"): its percent
    bool takeBattery(uint8_t &percent) {
      if (!batteryReady_) return false;
      batteryReady_ = false;
      percent = battery_;
      return true;
    }

    // The number of a weight line: an optional minus, digits, an optional dot or comma and digits; spaces around. False for
    // anything else (noise, an empty line). Public for the test.
    static bool parseWeight(const char *text, float &grams);

    // Prints one curve line ("CURVE #12 500 ms 84 | in 0,5,14,20 | out 0,0,0,2", see JournalFormat.h), piece by piece: no line buffer.
    // Used by the test only (the journal itself is sent by pieces, with the same CurveText): it gives the whole text of a curve at once.
    static void printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples, uint8_t flags = 0);

  private:
    bool dimmerAsked_ = false;
    bool waterAsked_ = false;
    bool pressureAsked_ = false;
    bool encoderAsked_ = false;
    bool heatAsked_ = false;
    bool perfAsked_ = false;

    int nextCharacter();        // of the serial line, or of the source; -1: none
    ConsoleSource *source_ = nullptr;
    uint32_t typedAt_ = 0;      // the last character of the serial line, kept when there is a source: a line left half typed must not hold it for ever

    char line_[32] = {};
    uint8_t length_ = 0;
    char collecting_ = 0;       // the letter of a line (s, c, o, t, g, w, a) was received: what follows is its line, not commands (0: commands;
                                // LINE_DROPPED: a line far too long, ignored up to its newline)
    uint32_t droppedAt_ = 0;    // the last character of a dropped line, or of a gesture (their end is not waited for ever)
    bool noiseBefore_ = false;  // characters that are no command were read since the last newline: no gesture may follow them
    bool lineReady_ = false;
    char lineKind_ = 0;         // the letter that started the line ready (s, c, o, t or g)

    float weight_ = 0.0f;       // the last weight line (see takeWeight())
    bool weightReady_ = false;
    uint8_t battery_ = 0;       // the last battery line (see takeBattery())
    bool batteryReady_ = false;

    // ----- The journal, sent piece by piece (asked by the user 2026-12-09: in one go it kept the loop ~700 ms) -----
    void continueJournal();
    void fillJournalOut();
    bool journalDone() const { return journalText_.over() && !piecePending_; }   // every piece made and taken
    void stopJournal();
    static void finishJournalLine();   // the hook of ConsoleOut: the line of the journal being written ends before another answer

    JournalText journalText_;     // makes the text (storage/JournalText.h), a piece at a time
    char journalOut_[257] = {};   // the text gathered for the USB (one write per packet, not one per number), and its end
    uint16_t journalOutLength_ = 0;
    uint16_t journalOutSent_ = 0;
    char piece_[JournalText::PIECE_SIZE] = {};   // the next piece, when it did not fit in journalOut_
    bool piecePending_ = false;
    bool journalAtLineStart_ = true;
    uint32_t journalProgressAt_ = 0;
};
