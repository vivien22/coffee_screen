// PressureCalibration.cpp: see PressureCalibration.h

#include "PressureCalibration.h"
#include "PressureControl.h"   // driveOfPumpLevel(): the units of the gains
#include "../../hw/platform/FormatFixed.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

void PressureCalibration::say(const char *text) {
  strncpy(line_, text, sizeof(line_) - 1);
  line_[sizeof(line_) - 1] = '\0';
  lineReady_ = true;
}

void PressureCalibration::finish(const char *text) {
  say(text);
  if (step_ == PRESSURE_CAL_OPV || step_ == PRESSURE_CAL_OPV_SAVE) {
    finishOpvSeries();   // whatever ended it: the complete measurements are not lost
  }
  step_ = PRESSURE_CAL_NONE;
  level_ = 0;
}

void PressureCalibration::abort(const char *why) {
  if (!active()) {
    return;
  }
  char text[sizeof(line_)];
  snprintf(text, sizeof(text), "CAL stopped: %s", why);
  finish(text);
}

void PressureCalibration::start(PressureCalibrationStep step, uint32_t now, float inMl, uint8_t value) {
  step_ = step;
  startedAt_ = now;
  lastPulseAt_ = now;
  lastInMl_ = inMl;
  filterCount_ = 0;
  flowMeasuring_ = false;
  line2Ready_ = false;
  dumpLine_ = dumpLines_ = 0;
  lastWindows_ = 0xFFFFFFFFUL;   // the first window seen is a new one

  switch (step) {
    case PRESSURE_CAL_OPV:
    case PRESSURE_CAL_OPV_SAVE: {
      opvToStore_ = false;
      opvWanted_ = value == 0 ? 1 : (value > PRESSURE_CAL_OPV_COUNT_MAX ? PRESSURE_CAL_OPV_COUNT_MAX : value);
      opvDone_ = 0;
      opvSum_ = opvMin_ = opvMax_ = 0.0f;
      startOpvMeasurement(now, inMl);
      char text[sizeof(line_)], series[24] = "";
      if (opvWanted_ > 1) {
        snprintf(series, sizeof(series), ", %u measurements", (unsigned)opvWanted_);
      }
      snprintf(text, sizeof(text), "CAL OPV: valve closed, pump at 100 %% (a blind basket is not needed)%s", series);
      say(text);
      break;
    }
    case PRESSURE_CAL_FILTER: {
      level_ = value == 0 ? PRESSURE_CAL_FILTER_LEVEL : (value > PUMP_LEVEL_FULL ? PUMP_LEVEL_FULL : value);
      char text[sizeof(line_)], limit[12];
      formatFixed(limit, sizeof(limit), PRESSURE_CAL_STOP_BAR, 1);
      snprintf(text, sizeof(text), "CAL FILTER: valve closed, pump at %u %% for %lu ms (stops at %s bar)", (unsigned)level_,
               (unsigned long)PRESSURE_CAL_FILTER_MS, limit);
      say(text);
      break;
    }
    case PRESSURE_CAL_FLOW:
    case PRESSURE_CAL_FLOW_SCALE:
    case PRESSURE_CAL_FLOW_OPEN: {
      level_ = value == 0 ? PRESSURE_CAL_FLOW_LEVEL : (value > PUMP_LEVEL_FULL ? PUMP_LEVEL_FULL : value);
      char text[sizeof(line_)], limit[12];
      formatFixed(limit, sizeof(limit), PRESSURE_CAL_STOP_BAR, 1);
      snprintf(text, sizeof(text), "CAL FLOW: valve %s, pump at %u %% for %lu s, counted after %lu s (stops at %s bar)%s",
               step == PRESSURE_CAL_FLOW_OPEN ? "OPEN" : "closed", (unsigned)level_,
               (unsigned long)(PRESSURE_CAL_FLOW_MS / 1000UL), (unsigned long)(PRESSURE_CAL_FLOW_SETTLE_MS / 1000UL), limit,
               step == PRESSURE_CAL_FLOW_SCALE ? ", weighed: the OPV return goes into the container on the scale"
               : (step == PRESSURE_CAL_FLOW_OPEN ? ", weighed: the container on the scale is under the grouphead" : ""));
      say(text);
      break;
    }
    default:
      step_ = PRESSURE_CAL_NONE;
      level_ = 0;
      break;
  }
}

