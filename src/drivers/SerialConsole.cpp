// SerialConsole.cpp: see SerialConsole.h

#include "SerialConsole.h"
#include "../settings/JournalFormat.h"
#include "Perf.h"
#include "../platform/Platform.h"
#include "ConsoleOut.h"
#include <stdio.h>
#include <string.h>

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

void SerialConsole::printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples, bool weighed, bool pressure, bool pump) {
  Pieces out;
  char piece[40];   // the longest header, "CURVE #255 500 ms 180 | in ", is 27 characters
  snprintf(piece, sizeof(piece), "CURVE #%u %lu ms %u | in ", (unsigned)sequence, (unsigned long)CURVE_SAMPLE_MS, (unsigned)count);
  out.add(piece);
  for (uint8_t side = 0; side < 2; side++) {   // In, then Out, in tenths of ml
    if (side == 1) {
      out.add(" | out ");
    }
    for (uint16_t i = 0; i < count; i++) {
      snprintf(piece, sizeof(piece), "%s%u", i > 0 ? "," : "", (unsigned)samples[2 * i + side]);
      out.add(piece);
    }
  }
  const uint16_t pressures = curvePressureCount(count, pressure);
  if (pressure) {   // the pressure at the end of each sample, in tenths of bar
    out.add(" | pressure ");
    for (uint16_t i = 0; i < pressures; i++) {
      snprintf(piece, sizeof(piece), "%s%u", i > 0 ? "," : "", (unsigned)samples[2 * count + i]);
      out.add(piece);
    }
  }
  if (weighed) {   // the change of the weight during each sample, in tenths of g
    out.add(" | weight ");
    for (uint16_t i = 0; i < curveWeightCount(count); i++) {
      snprintf(piece, sizeof(piece), "%s%d", i > 0 ? "," : "", (int)(int8_t)samples[2 * count + pressures + i]);
      out.add(piece);
    }
  }
  if (pump) {   // the level of the pump at the end of each sample, in %
    const uint16_t start = (uint16_t)(2 * count + pressures + (weighed ? curveWeightCount(count) : 0));
    out.add(" | pump ");
    for (uint16_t i = 0; i < count; i++) {
      snprintf(piece, sizeof(piece), "%s%u", i > 0 ? "," : "", (unsigned)samples[start + i]);
      out.add(piece);
    }
  }
  out.send();
  consolePrintln("");
}

static void printJournal(const Journal &journal) {
  consolePrintln("JOURNAL");

  JournalEntry entry;
  char line[192];   // the longest line (test_serial_console) with the name of a profile
  uint8_t count = 0;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    platformTrace(TRACE_JOURNAL_READ);
    if (!journal.read(age, entry)) {
      continue;   // an empty slot
    }
    count++;
    formatJournalEntry(entry, line, sizeof(line));
    consolePrintln((const char *)line);
  }
  if (count == 0) {
    consolePrintln("(no extraction in the journal)");
  }

  // The curves of the last extractions (the flow In and Out...), the last one first: the chain keeps as many as fit (short ones take
  // less room). Each one comes with its own flags (weighed, pressure), stored in its record.
  static uint8_t samples[CURVE_BYTES];   // not on the stack: 900 bytes
  uint16_t samplesCount;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    platformTrace(TRACE_JOURNAL_READ);
    bool weighed = false, pressure = false, pump = false;
    if (journal.read(age, entry) && journal.readCurve(entry.sequence, samples, samplesCount, &weighed, &pressure, &pump)) {
      SerialConsole::printCurve(entry.sequence, samplesCount, samples, weighed, pressure, pump);
    }
  }

  consolePrintln("END");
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

void SerialConsole::begin() {
  Serial.begin(115200);
}

void SerialConsole::update(const Journal &journal, bool idle) {
  while (Serial.available() > 0) {
    const int command = Serial.read();
    if (collecting_) {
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
        lineReady_ = true;
        lineKind_ = kind;
        return;   // the machine answers it before the next command is read
      }
      if (length_ < sizeof(line_) - 1) {
        line_[length_++] = (char)command;
      } else {
        collecting_ = 0;   // far too long: noise, dropped
      }
    } else if (command == 's' || command == 'S') {
      platformTraceCommand(TRACE_COMMAND_SETTINGS);
      collecting_ = 's';
      length_ = 0;
    } else if (command == 'c' || command == 'C') {
      collecting_ = 'c';   // the calibration of the pressure (coffee/PressureCalibration.h)
      length_ = 0;
    } else if (command == 'w' || command == 'W') {
      collecting_ = 'w';   // no trace of this command: it comes 10 times a second
      length_ = 0;
    } else if (command == 'j' || command == 'J') {
      platformTraceCommand(TRACE_COMMAND_JOURNAL);
      consoleStart(idle);
      printJournal(journal);
    } else if (command == 'p' || command == 'P') {
      platformTraceCommand(TRACE_COMMAND_PERF);
      consoleStart(idle);
      char line[100];
      perfTakeLine(line, sizeof(line));   // the maxima start again from here
      perfAsked_ = true;
      consolePrintln((const char *)line);
    } else if (command == 'd' || command == 'D') {
      dimmerAsked_ = true;
    } else if (command == 'b' || command == 'B') {
      pressureAsked_ = true;
    } else if (command == 'e' || command == 'E') {
      encoderAsked_ = true;
    }
    // any other character (a newline after the letter, noise) is ignored
  }
}
