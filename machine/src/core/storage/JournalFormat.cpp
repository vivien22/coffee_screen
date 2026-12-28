// JournalFormat.cpp: see JournalFormat.h

#include "JournalFormat.h"
#include "../../common/model/ExtractionState.h"      // the phases the entry can end in
#include "../../common/model/ShotProfile.h"            // the short names of the profiles
#include <stdio.h>

static const char *reasonName(uint8_t reason) {
  switch (reason) {
    case END_TARGET:   return "TARGET";
    case END_USER:     return "USER";
    case END_NO_WATER: return "NO_WATER";
    case END_MAX_TIME: return "MAX_TIME";
    case END_TIMER:    return "TIMER";
    case END_DIMMER:   return "DIMMER";
    case END_OVERPRESSURE: return "OVERPRESSURE";
    case END_BUTTONS:  return "BUTTONS";
    default:           return "?";
  }
}

static const char *phaseName(uint8_t phase) {
  switch (phase) {
    case EXTRACTION_PREINFUSION:      return "PRE";
    case EXTRACTION_PREINFUSION_WAIT: return "WAIT";
    case EXTRACTION_RUNNING:          return "RUN";
    case EXTRACTION_WARMING:          return "WARM";      // an overpressure can stop anything: these are journalled then only
    case EXTRACTION_FLUSHING:         return "FLUSH";
    case EXTRACTION_MANUAL:           return "MANUAL";
    case EXTRACTION_IDLE:             return "IDLE";      // nothing ran (the cooldown of the boiler, or nothing at all)
    default:                          return "?";
  }
}

size_t formatJournalEntry(const JournalEntry &entry, char *out, size_t size) {
  if (size == 0) {
    return 0;
  }

  // Copies of the fields (the entry is packed: no pointer to a field), volumes in tenths of ml
  const unsigned sequence = entry.sequence;
  const unsigned inTenths = entry.inTenths;
  const unsigned outTenths = entry.outTenths;
  const unsigned cupTenths = entry.cupTenths;
  const int net = (int)inTenths - (int)outTenths;
  const unsigned netAbs = (unsigned)(net < 0 ? -net : net);
  const unsigned lossTenths = (unsigned)entry.loss * 10;   // the loss is kept in whole ml

  size_t length = (size_t)snprintf(out, size, "#%u %s  ended in %s  tgt %u pre %u wait %u | %u s | in %u.%u out %u.%u net %s%u.%u loss %u.%u cup %u.%u",
                                   sequence, reasonName(entry.reason), phaseName(entry.phase),
                                   (unsigned)entry.target, (unsigned)entry.preinfusion, (unsigned)entry.wait, (unsigned)entry.duration,
                                   inTenths / 10, inTenths % 10, outTenths / 10, outTenths % 10,
                                   net < 0 ? "-" : "", netAbs / 10, netAbs % 10,
                                   lossTenths / 10, lossTenths % 10, cupTenths / 10, cupTenths % 10);
  if (length >= size) {
    return size - 1;   // cut by snprintf
  }

  if (entry.cal != 0) {   // the cup weight entered in CAL (nothing if it was not)
    length += (size_t)snprintf(out + length, size - length, " cal %u", (unsigned)entry.cal);
    if (length >= size) {
      return size - 1;
    }
  }

  length += (size_t)snprintf(out + length, size - length, " | delay %u.%02u | %u -> %u C",
                             (unsigned)entry.delay100 / 100, (unsigned)entry.delay100 % 100,
                             (unsigned)entry.tempStart, (unsigned)entry.tempEnd);
  if (length >= size) {
    return size - 1;
  }

  // The profile, when it is not the AUTO one (the lines of the AUTO profile stay as they were before the profiles): its short name,
  // spaces as '_' so that the line keeps one word per field
  if (entry.profile != 0) {
    char name[12];
    const char *kept = journalKeptName(entry);
    snprintf(name, sizeof(name), "%s", kept != nullptr ? kept : profileNameOfSlot(entry.profile));
    for (char *c = name; *c; c++) {
      if (*c == ' ') *c = '_';
    }
    length += (size_t)snprintf(out + length, size - length, " | profile %s", name);
    if (length >= size) {
      return size - 1;
    }
  }

  // The longest pass of the loop while the pump ran (the regulation every 50 ms is late from 50 ms on), at the very end of the line:
  // the page and journal_view.py read the fields before it and ignore the rest
  if (entry.slowPass > 0) {
    length += (size_t)snprintf(out + length, size - length, " | pass %u ms", (unsigned)(entry.slowPass * SLOW_PASS_STEP_MS));
  }
  return length >= size ? size - 1 : length;
}
