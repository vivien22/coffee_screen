// SerialConsole.cpp: see SerialConsole.h

#include "SerialConsole.h"
#include "../hw/platform/MemoryUse.h"
#include "../hw/platform/Perf.h"
#include "../hw/platform/Platform.h"
#include "../hw/platform/ConsoleOut.h"
#ifdef CRASH_TRIAL
#include "../hw/platform/CrashTrial.h"
#endif
#include "../Version.h"
#include <stdio.h>
#include <string.h>

// The version, as the ESP32 bridge looks for it in the image (src/Version.h): the answer to v prints what follows the '='
static const char FIRMWARE_VERSION_TAG[] = "COFFEE_VERSION=" FIRMWARE_VERSION;
static const size_t VERSION_TAG_HEAD = sizeof("COFFEE_VERSION=") - 1;

// The text of a curve line is gathered and sent by pieces: one write (a USB packet) per number would be thousands of them
struct Pieces {
  char text[256] = {};
  size_t length = 0;

  void add(const char *more) {
    const size_t size = strlen(more);
    if (length + size >= sizeof(text)) {
      send();
    }
    memcpy(text + length, more, size);
    length += size;
  }

  void send() {
    text[length] = '\0';
    consolePrint((const char *)text);
    length = 0;
  }
};

void SerialConsole::printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples, uint8_t flags) {
  CurveText curve;
  curve.begin(sequence, count, samples, flags);
  Pieces out;
  char piece[40];   // the longest piece, the header "CURVE #255 500 ms 180 | in ", is 27 characters
  while (curve.next(piece, sizeof(piece))) {
    out.add(piece);
  }
  out.send();
}

// ---------------------------------------------------------------- The journal, piece by piece
// The answer to j is about 40 KB: written in one go it kept the loop ~700 ms (the host reads it at its pace), far too long while the
// pump runs (the regulation every 50 ms, the weights of the scale). It is written a little in each pass instead: at most
// JOURNAL_SLICE_US, and only what the USB buffer takes at once (the loop never waits for the host). The text itself: storage/JournalText.h.
static const uint32_t JOURNAL_SLICE_US = 2000;   // per pass
// A line far too long is dropped to its newline (its tail must not be read as commands: an "o 1" in it would open the valve). Noise
// may have no newline at all, and the bridge sends j, p and v without one: nothing received for this long ends the drop too.
static const char LINE_DROPPED = '!';
static const uint32_t LINE_DROP_MS = 500;
// A gesture left without its newline is forgotten after this long: a "g start" cut in the middle must not start the pump when any newline
// comes much later. Long enough for a line typed by hand, a character at a time.
static const uint32_t GESTURE_LINE_MS = 5000;
static const uint32_t HALF_LINE_MS = 5000;   // the same for any line, where the lines of a source wait behind it

static const uint32_t JOURNAL_STALL_MS = 2000;   // nothing read by the host for this long: the rest of the journal is dropped
static SerialConsole *journalConsole = nullptr;  // the console whose journal finishJournalLine() ends

// The pieces gathered into journalOut_ (a piece that does not fit waits for the next time)
// within JOURNAL_SLICE_US: it can come back empty with the journal not over (entries without a curve), journalDone() tells
void SerialConsole::fillJournalOut() {
  journalOutLength_ = 0;
  journalOutSent_ = 0;
  const uint32_t start = micros();
  for (;;) {
    if ((uint32_t)(micros() - start) >= JOURNAL_SLICE_US) {
      return;   // the rest in the next pass
    }
    if (!piecePending_) {
      if (!journalText_.next(piece_, sizeof(piece_))) {
        return;
      }
      piecePending_ = true;
    }
    const size_t length = strlen(piece_);
    if (length == 0 && !JournalReading().ready()) {
      piecePending_ = false;
      return;   // (the ESP32: the web server uses the files. In the next pass, rather than asking until the time is over)
    }
    if (journalOutLength_ + length > sizeof(journalOut_) - 1) {
      return;
    }
    memcpy(journalOut_ + journalOutLength_, piece_, length);
    journalOutLength_ = (uint16_t)(journalOutLength_ + length);
    piecePending_ = false;
  }
}