void PressureCalibration::update(uint32_t now, float bar, bool valid, float inMl, float rawBar, uint32_t windows, float outMl,
                                 float scaleGrams, bool scaleFresh) {
  if (!active()) {
    return;
  }
  if (!valid) {
    abort("the pressure cannot be trusted (transducer fault)");
    return;
  }

  // No water: the pump runs at a level where it pumps, and In counts nothing
  if (inMl > lastInMl_ + 0.05f) {
    lastInMl_ = inMl;
    lastPulseAt_ = now;
  }
  if (level_ < PUMP_START_LEVEL + 10) {
    lastPulseAt_ = now;   // (below, the pump may not pump at all: nothing to judge)
  } else if ((uint32_t)(now - lastPulseAt_) >= PRESSURE_CAL_NO_WATER_MS) {
    abort("no water counted by In (tank empty?)");
    return;
  }

  switch (step_) {
    case PRESSURE_CAL_OPV:
    case PRESSURE_CAL_OPV_SAVE: updateOpv(now, bar, inMl); break;
    case PRESSURE_CAL_FILTER: updateFilter(now, bar, rawBar, windows, inMl, outMl); break;
    case PRESSURE_CAL_FLOW:
    case PRESSURE_CAL_FLOW_SCALE:
    case PRESSURE_CAL_FLOW_OPEN: updateFlow(now, bar, inMl, outMl, scaleGrams, scaleFresh); break;
    default: break;
  }
}

// One climb to the plateau of the OPV: the pump starts, everything it looks at starts again
void PressureCalibration::startOpvMeasurement(uint32_t now, float inMl) {
  opvResting_ = false;
  level_ = PUMP_LEVEL_FULL;
  startedAt_ = now;
  inAtPeak_ = inMl;
  peakBar_ = 0.0f;
  peakAt_ = now;
  holdStarted_ = false;
}

// The OPV: the pressure climbs to the opening of the valve, then stays. The plateau is reached when the peak has not grown by
// PRESSURE_CAL_PLATEAU_BAR for PRESSURE_CAL_PLATEAU_MS. In a series the pump then rests until the pressure has fallen.
void PressureCalibration::updateOpv(uint32_t now, float bar, float inMl) {
  char text[sizeof(line_)], value[12];
  if (bar >= PRESSURE_CAL_STOP_BAR) {
    formatFixed(value, sizeof(value), PRESSURE_CAL_STOP_BAR, 1);
    snprintf(text, sizeof(text), "CAL OPV over %s bar: stopped before the overpressure safety (the OPV opens higher)", value);
    finish(text);
    return;
  }
  if (opvResting_) {
    const uint32_t rested = (uint32_t)(now - opvRestAt_);
    if (rested >= PRESSURE_CAL_OPV_REST_MIN_MS && bar <= PRESSURE_CAL_OPV_REST_BAR) {
      startOpvMeasurement(now, inMl);
    } else if (rested >= PRESSURE_CAL_OPV_REST_MAX_MS) {
      formatFixed(value, sizeof(value), bar, 1);
      snprintf(text, sizeof(text), "the pressure does not fall between two measurements (still %s bar)", value);
      abort(text);
    }
    return;
  }
  if (bar > peakBar_ + PRESSURE_CAL_PLATEAU_BAR) {
    peakBar_ = bar;
    peakAt_ = now;
    inAtPeak_ = inMl;   // the flow through the OPV is measured on the plateau
    holdStarted_ = false;
  }
  if (!holdStarted_ && (uint32_t)(now - peakAt_) >= PRESSURE_CAL_PLATEAU_MS - PRESSURE_CAL_OPV_HOLD_MS) {
    holdStarted_ = true;
    holdBar_ = bar;
  }
  // (Under PRESSURE_CAL_OPV_MIN_BAR it is the pressure left in the circuit, which does not grow either while the circuit fills or the tank
  // is empty: nothing to judge, the climb or the no-water stop comes.)
  if ((uint32_t)(now - peakAt_) >= PRESSURE_CAL_PLATEAU_MS && peakBar_ > PRESSURE_CAL_OPV_MIN_BAR) {
    if ((uint32_t)(now - lastPulseAt_) >= PRESSURE_CAL_OPV_PULSE_MS) {
      abort("no water counted by In on the plateau (tank empty?)");
      return;
    }
    if (bar < holdBar_ - PRESSURE_CAL_OPV_HOLD_BAR || bar < peakBar_ - PRESSURE_CAL_OPV_UNDER_PEAK_BAR) {
      formatFixed(value, sizeof(value), bar, 1);
      snprintf(text, sizeof(text), "the pressure does not hold on the plateau (%s bar, tank empty?)", value);
      abort(text);
      return;
    }
    const float seconds = (now - peakAt_) / 1000.0f;
    char flow[12];
    formatFixed(value, sizeof(value), bar, 1);
    formatFixed(flow, sizeof(flow), (inMl - inAtPeak_) / seconds, 1);
    opvDone_++;
    opvSum_ += bar;
    opvMin_ = opvDone_ == 1 || bar < opvMin_ ? bar : opvMin_;
    opvMax_ = opvDone_ == 1 || bar > opvMax_ ? bar : opvMax_;
    char place[12] = "";   // which one of the series
    if (opvWanted_ > 1) {
      snprintf(place, sizeof(place), " %u/%u:", (unsigned)opvDone_, (unsigned)opvWanted_);
    }
    snprintf(text, sizeof(text), "CAL OPV%s %s bar (plateau after %lu ms), %s ml/s back through it", place, value,
             (unsigned long)(peakAt_ - startedAt_), flow);
    if (opvDone_ >= opvWanted_) {
      finish(text);
      return;
    }
    say(text);
    level_ = 0;   // the valve stays closed: the pressure goes back through the OPV
    opvResting_ = true;
    opvRestAt_ = now;
    return;
  }
  if ((uint32_t)(now - startedAt_) >= PRESSURE_CAL_OPV_MAX_MS) {
    formatFixed(value, sizeof(value), peakBar_, 1);
    snprintf(text, sizeof(text), "CAL OPV no plateau in %lu ms (peak %s bar)", (unsigned long)PRESSURE_CAL_OPV_MAX_MS, value);
    finish(text);
  }
}

