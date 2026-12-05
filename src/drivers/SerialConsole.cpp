// SerialConsole.cpp: see SerialConsole.h

#include "SerialConsole.h"
#include "../settings/JournalFormat.h"
#include "Perf.h"
#include "../platform/Platform.h"
#include <stdio.h>
#include <string.h>

// Sending the journal takes time: the USB write waits, with no limit of its own, until the other end has read, and a phone reads more
// slowly than a PC. The watchdog is fed between the pieces, or it would reset the board in the middle of the answer; not for ever (a
// host that has stopped reading must still end in a reset), and not while something runs (the loop must not stay away from the pump).
static const uint32_t PRINT_MAX_MS = 15000UL;
static uint32_t printStartedAt = 0;
static bool printMayWait = true;

static void stillPrinting() {
  if (printMayWait && (uint32_t)(millis() - printStartedAt) < PRINT_MAX_MS) {
    platformWatchdogKick();
  }
}

// The text of a curve line is gathered and sent by pieces: one write (a USB packet) per number would be thousands of them
struct Pieces {
  char text[256];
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
    Serial.print((const char *)text);
    length = 0;
    stillPrinting();
  }
};

void SerialConsole::printCurve(uint8_t sequence, uint16_t count, const uint8_t *samples) {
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
  out.send();
  Serial.println("");
}

static void printJournal(const Journal &journal) {
  Serial.println("JOURNAL");

  JournalEntry entry;
  char line[160];
  uint8_t count = 0;
  for (uint8_t age = 0; age < JOURNAL_COUNT; age++) {
    if (!journal.read(age, entry)) {
      continue;   // an empty slot
    }
    count++;
    formatJournalEntry(entry, line, sizeof(line));
    Serial.println((const char *)line);
    stillPrinting();
  }
  if (count == 0) {
    Serial.println("(no extraction in the journal)");
  }

  // The curves of the last extractions (the flow In and Out), the last one first: the journal keeps the curve of the last CURVE_COUNT
  uint8_t samples[CURVE_BYTES];
  uint16_t samplesCount;
  for (uint8_t age = 0; age < JOURNAL_COUNT && age < CURVE_COUNT; age++) {
    if (journal.read(age, entry) && journal.readCurve(entry.sequence, samples, samplesCount)) {
      SerialConsole::printCurve(entry.sequence, samplesCount, samples);
    }
  }

  Serial.println("END");
}

void SerialConsole::begin() {
  Serial.begin(115200);
}

void SerialConsole::update(const Journal &journal, bool idle) {
  while (Serial.available() > 0) {
    const int command = Serial.read();
    if (collecting_) {
      if (command == '\n' || command == '\r') {
        collecting_ = false;
        lineReady_ = true;
        line_[length_] = '\0';
        return;   // the machine answers it before the next command is read
      }
      if (length_ < sizeof(line_) - 1) {
        line_[length_++] = (char)command;
      } else {
        collecting_ = false;   // far too long: noise, dropped
      }
    } else if (command == 's' || command == 'S') {
      collecting_ = true;
      length_ = 0;
    } else if (command == 'j' || command == 'J') {
      printMayWait = idle;
      printStartedAt = millis();
      printJournal(journal);
    } else if (command == 'p' || command == 'P') {
      char line[100];
      perfTakeLine(line, sizeof(line));   // the maxima start again from here
      perfAsked_ = true;
      Serial.println((const char *)line);
    } else if (command == 'd' || command == 'D') {
      dimmerAsked_ = true;
    }
    // any other character (a newline after the letter, noise) is ignored
  }
}
