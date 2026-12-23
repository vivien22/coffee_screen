// SerialConsole.cpp: see SerialConsole.h

#include "SerialConsole.h"
#include "../core/storage/JournalFormat.h"
#include "../hw/platform/Perf.h"
#include "../hw/platform/Platform.h"
#include "../hw/platform/ConsoleOut.h"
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

#ifdef ARDUINO_STUB
static const char NEWLINE[] = "\n";     // as consolePrintln()
#else
static const char NEWLINE[] = "\r\n";
#endif

// The sections of a CURVE line, in their order
enum CurveSection : uint8_t {
  CURVE_HEADER, CURVE_IN, CURVE_OUT_LABEL, CURVE_OUT, CURVE_PRESSURE_LABEL, CURVE_PRESSURE, CURVE_WEIGHT_LABEL, CURVE_WEIGHT,
  CURVE_PUMP_LABEL, CURVE_PUMP, CURVE_SETPOINT_LABEL, CURVE_SETPOINT,
  CURVE_TEMP_LABEL, CURVE_TEMP, CURVE_HEAT_LABEL, CURVE_HEAT, CURVE_NEWLINE, CURVE_OVER
};

void CurveText::begin(uint8_t sequence, uint16_t count, const uint8_t *samples, bool weighed, bool pressure, bool pump, bool setpoint, bool heat) {
  sequence_ = sequence;
  count_ = count;
  samples_ = samples;
  weighed_ = weighed;
  pressure_ = pressure;
  pump_ = pump;
  setpoint_ = setpoint;
  heat_ = heat;
  section_ = CURVE_HEADER;
  index_ = 0;
}

// "CURVE #12 500 ms 5 | in 0,32,... | out 0,4,... [| pressure ...] [| weight ...] [| pump ...] [| setpoint ...] [| temp ... | heat ...]" and the newline. The numbers: In and
// Out in tenths of ml, the pressure at the end of each sample in tenths of bar, the change of the weight during each sample in tenths
// of g, the level of the pump at the end of each sample in %, the setpoint of the pressure at the end of each sample in tenths of bar, the
// temperature at the end of each sample in TENTHS of C (0 = no reading), the power asked of the heater in %.
bool CurveText::next(char *piece, size_t size) {
  const uint16_t pressures = curvePressureCount(count_, pressure_);
  const uint16_t weights = weighed_ ? curveWeightCount(count_) : 0;
  for (;;) {
    switch (section_) {
      case CURVE_HEADER:
        snprintf(piece, size, "CURVE #%u %lu ms %u | in ", (unsigned)sequence_, (unsigned long)CURVE_SAMPLE_MS, (unsigned)count_);
        section_ = CURVE_IN;
        index_ = 0;
        return true;
      case CURVE_IN:
      case CURVE_OUT:
        if (index_ < count_) {
          const uint8_t side = section_ == CURVE_IN ? 0 : 1;
          snprintf(piece, size, "%s%u", index_ > 0 ? "," : "", (unsigned)samples_[2 * index_ + side]);
          index_++;
          return true;
        }
        section_ = section_ == CURVE_IN ? CURVE_OUT_LABEL : CURVE_PRESSURE_LABEL;
        break;
      case CURVE_OUT_LABEL:
        snprintf(piece, size, " | out ");
        section_ = CURVE_OUT;
        index_ = 0;
        return true;
      case CURVE_PRESSURE_LABEL:
        section_ = pressure_ ? CURVE_PRESSURE : CURVE_WEIGHT_LABEL;
        index_ = 0;
        if (pressure_) {
          snprintf(piece, size, " | pressure ");
          return true;
        }
        break;
      case CURVE_PRESSURE:
        if (index_ < pressures) {
          snprintf(piece, size, "%s%u", index_ > 0 ? "," : "", (unsigned)samples_[2 * count_ + index_]);
          index_++;
          return true;
        }
        section_ = CURVE_WEIGHT_LABEL;
        break;
      case CURVE_WEIGHT_LABEL:
        section_ = weighed_ ? CURVE_WEIGHT : CURVE_PUMP_LABEL;
        index_ = 0;
        if (weighed_) {
          snprintf(piece, size, " | weight ");
          return true;
        }
        break;
      case CURVE_WEIGHT:
        if (index_ < weights) {
          snprintf(piece, size, "%s%d", index_ > 0 ? "," : "", (int)(int8_t)samples_[2 * count_ + pressures + index_]);
          index_++;
          return true;
        }
        section_ = CURVE_PUMP_LABEL;
        break;
      case CURVE_PUMP_LABEL:
        section_ = pump_ ? CURVE_PUMP : CURVE_SETPOINT_LABEL;
        index_ = 0;
        if (pump_) {
          snprintf(piece, size, " | pump ");
          return true;
        }
        break;
      case CURVE_PUMP:
        if (index_ < count_) {
          snprintf(piece, size, "%s%u", index_ > 0 ? "," : "", (unsigned)samples_[2 * count_ + pressures + weights + index_]);
          index_++;
          return true;
        }
        section_ = CURVE_SETPOINT_LABEL;
        break;
      case CURVE_SETPOINT_LABEL:
        section_ = setpoint_ ? CURVE_SETPOINT : CURVE_TEMP_LABEL;
        index_ = 0;
        if (setpoint_) {
          snprintf(piece, size, " | setpoint ");
          return true;
        }
        break;
      case CURVE_SETPOINT:
        if (index_ < count_) {
          snprintf(piece, size, "%s%u", index_ > 0 ? "," : "", (unsigned)samples_[2 * count_ + pressures + weights + (pump_ ? count_ : 0) + index_]);
          index_++;
          return true;
        }
        section_ = CURVE_TEMP_LABEL;
        break;
      case CURVE_TEMP_LABEL:
        section_ = heat_ ? CURVE_TEMP : CURVE_NEWLINE;
        index_ = 0;
        if (heat_) {
          snprintf(piece, size, " | temp ");
          return true;
        }
        break;
      case CURVE_TEMP:
      case CURVE_HEAT:
        if (index_ < count_) {
          const uint16_t start = curveDataBytes(count_, weighed_, pressure_, pump_, setpoint_);
          unsigned value = samples_[start + (section_ == CURVE_HEAT ? count_ : 0) + index_];
          if (section_ == CURVE_TEMP && value != 0) {
            value = CURVE_TEMPERATURE_ZERO_C * 10 + value * 5;   // half degrees from 20 C, printed in tenths
          }
          snprintf(piece, size, "%s%u", index_ > 0 ? "," : "", value);
          index_++;
          return true;
        }
        section_ = section_ == CURVE_TEMP ? CURVE_HEAT_LABEL : CURVE_NEWLINE;
        break;
      case CURVE_HEAT_LABEL:
        snprintf(piece, size, " | heat ");
        section_ = CURVE_HEAT;
        index_ = 0;
        return true;
      case CURVE_NEWLINE:
        snprintf(piece, size, "%s", NEWLINE);
        section_ = CURVE_OVER;
        return true;
      default:
        return false;
    }
  }
}