// The last line of "c opv": the mean, the lowest and the highest of the complete measurements of a series (a single one is said by its
// own line), and whether the result is stored: only with "save", and only if every measurement asked is complete.
void PressureCalibration::finishOpvSeries() {
  const bool save = step_ == PRESSURE_CAL_OPV_SAVE;
  if (opvDone_ == 0) {   // stopped before any result: the line of the stop is enough, unless a storage was asked
    if (save) {
      snprintf(line2_, sizeof(line2_), "CAL OPV not stored (no complete measurement)");
      line2Ready_ = true;
    }
    return;
  }
  opvToStore_ = save && opvDone_ >= opvWanted_;
  line2Ready_ = true;
  if (opvWanted_ < 2) {
    snprintf(line2_, sizeof(line2_), save ? "CAL OPV to be stored" : "CAL OPV not stored (option save)");
    return;
  }
  char mean[12], low[12], high[12], of[12] = "";
  formatFixed(mean, sizeof(mean), opvSum_ / opvDone_, 2);
  formatFixed(low, sizeof(low), opvMin_, 2);
  formatFixed(high, sizeof(high), opvMax_, 2);
  if (opvDone_ < opvWanted_) {   // stopped on the way
    snprintf(of, sizeof(of), " of %u", (unsigned)opvWanted_);
  }
  snprintf(line2_, sizeof(line2_), "CAL OPV mean %s bar (min %s, max %s), %u%s measurements | %s", mean, low, high, (unsigned)opvDone_, of,
           opvToStore_ ? "to be stored" : (save ? "not stored" : "not stored (option save)"));
}