void SerialConsole::stopJournal() {
  journalText_.stop();
  journalOutLength_ = journalOutSent_ = 0;
  piecePending_ = false;
  journalAtLineStart_ = true;
}

// One slice of the journal: what the USB takes at once, JOURNAL_SLICE_US at most
void SerialConsole::continueJournal() {
  if (!sendingJournal()) {
    return;
  }
  const uint32_t start = micros();
  bool wrote = false;
  for (;;) {
    if (journalOutSent_ == journalOutLength_) {
      fillJournalOut();
      if (journalOutLength_ == 0) {
        if (!journalDone()) {
          journalProgressAt_ = millis();   // still reading the flash: not a stalled host
        }
        break;   // all of it written, or the rest in the next pass
      }
    }
    const size_t size = consoleWriteNow(journalOut_ + journalOutSent_, (size_t)(journalOutLength_ - journalOutSent_));
    if (size == 0) {
      break;   // the host has not read yet: the rest in a later pass
    }
    journalOutSent_ = (uint16_t)(journalOutSent_ + size);
    journalAtLineStart_ = journalOut_[journalOutSent_ - 1] == '\n';
    journalProgressAt_ = millis();
    wrote = true;
    if ((uint32_t)(micros() - start) >= JOURNAL_SLICE_US) {
      break;
    }
  }
  if (wrote) {
    consoleFlush();
  } else if (sendingJournal() && (uint32_t)(millis() - journalProgressAt_) >= JOURNAL_STALL_MS) {
    stopJournal();   // the host stopped reading: the rest is dropped
  }
  platformTrace(TRACE_CONSOLE);
}

// Another answer starts (consoleStart()): the line of the journal being written is ended first (a few hundred bytes at most, with the
// limits of that answer), so that the other answer starts on a line of its own. The journal goes on after it.
void SerialConsole::finishJournalLine() {
  SerialConsole *self = journalConsole;
  if (self == nullptr) {
    return;
  }
  while (self->sendingJournal() && !self->journalAtLineStart_) {
    if (self->journalOutSent_ == self->journalOutLength_) {
      self->fillJournalOut();
      if (self->journalOutLength_ == 0) {
        if (self->journalDone()) {
          break;
        }
        continue;   // out of time on entries without a curve: the line is ended anyway
      }
    }
    uint16_t end = self->journalOutSent_;
    while (end < self->journalOutLength_ && self->journalOut_[end] != '\n') {
      end++;
    }
    const bool lineEnds = end < self->journalOutLength_;
    if (lineEnds) {
      end++;   // the newline too
    }
    const char kept = self->journalOut_[end];
    self->journalOut_[end] = '\0';
    consolePrint(self->journalOut_ + self->journalOutSent_);
    self->journalOut_[end] = kept;
    self->journalOutSent_ = end;
    self->journalAtLineStart_ = lineEnds;
    if (consoleDropped()) {
      self->stopJournal();   // the host does not read: the journal ends here
    }
  }
}

bool SerialConsole::parseWeight(const char *text, float &grams) {
  while (*text == ' ') {
    text++;
  }
  bool negative = false;
  if (*text == '-') {
    negative = true;
    text++;
  }

  // The digits before and after the dot, as whole numbers: no strtod (locale, size), nothing but these characters
  uint32_t whole = 0, fraction = 0, divisor = 1;
  uint8_t digits = 0;
  while (*text >= '0' && *text <= '9' && digits < 6) {
    whole = whole * 10 + (uint32_t)(*text++ - '0');
    digits++;
  }
  if (digits == 0) {
    return false;
  }
  if (*text == '.' || *text == ',') {
    text++;
    uint8_t decimals = 0;
    while (*text >= '0' && *text <= '9' && decimals < 3) {
      fraction = fraction * 10 + (uint32_t)(*text++ - '0');
      divisor *= 10;
      decimals++;
    }
  }
  while (*text == ' ') {
    text++;
  }
  if (*text != '\0') {
    return false;   // anything else on the line: not a weight
  }

  grams = (float)whole + (float)fraction / (float)divisor;
  if (negative) {
    grams = -grams;
  }
  return true;
}