void SerialConsole::printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples, bool weighed, bool pressure, bool pump, bool setpoint,
                               bool heat) {
  CurveText curve;
  curve.begin(sequence, count, samples, weighed, pressure, pump, setpoint, heat);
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
// JOURNAL_SLICE_US, and only what the USB buffer takes at once (the loop never waits for the host). The text is the same.
static const uint32_t JOURNAL_SLICE_US = 2000;   // per pass
// A line far too long is dropped to its newline (its tail must not be read as commands: an "o 1" in it would open the valve). Noise
// may have no newline at all, and the bridge sends j, p and v without one: nothing received for this long ends the drop too.
static const char LINE_DROPPED = '!';
static const uint32_t LINE_DROP_MS = 500;

static const uint32_t JOURNAL_STALL_MS = 2000;   // nothing read by the host for this long: the rest of the journal is dropped
static uint8_t curveSamples[CURVE_BYTES];        // the curve being written (not on the stack: 900 bytes)
static SerialConsole *journalConsole = nullptr;  // the console whose journal finishJournalLine() ends

// The next piece of the journal: "JOURNAL", each entry, the curves piece by piece, "END" (each line with its newline); false at the end
// The entry that had this age when the journal was asked. The journal is sent over many passes, and an extraction that ends meanwhile
// adds its line: every age then moves by one, and reading by the age of now would send an extraction twice and skip another. The line
// added is not sent: NEWSHOT follows it, and the host asks for the journal again.
bool SerialConsole::readAsAsked(uint8_t age, JournalEntry &entry) const {
  JournalEntry newest;
  if (!journalHadEntries_ || !journal_->read(0, newest)) {
    return false;
  }
  const uint16_t now = (uint16_t)(age + (uint8_t)(newest.sequence - journalNewest_));   // (the numbers wrap around: the difference does not)
  return now < JOURNAL_COUNT && journal_->read((uint8_t)now, entry);
}

bool SerialConsole::nextJournalPiece(char *piece, size_t size) {
  for (;;) {
    switch (journalPhase_) {
      case JOURNAL_HEADER:
        snprintf(piece, size, "JOURNAL%s", NEWLINE);
        journalPhase_ = JOURNAL_ENTRIES;
        journalAge_ = 0;
        journalCount_ = 0;
        {
          JournalEntry newest;
          journalHadEntries_ = journal_->read(0, newest);
          journalNewest_ = newest.sequence;
        }
        return true;
      case JOURNAL_ENTRIES:
        while (journalAge_ < JOURNAL_COUNT) {
          JournalEntry entry;
          platformTrace(TRACE_JOURNAL_READ);
          if (readAsAsked(journalAge_++, entry)) {   // (an empty slot: skipped)
            journalCount_++;
            formatJournalEntry(entry, piece, size - sizeof(NEWLINE));
            strcat(piece, NEWLINE);
            return true;
          }
        }
        journalPhase_ = JOURNAL_CURVES;
        journalAge_ = 0;
        curveActive_ = false;
        if (journalCount_ == 0) {
          snprintf(piece, size, "(no extraction in the journal)%s", NEWLINE);
          return true;
        }
        break;
      case JOURNAL_CURVES:
        // The curves of the last extractions, the last one first: the chain keeps as many as fit. Each one comes with its own flags
        // (weighed, pressure, pump), stored in its record.
        if (curveActive_ && curve_.next(piece, size)) {
          return true;
        }
        curveActive_ = false;
        if (journalAge_ < JOURNAL_COUNT) {
          // ONE search of the chain per piece: an entry without a curve walks the whole chain in the data flash, and 30 of them in
          // one pass kept the loop 225 ms. Such an entry gives an empty piece, the next pass goes on (fillJournalOut() counts the time).
          JournalEntry entry;
          uint16_t count = 0;
          bool weighed = false, pressure = false, pump = false, setpoint = false, heat = false;
          platformTrace(TRACE_JOURNAL_READ);
          if (readAsAsked(journalAge_, entry) && journal_->readCurve(entry.sequence, curveSamples, count, &weighed, &pressure, &pump, &setpoint, &heat)) {
            curve_.begin(entry.sequence, count, curveSamples, weighed, pressure, pump, setpoint, heat);
            curveActive_ = true;
          }
          journalAge_++;
          if (!curveActive_) {
            piece[0] = '\0';
            return true;
          }
          break;
        }
        journalPhase_ = JOURNAL_END;
        break;
      case JOURNAL_END:
        snprintf(piece, size, "END%s", NEWLINE);
        journalPhase_ = JOURNAL_DONE;
        return true;
      default:
        return false;
    }
  }
}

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
      if (!nextJournalPiece(piece_, sizeof(piece_))) {
        return;
      }
      piecePending_ = true;
    }
    const size_t length = strlen(piece_);
    if (journalOutLength_ + length > sizeof(journalOut_) - 1) {
      return;
    }
    memcpy(journalOut_ + journalOutLength_, piece_, length);
    journalOutLength_ = (uint16_t)(journalOutLength_ + length);
    piecePending_ = false;
  }
}