// The flow: once the pressure has settled, the water that In counts is the water that Out counts (the valve is closed, it can only
// come back through the OPV). Both volumes over the same time, and the pressure held meanwhile. Weighed ("c flow scale"): the weight
// gained over that time too; the lag of the scale is the same at both ends, and the pump does not run without its weights.
void PressureCalibration::updateFlow(uint32_t now, float bar, float inMl, float outMl, float scaleGrams, bool scaleFresh) {
  char text[sizeof(line_)], value[12];
  const bool weighed = step_ == PRESSURE_CAL_FLOW_SCALE || step_ == PRESSURE_CAL_FLOW_OPEN;
  if (weighed && !scaleFresh) {
    abort("no weight from the scale");
    return;
  }
  if (bar >= PRESSURE_CAL_STOP_BAR) {
    formatFixed(value, sizeof(value), PRESSURE_CAL_STOP_BAR, 1);
    snprintf(text, sizeof(text), "CAL FLOW over %s bar: stopped before the overpressure safety (try a lower level)", value);
    finish(text);
    return;
  }
  const uint32_t elapsed = (uint32_t)(now - startedAt_);
  if (elapsed < PRESSURE_CAL_FLOW_SETTLE_MS) {
    return;
  }
  if (!flowMeasuring_) {
    flowMeasuring_ = true;
    flowSince_ = now;
    flowInStart_ = inMl;
    flowOutStart_ = outMl;
    flowGramsStart_ = scaleGrams;
    flowMinBar_ = flowMaxBar_ = bar;
  }
  flowMinBar_ = bar < flowMinBar_ ? bar : flowMinBar_;
  flowMaxBar_ = bar > flowMaxBar_ ? bar : flowMaxBar_;
  if (elapsed < PRESSURE_CAL_FLOW_MS) {
    return;
  }

  const float seconds = (now - flowSince_) / 1000.0f;
  const float in = inMl - flowInStart_, out = outMl - flowOutStart_;
  char time[12], inText[12], outText[12], inRate[12], outRate[12], ratio[12], low[12], high[12];
  formatFixed(time, sizeof(time), seconds, 1);
  formatFixed(inText, sizeof(inText), in, 2);
  formatFixed(outText, sizeof(outText), out, 2);
  formatFixed(inRate, sizeof(inRate), in / seconds, 2);
  formatFixed(outRate, sizeof(outRate), out / seconds, 2);
  if (in > 0.0f) {
    formatFixed(ratio, sizeof(ratio), out / in * 100.0f, 1);   // in percent: formatFixed() gives two decimals at most
  } else {
    strcpy(ratio, "-");
  }
  formatFixed(low, sizeof(low), flowMinBar_, 2);
  formatFixed(high, sizeof(high), flowMaxBar_, 2);
  int used = snprintf(text, sizeof(text), "CAL FLOW %u %%: %s s | In %s ml (%s ml/s) | Out %s ml (%s ml/s) | Out / In %s %% | %s to %s bar",
                      (unsigned)level_, time, inText, inRate, outText, outRate, ratio, low, high);
  if (weighed && used > 0 && (size_t)used < sizeof(text)) {
    const float grams = scaleGrams - flowGramsStart_;
    char weight[12], weightRate[12];
    formatFixed(weight, sizeof(weight), grams, 1);   // the Dot gives tenths of a gram
    formatFixed(weightRate, sizeof(weightRate), grams / seconds, 2);
    snprintf(text + used, sizeof(text) - used, " | scale %s g (%s g/s)", weight, weightRate);
  }
  finish(text);
}


// ---------------------------------------------------------------------------------------------------------------------------------
// The filter ("c filter"): every window of the transducer, raw and filtered, while the pump pushes against the closed valve (the OPV)

static int16_t hundredths(float value) {   // of a bar, or of a ml
  const float h = value * 100.0f;
  return (int16_t)(h > 32000.0f ? 32000 : (h < -32000.0f ? -32000 : lroundf(h)));
}

void PressureCalibration::updateFilter(uint32_t now, float bar, float rawBar, uint32_t windows, float inMl, float outMl) {
  // The limit first: the pump stops and what was recorded is judged (the overpressure safety is 0.5 bar higher)
  const bool atLimit = bar >= PRESSURE_CAL_STOP_BAR || rawBar >= PRESSURE_CAL_STOP_BAR;
  if (windows != lastWindows_ && filterCount_ < FILTER_SAMPLES) {
    lastWindows_ = windows;
    if (filterCount_ == 0) {
      filterInStart_ = inMl;
      filterOutStart_ = outMl;
    }
    filter_.raw[filterCount_] = hundredths(rawBar);
    filter_.filtered[filterCount_] = hundredths(bar);
    if (filterCount_ % 5 == 0) {
      filter_.in[filterCount_ / 5] = hundredths(inMl - filterInStart_);
      filter_.out[filterCount_ / 5] = hundredths(outMl - filterOutStart_);
    }
    filterCount_++;
  }
  if (atLimit || filterCount_ >= FILTER_SAMPLES) {
    finishFilter(atLimit);
    return;
  }
  if ((uint32_t)(now - startedAt_) >= PRESSURE_CAL_FILTER_MS + 2000UL) {   // the windows do not come
    abort("no window from the transducer");
  }
}

