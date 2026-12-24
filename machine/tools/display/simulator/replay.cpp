// replay.cpp: see replay.h

#include <cmath>
#include <cstdio>
#include "replay.h"
#include "src/common/model/ShotProfile.h"
#include "src/core/storage/JournalFormat.h"
#include "src/core/storage/SettingsStore.h"

static const double SAMPLE_S = CURVE_SAMPLE_MS / 1000.0;

static enum { NOTHING, WAITS, RUNS } state = NOTHING;
static RecordedCoffee coffee;
static double at = 0;            // s, in the recorded coffee
static double stopAt = 0;        // s, when its pump stopped for good
static bool stopped = false;     // the extraction of now
static bool pushGiven = false;
static bool resultDue = false;   // its line is not written yet
static std::string result;

static double celsiusOf(uint16_t sample) {
  const int steps = coffee.value(SERIES_TEMPERATURE, sample);
  return steps ? CURVE_TEMPERATURE_ZERO_C + steps / 2.0 : 0;
}

// The end of the last sample with the pump on; an old curve does not say the pump: the duration of its line
static double recordedStop() {
  if (!(coffee.flags & CURVE_FLAG_PUMP)) {
    return fmin(coffee.entry.duration, coffee.count * SAMPLE_S);
  }
  for (int i = coffee.count - 1; i >= 0; i--) {
    if (coffee.value(SERIES_PUMP, (uint16_t)i)) {
      return (i + 1) * SAMPLE_S;
    }
  }
  return 0;
}

void replayPrepare(const RecordedCoffee &recorded) {
  coffee = recorded;
  const JournalEntry &entry = coffee.entry;

  const uint8_t profile = profileIndexOfSlot(entry.profile);
  Settings settings = SettingsStore().load();
  settings.switchProfile(profile);
  settings.volume = entry.target;
  if (profileAt(profile).menu) {   // else the line has 0 because the profile does not take them
    settings.preinfusion = entry.preinfusion;
    settings.preinfusionWait = entry.wait;
  }
  // (a line of before the loss was kept has 0: what did not reach the cup that day)
  settings.loss = entry.loss ? entry.loss : fmax(0, (entry.inTenths - entry.outTenths - entry.cupTenths) / 10.0);
  SettingsStore().save(settings);

  const float delay = entry.delay100 / 100.0f;
  if (entry.weighed) {
    SettingsStore().saveScaleStopDelay(delay);
  } else {
    SettingsStore().saveProfileStopDelay(profile, delay);
  }

  state = WAITS;
  at = 0;
  stopAt = recordedStop();
  stopped = pushGiven = false;
  resultDue = true;
  result = "that day: " + coffee.line;
}

void replayCancel() {
  state = NOTHING;
  resultDue = false;
  result = "";
}

bool replayWaits() { return state == WAITS; }
bool replayRuns() { return state == RUNS; }

bool replayFollow(bool extractionActive) {
  if (state == WAITS && extractionActive) {
    state = RUNS;
  }
  if (state != RUNS) {
    return false;
  }
  if (!extractionActive && !stopped) {
    stopped = true;
    at = stopAt;
  }
  if (coffee.entry.reason == END_USER && !pushGiven && at >= stopAt) {
    pushGiven = true;
    return true;
  }
  return false;
}

bool replayStep(ReplayedWater &water) {
  if (state != RUNS) {
    return false;
  }
  at += 0.001;
  double t = at;
  if (!stopped && t >= stopAt) {
    t = fmax(stopAt - 0.001, 0);   // the sample of the stop, until the firmware stops
  }
  const int sample = (int)(t / SAMPLE_S);
  if (sample >= coffee.count) {
    state = NOTHING;
    const uint16_t last = coffee.count - 1;
    water = {0, 0, 0, coffee.value(SERIES_PRESSURE, last) / 10.0, celsiusOf(last)};
    return false;
  }

  const uint16_t i = (uint16_t)sample, before = i ? i - 1 : 0;   // the pressure and the temperature are those of the END of a sample
  const double part = t / SAMPLE_S - sample;
  water.inMlS = coffee.samples[2 * i] / 10.0 / SAMPLE_S;
  water.outMlS = coffee.samples[2 * i + 1] / 10.0 / SAMPLE_S;
  water.cupMlS = (int8_t)coffee.value(SERIES_WEIGHT, i) / 10.0 / SAMPLE_S;
  const double barBefore = i ? coffee.value(SERIES_PRESSURE, before) / 10.0 : 0, bar = coffee.value(SERIES_PRESSURE, i) / 10.0;
  water.bar = barBefore + (bar - barBefore) * part;
  const double celsiusBefore = celsiusOf(before), celsius = celsiusOf(i);
  water.celsius = celsiusBefore && celsius ? celsiusBefore + (celsius - celsiusBefore) * part : 0;
  return true;
}

double replayFirstCelsius() { return celsiusOf(0); }

void replayWritten() {
  JournalEntry entry;
  if (!resultDue || state == WAITS || !Journal().read(0, entry)) {
    return;
  }
  resultDue = false;
  char line[240];
  formatJournalEntry(entry, line, sizeof(line));
  result += "\nreplayed: " + std::string(line);

  // The pressures, sample by sample, up to the first of the two stops
  static uint8_t samples[CURVE_BYTES];
  uint16_t count;
  uint8_t flags;
  if ((coffee.flags & CURVE_FLAG_PRESSURE) && Journal().readCurve(entry.sequence, samples, count, &flags) && (flags & CURVE_FLAG_PRESSURE)) {
    const uint8_t *bars = samples + curveSeriesStart(count, flags, SERIES_PRESSURE);
    const int compared = (int)fmin(fmin(stopAt, entry.duration) / SAMPLE_S, fmin(count, coffee.count));
    double sum = 0;
    for (int i = 0; i < compared; i++) {
      sum += fabs(bars[i] - coffee.value(SERIES_PRESSURE, (uint16_t)i)) / 10.0;
    }
    snprintf(line, sizeof(line), "\npressure: %.2f bar apart on average over %d samples", compared ? sum / compared : 0, compared);
    result += line;
  }
}

std::string replayResult() { return result; }