void SerialConsole::stopJournal() {
  journalPhase_ = JOURNAL_DONE;
  journalOutLength_ = journalOutSent_ = 0;
  curveActive_ = false;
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
    platformTrace(TRACE_USB_ROOM);
    const int room = Serial.availableForWrite();
    if (room <= 0) {
      break;   // the host has not read yet: the rest in a later pass
    }
    const size_t left = (size_t)(journalOutLength_ - journalOutSent_);
    const size_t size = (size_t)room < left ? (size_t)room : left;
    platformTrace(TRACE_USB_WRITE);
    Serial.write((const uint8_t *)journalOut_ + journalOutSent_, size);
    journalOutSent_ = (uint16_t)(journalOutSent_ + size);
    journalAtLineStart_ = journalOut_[journalOutSent_ - 1] == '\n';
    journalProgressAt_ = millis();
    wrote = true;
    if ((uint32_t)(micros() - start) >= JOURNAL_SLICE_US) {
      break;
    }
  }
  if (wrote) {
    platformTrace(TRACE_USB_FLUSH);
    Serial.flush();   // sends what is in the buffer, does not wait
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

void SerialConsole::update(const Journal &journal, bool idle, bool journalTurn) {
  if (journalTurn) {
    continueJournal();
  }
  if (collecting_ == LINE_DROPPED && (uint32_t)(millis() - droppedAt_) >= LINE_DROP_MS) {
    collecting_ = 0;   // the line that was dropped never ended: what comes now is something else
  }
  while (Serial.available() > 0) {
    const int command = Serial.read();
    if (collecting_ == LINE_DROPPED) {
      if (command == '\n' || command == '\r') {
        collecting_ = 0;
      }
      droppedAt_ = millis();
    } else if (collecting_) {
      if (command == '\n' || command == '\r') {
        line_[length_] = '\0';
        const char kind = collecting_;
        collecting_ = 0;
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
    } else if (command == 'w' || command == 'W') {
      collecting_ = 'w';   // no trace of this command: it comes 10 times a second
      length_ = 0;
    } else if (command == 'a' || command == 'A') {
      collecting_ = 'a';
      length_ = 0;
    } else if (command == 'j' || command == 'J') {
      platformTraceCommand(TRACE_COMMAND_JOURNAL);
      if (!sendingJournal()) {   // (a j while one is being sent: that one goes on)
        journal_ = &journal;
        journalConsole = this;
        consoleSetBeforeAnswer(&SerialConsole::finishJournalLine);
        journalPhase_ = JOURNAL_HEADER;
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
      char line[260];
      perfTakeLine(line, sizeof(line));   // the maxima start again from here
      perfAsked_ = true;
      consolePrintln((const char *)line);
      char tasks[400];
      perfTakeTaskLine(tasks, sizeof(tasks));   // the longest time of each task of a pass
      consolePrintln((const char *)tasks);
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
    }
    // any other character (a newline after the letter, noise) is ignored
  }
}