// The hook of consoleStart() must not outlive its console (the machine has one, for ever; the tests make many)
SerialConsole::~SerialConsole() {
  if (journalConsole == this) {
    journalConsole = nullptr;
    consoleSetBeforeAnswer(nullptr);
  }
}

void SerialConsole::begin() {
  Serial.begin(115200);
}

// The lines of the source go between those of the serial line, never into one: a line half typed on the serial line makes the source wait, but not longer
// than HALF_LINE_MS, after which it is dropped (a terminal closed in the middle of a line).
int SerialConsole::nextCharacter() {
  if (source_ == nullptr) {
    return Serial.available() > 0 ? Serial.read() : -1;
  }
  if (Serial.available() <= 0 && (collecting_ || noiseBefore_) && (uint32_t)(millis() - typedAt_) >= HALF_LINE_MS) {
    collecting_ = 0;
    noiseBefore_ = false;
  }
  const int remote = source_->read(!collecting_ && !noiseBefore_);
  if (remote >= 0) {
    typedAt_ = millis();   // (its own line is half read until its newline: not to be dropped either)
    return remote;
  }
#ifdef CRASH_TRIAL
  const int typed = crashTrialRead(!collecting_ && !noiseBefore_);
  if (typed >= 0) {
    typedAt_ = millis();
  }
  return typed;
#else
  if (Serial.available() <= 0) {
    return -1;
  }
  typedAt_ = millis();
  return Serial.read();
#endif
}