// A straight line through values[from..to) (hundredths of a bar, one every dt seconds): its value in the middle and its slope (bar/s)
static void lineFit(const int16_t *values, uint16_t from, uint16_t to, float dt, float &middle, float &slope) {
  const uint16_t n = to - from;
  float sumY = 0.0f, sumT = 0.0f;
  for (uint16_t i = 0; i < n; i++) {
    sumY += values[from + i] / 100.0f;
    sumT += i * dt;
  }
  const float meanY = sumY / n, meanT = sumT / n;
  float covariance = 0.0f, variance = 0.0f;
  for (uint16_t i = 0; i < n; i++) {
    const float dT = i * dt - meanT;
    covariance += dT * (values[from + i] / 100.0f - meanY);
    variance += dT * dT;
  }
  slope = variance > 0.0f ? covariance / variance : 0.0f;
  middle = meanY;
}

// The noise of a record, whatever its slope or curve: the second difference of three windows in a row, x[i-1] - 2 x[i] + x[i+1], has the
// variance 6 sigma^2 for a white noise of sigma and is zero for a straight line, and nearly for a smooth curve (hundredths of a bar in,
// bar out). A ramp does not count as noise, as it does for a residual of a straight line.
static float roughness(const int16_t *values, uint16_t from, uint16_t to) {
  if (to < from + 3) {
    return 0.0f;
  }
  float sum = 0.0f;
  uint16_t count = 0;
  for (uint16_t i = from + 1; i + 1 < to; i++) {
    const float d2 = (values[i - 1] - 2.0f * values[i] + values[i + 1]) / 100.0f;
    sum += d2 * d2;
    count++;
  }
  return sqrtf(sum / count / 6.0f);
}

// The first window at or above a level, in seconds from the first one (-1: never)
static float timeAbove(const int16_t *values, uint16_t count, float level, float dt) {
  for (uint16_t i = 0; i < count; i++) {
    if (values[i] / 100.0f >= level) {
      return (i + 1) * dt;
    }
  }
  return -1.0f;
}

