// journal_text.cpp: see journal_text.h

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include "journal_text.h"
#include "src/common/model/ExtractionState.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/storage/JournalFormat.h"
#include "src/core/storage/JournalText.h"

// ---------- "#237 TARGET  ended in RUN  tgt 50 pre 0 wait 0 | 44 s | in 136.2 out 41.0 net 95.2 loss 47.0 cup 50.0 cal 50 | delay 1.23 | 89 -> 88 C | profile Adaptive"

// The slot of the profile of a line. No name: the AUTO one, as for a name this firmware does not have.
static uint8_t slotOfLine(const std::string &line) {
  static const char LABEL[] = "| profile ";
  const size_t at = line.find(LABEL);
  if (at == std::string::npos) {
    return 0;
  }
  std::string name = line.substr(at + strlen(LABEL));
  name = name.substr(0, name.find(' '));
  for (char &c : name) {
    c = c == '_' ? ' ' : c;
  }
  for (uint8_t index = 0; index < profileCount(); index++) {
    if (name == profileAt(index).shortName) {
      return profileAt(index).slot;
    }
  }
  return 0;
}

static bool readEntry(const std::string &line, JournalEntry &entry) {
  unsigned number, target, preinfusion, wait, seconds, tempStart, tempEnd;
  char reason[16], phase[16];
  float in, out, net, loss, cup, delay;
  if (sscanf(line.c_str(), "#%u %15s ended in %15s tgt %u pre %u wait %u | %u s | in %f out %f net %f loss %f cup %f", &number, reason, phase,
             &target, &preinfusion, &wait, &seconds, &in, &out, &net, &loss, &cup) != 12) {
    return false;
  }
  const size_t delayAt = line.find("| delay ");
  if (delayAt == std::string::npos || sscanf(line.c_str() + delayAt, "| delay %f | %u -> %u C", &delay, &tempStart, &tempEnd) != 3) {
    return false;
  }

  entry = JournalEntry();
  entry.sequence = (uint8_t)number;
  entry.target = (uint8_t)target;
  entry.preinfusion = (uint8_t)preinfusion;
  entry.wait = (uint8_t)wait;
  entry.duration = (uint8_t)seconds;
  entry.inTenths = (uint16_t)(in * 10 + 0.5f);
  entry.outTenths = (uint16_t)(out * 10 + 0.5f);
  entry.loss = (uint8_t)(loss + 0.5f);
  entry.cupTenths = (uint16_t)(cup * 10 + 0.5f);
  entry.delay100 = (uint8_t)(delay * 100 + 0.5f);
  entry.tempStart = (uint8_t)tempStart;
  entry.tempEnd = (uint8_t)tempEnd;
  entry.profile = slotOfLine(line);
  // Only what the replay needs to tell apart: who stopped it
  entry.reason = strcmp(reason, "USER") == 0 ? END_USER : strcmp(reason, "TARGET") == 0 ? END_TARGET : END_NONE;
  return true;
}

// ---------- "CURVE #237 500 ms 98 | in 2,14,... | out 0,0,... | pressure ... | weight ... | pump ... | setpoint ... | temp ... | heat ..."

static const struct { const char *label; uint8_t series; } LISTS[] = {
  {"pressure", SERIES_PRESSURE}, {"weight", SERIES_WEIGHT}, {"pump", SERIES_PUMP},
  {"setpoint", SERIES_SETPOINT}, {"temp", SERIES_TEMPERATURE}, {"heat", SERIES_HEATER},
};

static std::vector<int> numbersOf(const std::string &list) {
  std::vector<int> numbers;
  std::istringstream text(list);
  for (std::string number; std::getline(text, number, ',');) {
    numbers.push_back(atoi(number.c_str()));
  }
  return numbers;
}

static std::string printedAgain(uint8_t number, const RecordedCoffee &coffee) {
  std::string line;
  CurveText text;
  text.begin(number, coffee.count, coffee.samples.data(), coffee.flags);
  for (char piece[40]; text.next(piece, sizeof(piece));) {
    line += piece;
  }
  return line;   // (with its newline)
}

static bool readCurve(const std::string &line, unsigned &number, RecordedCoffee &coffee) {
  unsigned period, count;
  if (sscanf(line.c_str(), "CURVE #%u %u ms %u |", &number, &period, &count) != 3 || period != CURVE_SAMPLE_MS || count == 0 || count > CURVE_SAMPLES) {
    return false;
  }

  // Each list by its label
  std::map<std::string, std::vector<int>> lists;
  std::istringstream parts(line);
  std::string part;
  std::getline(parts, part, '|');   // the header
  while (std::getline(parts, part, '|')) {
    std::istringstream words(part);
    std::string label, list;
    words >> label >> list;
    lists[label] = numbersOf(list);
    if (lists[label].size() != count) {
      return false;
    }
  }
  if (!lists.count("in") || !lists.count("out")) {
    return false;
  }

  coffee.count = (uint16_t)count;
  coffee.flags = 0;
  coffee.samples.clear();
  for (unsigned i = 0; i < count; i++) {
    coffee.samples.push_back((uint8_t)lists["in"][i]);
    coffee.samples.push_back((uint8_t)lists["out"][i]);
  }
  for (const auto &list : LISTS) {
    if (!lists.count(list.label)) {
      continue;
    }
    coffee.flags |= CURVE_SERIES_FLAG[list.series];
    for (int value : lists[list.label]) {
      if (list.series == SERIES_TEMPERATURE && value != 0) {
        value = (value - CURVE_TEMPERATURE_ZERO_C * 10) / 5;   // printed in tenths, kept in half degrees
      }
      coffee.samples.push_back((uint8_t)value);
    }
  }
  return printedAgain((uint8_t)number, coffee) == line + "\n";
}

std::vector<RecordedCoffee> readJournalText(const std::string &text, int &refused) {
  std::vector<RecordedCoffee> coffees;
  std::map<unsigned, std::pair<JournalEntry, std::string>> entries;
  refused = 0;

  std::istringstream lines(text);
  for (std::string line; std::getline(lines, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
      line.pop_back();
    }
    JournalEntry entry;
    if (line[0] == '#' && readEntry(line, entry)) {
      entries[entry.sequence] = {entry, line};
    } else if (line.compare(0, 6, "CURVE ") == 0) {
      unsigned number;
      RecordedCoffee coffee;
      if (!readCurve(line, number, coffee) || !entries.count(number)) {
        refused++;
        continue;
      }
      coffee.entry = entries[number].first;
      coffee.line = entries[number].second;
      coffee.entry.weighed = (coffee.flags & CURVE_FLAG_WEIGHED) != 0;
      coffee.entry.pressure = (coffee.flags & CURVE_FLAG_PRESSURE) != 0;
      coffees.push_back(coffee);
    }
  }
  return coffees;
}