void SerialConsole::update(const Journal &journal, bool idle, bool journalTurn) {
  if (journalTurn) {
    continueJournal();
  }
  if (collecting_ == LINE_DROPPED && (uint32_t)(millis() - droppedAt_) >= LINE_DROP_MS) {
    collecting_ = 0;   // the line that was dropped never ended: what comes now is something else
  }
  if (collecting_ == 'g' && (uint32_t)(millis() - droppedAt_) >= GESTURE_LINE_MS) {
    collecting_ = 0;
  }
  // (a line that the machine has not taken yet, because a turn of the line g goes on, is not written over)
  while (!lineReady_) {
    const int command = nextCharacter();
    if (command < 0) {
      break;
    }
    if (collecting_ == LINE_DROPPED) {
      if (command == '\n' || command == '\r') {
        collecting_ = 0;
        noiseBefore_ = false;
      }
      droppedAt_ = millis();
    } else if (collecting_) {
      if (command == '\n' || command == '\r') {
        line_[length_] = '\0';
        const char kind = collecting_;
        collecting_ = 0;
        noiseBefore_ = false;
        if (kind == 'w') {
          // A weight: kept for the machine, the reading goes on (they come ~10 a second, no answer is sent)
          float grams;
          if (parseWeight(line_, grams)) {
            weight_ = grams;
            weightReady_ = true;
          }
          continue;
        }
        if (kind == 'a') {
          // The battery of the scale: a whole percent, anything else on the line is noise
          float percent;
          if (parseWeight(line_, percent) && percent >= 0.0f && percent <= 100.0f && percent == (float)(uint8_t)percent) {
            battery_ = (uint8_t)percent;
            batteryReady_ = true;
          }
          continue;
        }
        lineReady_ = true;
        lineKind_ = kind;
        return;   // the machine answers it before the next command is read
      }
      if (length_ < sizeof(line_) - 1) {
        line_[length_++] = (char)command;
        if (collecting_ == 'g') {
          droppedAt_ = millis();
        }
      } else {
        collecting_ = LINE_DROPPED;   // far too long: noise, dropped with what follows up to its newline
        droppedAt_ = millis();
      }
    } else if (command == 's' || command == 'S') {
      platformTraceCommand(TRACE_COMMAND_SETTINGS);
      collecting_ = 's';
      length_ = 0;
    } else if (command == 'c' || command == 'C') {
      collecting_ = 'c';   // the calibration of the pressure (pump/PressureCalibration.h)
      length_ = 0;
    } else if (command == 'o' || command == 'O') {
      collecting_ = 'o';   // the valve by hand (" 1" open, " 0" close), taken by takeValveLine()
      length_ = 0;
    } else if (command == 't' || command == 'T') {
      collecting_ = 't';   // the trace of the boiler, taken by takeTraceLine()
      length_ = 0;
    } else if (command == 'g' || command == 'G') {
      collecting_ = 'g';   // a gesture, taken by takeGestureLine()
      droppedAt_ = millis();
      length_ = 0;
      if (noiseBefore_) {
        line_[length_++] = '?';   // the middle of something else: no gesture reads so
      }
    } else if (command == 'w' || command == 'W') {
      collecting_ = 'w';   // no trace of this command: it comes 10 times a second
      length_ = 0;
    } else if (command == 'a' || command == 'A') {
      collecting_ = 'a';
      length_ = 0;
    } else if (command == 'j' || command == 'J') {
      platformTraceCommand(TRACE_COMMAND_JOURNAL);
      if (!sendingJournal()) {   // (a j while one is being sent: that one goes on)
        journalText_.begin(journal);
        journalConsole = this;
        consoleSetBeforeAnswer(&SerialConsole::finishJournalLine);
        journalAtLineStart_ = true;
        piecePending_ = false;
        journalOutLength_ = journalOutSent_ = 0;
        journalProgressAt_ = millis();
        if (journalTurn) {
          continueJournal();   // the first slice at once (else in the next pass)
        }
      }
    } else if (command == 'p' || command == 'P') {
      platformTraceCommand(TRACE_COMMAND_PERF);
      consoleStart(idle);
      char line[400];   // one buffer for the three lines: this answer is itself deep in the stack
      perfTakeLine(line, sizeof(line));   // the maxima start again from here
      perfAsked_ = true;
      consolePrintln((const char *)line);
      perfTakeTaskLine(line, sizeof(line));   // the longest time of each task of a pass
      consolePrintln((const char *)line);
      if (memoryLine(line, sizeof(line), platformMemoryUse()) > 0) {
        consolePrintln((const char *)line);
      }
    } else if (command == 'v' || command == 'V') {
      consoleStart(idle);
      consolePrint("VERSION ");
      consolePrintln(FIRMWARE_VERSION_TAG + VERSION_TAG_HEAD);
      // On a line of its own: the bridge compares the VERSION line with the version it built. millis() starts again after 49 days.
      const unsigned long seconds = millis() / 1000UL;
      char uptime[56];
      snprintf(uptime, sizeof(uptime), "UPTIME %lu d %lu h %lu min %lu s (%lu s)", seconds / 86400UL, seconds / 3600UL % 24UL,
               seconds / 60UL % 60UL, seconds % 60UL, seconds);
      consolePrintln((const char *)uptime);
    } else if (command == 'd' || command == 'D') {
      dimmerAsked_ = true;
    } else if (command == 'l' || command == 'L') {
      waterAsked_ = true;
    } else if (command == 'b' || command == 'B') {
      pressureAsked_ = true;
    } else if (command == 'e' || command == 'E') {
      encoderAsked_ = true;
    } else if (command == 'h' || command == 'H') {
      heatAsked_ = true;
    } else {
      noiseBefore_ = command != '\n' && command != '\r';   // any other character is ignored: a newline after the letter, or noise
    }
  }
}