void PressureCalibration::finishFilter(bool atLimit) {
  const uint16_t n = filterCount_;
  char text[sizeof(line_)];
  if (n < 40) {
    snprintf(text, sizeof(text), "CAL FILTER: only %u windows (%s)", (unsigned)n, atLimit ? "the pressure went over the limit at once" : "too few");
    finish(text);
    return;
  }
  const float dt = (float)PRESSURE_WINDOW_SAMPLES / (float)PRESSURE_SAMPLE_HZ;   // one window, in seconds
  uint16_t window = (uint16_t)(PRESSURE_CAL_FILTER_WINDOW_MS / 1000.0f / dt);
  window = window > n / 2 ? n / 2 : window;
  const uint16_t from = n - window;

  float rawMiddle, rawSlope;
  lineFit(filter_.raw, from, n, dt, rawMiddle, rawSlope);   // the plateau and its slope
  const float rawNoise = roughness(filter_.raw, from, n);
  const float filteredNoise = roughness(filter_.filtered, from, n);

  // The lag of the filter: at each level of 1, 2, 3... bar up to the peak, how much later the filtered pressure reaches it than the raw
  // one (the mean): it does not depend on a plateau being reached
  int16_t peakRaw = filter_.raw[0], peakFiltered = filter_.filtered[0];
  for (uint16_t i = 1; i < n; i++) {
    peakRaw = filter_.raw[i] > peakRaw ? filter_.raw[i] : peakRaw;
    peakFiltered = filter_.filtered[i] > peakFiltered ? filter_.filtered[i] : peakFiltered;
  }
  float lagSum = 0.0f;
  uint8_t levels = 0;
  for (float level = 1.0f; level <= peakFiltered / 100.0f - 0.2f; level += 1.0f) {
    const float rawAt = timeAbove(filter_.raw, n, level, dt);
    const float filteredAt = timeAbove(filter_.filtered, n, level, dt);
    if (rawAt >= 0.0f && filteredAt >= 0.0f) {
      lagSum += filteredAt - rawAt;
      levels++;
    }
  }

  // The water of the plateau window (stored every 5 windows): the OPV has reached its plateau when Out is as much as In
  const uint16_t slotFrom = (from + 4) / 5, slotTo = (n - 1) / 5;
  char flowIn[12] = "-", flowOut[12] = "-";
  if (slotTo > slotFrom) {
    const float seconds = (slotTo - slotFrom) * 5 * dt;
    formatFixed(flowIn, sizeof(flowIn), (filter_.in[slotTo] - filter_.in[slotFrom]) / 100.0f / seconds, 1);
    formatFixed(flowOut, sizeof(flowOut), (filter_.out[slotTo] - filter_.out[slotFrom]) / 100.0f / seconds, 1);
  }

  char lag[12] = "-", plateau[12], slope[12], noiseRaw[12], noiseFiltered[12], peakR[12], peakF[12];
  if (levels > 0) formatFixed(lag, sizeof(lag), lagSum / levels * 1000.0f, 0);   // in ms
  formatFixed(plateau, sizeof(plateau), rawMiddle, 1);
  formatFixed(slope, sizeof(slope), rawSlope, 2);
  formatFixed(noiseRaw, sizeof(noiseRaw), rawNoise * 1000.0f, 0);   // in mbar: the filtered noise is a few
  formatFixed(noiseFiltered, sizeof(noiseFiltered), filteredNoise * 1000.0f, 0);
  formatFixed(peakR, sizeof(peakR), peakRaw / 100.0f, 1);
  formatFixed(peakF, sizeof(peakF), peakFiltered / 100.0f, 1);
  // When the flow of Out becomes significant: the OPV opens. The water of Out over 0.3 s (3 slots of 0.1 s) at or over OPV_OUT_ML_PER_S
  const float OPV_OUT_ML_PER_S = 0.5f;
  const uint16_t slots = (n - 1) / 5;
  char onset[64] = "Out never over 0.5 ml/s";
  for (uint16_t slot = 3; slot <= slots; slot++) {
    if ((filter_.out[slot] - filter_.out[slot - 3]) / 100.0f / (3 * 5 * dt) >= OPV_OUT_ML_PER_S) {
      char at[12], bar[12];
      formatFixed(at, sizeof(at), slot * 5 * dt, 1);
      formatFixed(bar, sizeof(bar), filter_.filtered[slot * 5] / 100.0f, 1);
      snprintf(onset, sizeof(onset), "Out over 0.5 ml/s from %s s, at %s bar", at, bar);
      break;
    }
  }

  // A slope over 1 bar/s at the end: the pressure is still climbing (a circuit that fills, an OPV that has not opened), no plateau
  snprintf(text, sizeof(text), "CAL FILTER %s%u windows | lag %s ms (%u levels) | end %s bar, slope %s bar/s%s | noise raw %s filt %s mbar | peak %s / %s",
           atLimit ? "(at the limit) " : "", (unsigned)n, lag, (unsigned)levels, plateau, slope, fabsf(rawSlope) > 1.0f ? " STILL RISING" : "",
           noiseRaw, noiseFiltered, peakR, peakF);
  snprintf(line2_, sizeof(line2_), "CAL FILTER OPV: %s | end of the record: In %s Out %s ml/s", onset, flowIn, flowOut);
  line2Ready_ = true;
  const uint16_t perSeries = (uint16_t)(((n + 1) / 2 + DUMP_VALUES_PER_LINE - 1) / DUMP_VALUES_PER_LINE);
  dumpLine_ = 0;
  dumpLines_ = 2 * perSeries;
  finish(text);
}

// A few windows of the record (every second one: 40 ms), in hundredths of a bar: "CAL FILTER raw 40 ms from 48: 12 15 ..." (the number is the
// first value's place in the record), the raw ones then the filtered ones. Each line says where it starts, so one lost on the way is seen.
const char *PressureCalibration::nextDumpLine() {
  const uint16_t perSeries = dumpLines_ / 2;
  const bool filtered = dumpLine_ >= perSeries;
  const uint16_t first = (uint16_t)((dumpLine_ % perSeries) * DUMP_VALUES_PER_LINE);
  const int16_t *values = filtered ? filter_.filtered : filter_.raw;
  int used = snprintf(line2_, sizeof(line2_), "CAL FILTER %s 40 ms from %u:", filtered ? "filt" : "raw", (unsigned)first);
  for (uint16_t i = first; i < first + DUMP_VALUES_PER_LINE && i * 2 < filterCount_ && used > 0 && (size_t)used < sizeof(line2_) - 8; i++) {
    used += snprintf(line2_ + used, sizeof(line2_) - used, " %d", (int)values[i * 2]);
  }
  dumpLine_++;
  return line2_;
}
