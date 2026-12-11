// PressureCalibration.cpp: see PressureCalibration.h

#include "PressureCalibration.h"
#include "PressureControl.h"   // driveOfPumpLevel(): the units of the gains
#include <stdio.h>
#include <string.h>
#include <math.h>

void formatFixed(char *out, size_t size, float value, uint8_t decimals) {
  const long scale = decimals >= 2 ? 100 : (decimals == 1 ? 10 : 1);
  const long scaled = lroundf(value * scale);
  const long whole = labs(scaled) / scale;
  const long part = labs(scaled) % scale;
  const char *sign = scaled < 0 ? "-" : "";
  if (decimals == 0) {
    snprintf(out, size, "%s%ld", sign, whole);
  } else {
    snprintf(out, size, decimals >= 2 ? "%s%ld.%02ld" : "%s%ld.%ld", sign, whole, part);
  }
}

void PressureCalibration::say(const char *text) {
  strncpy(line_, text, sizeof(line_) - 1);
  line_[sizeof(line_) - 1] = '\0';
  lineReady_ = true;
}

void PressureCalibration::finish(const char *text) {
  say(text);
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

void PressureCalibration::start(PressureCalibrationStep step, uint32_t now, float inMl, uint8_t level) {
  step_ = step;
  startedAt_ = now;
  lastPulseAt_ = now;
  lastInMl_ = inMl;
  sumBar_ = 0.0f;
  samples_ = 0;
  inAtHalf_ = inMl;
  halfAt_ = now + PRESSURE_CAL_HOLD_MS / 2;
  peakBar_ = 0.0f;
  peakAt_ = now;
  startLevel_ = 0;
  stepCount_ = 0;
  baseline_ = 0.0f;
  baselineCount_ = 0;
  jumped_ = false;
  nextSampleAt_ = now;
  filterCount_ = 0;
  line2Ready_ = false;
  dumpLine_ = dumpLines_ = 0;
  lastWindows_ = 0xFFFFFFFFUL;   // the first window seen is a new one

  switch (step) {
    case PRESSURE_CAL_OPV:
      level_ = PUMP_LEVEL_FULL;
      say("CAL OPV: valve closed, pump at 100 % (a blind basket is not needed)");
      break;
    case PRESSURE_CAL_SWEEP:
      level_ = PRESSURE_CAL_SWEEP_FIRST;
      say("CAL SWEEP: valve open, level by level (level %, bar, ml/s)");
      break;
    case PRESSURE_CAL_STEP: {
      level_ = 0;   // the baseline first, then the jump to stepLevel_
      stepLevel_ = level == 0 ? PRESSURE_CAL_STEP_LEVEL : (level > PUMP_LEVEL_FULL ? PUMP_LEVEL_FULL : level);
      char text[sizeof(line_)];
      snprintf(text, sizeof(text), "CAL STEP: valve open, pump stopped %lu ms, then %u %% for %lu ms",
               (unsigned long)PRESSURE_CAL_BASELINE_MS, (unsigned)stepLevel_, (unsigned long)PRESSURE_CAL_STEP_MS);
      say(text);
      break;
    }
    case PRESSURE_CAL_FILTER: {
      level_ = level == 0 ? PRESSURE_CAL_FILTER_LEVEL : (level > PUMP_LEVEL_FULL ? PUMP_LEVEL_FULL : level);
      char text[sizeof(line_)], limit[12];
      formatFixed(limit, sizeof(limit), PRESSURE_CAL_STOP_BAR, 1);
      snprintf(text, sizeof(text), "CAL FILTER: valve closed, pump at %u %% for %lu ms (stops at %s bar)", (unsigned)level_,
               (unsigned long)PRESSURE_CAL_FILTER_MS, limit);
      say(text);
      break;
    }
    default:
      step_ = PRESSURE_CAL_NONE;
      level_ = 0;
      break;
  }
}

void PressureCalibration::update(uint32_t now, float bar, bool valid, float inMl, float rawBar, uint32_t windows, float outMl) {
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
    case PRESSURE_CAL_OPV:   updateOpv(now, bar, inMl); break;
    case PRESSURE_CAL_SWEEP: updateSweep(now, bar, inMl); break;
    case PRESSURE_CAL_STEP:  updateStep(now, bar); break;
    case PRESSURE_CAL_FILTER: updateFilter(now, bar, rawBar, windows, inMl, outMl); break;
    default: break;
  }
}

// The OPV: the pressure climbs to the opening of the valve, then stays. The plateau is reached when the peak has not grown by
// PRESSURE_CAL_PLATEAU_BAR for PRESSURE_CAL_PLATEAU_MS.
void PressureCalibration::updateOpv(uint32_t now, float bar, float inMl) {
  char text[sizeof(line_)], value[12];
  if (bar >= PRESSURE_CAL_STOP_BAR) {
    formatFixed(value, sizeof(value), PRESSURE_CAL_STOP_BAR, 1);
    snprintf(text, sizeof(text), "CAL OPV over %s bar: stopped before the overpressure safety (the OPV opens higher)", value);
    finish(text);
    return;
  }
  if (bar > peakBar_ + PRESSURE_CAL_PLATEAU_BAR) {
    peakBar_ = bar;
    peakAt_ = now;
    inAtHalf_ = inMl;   // the flow through the OPV is measured on the plateau
  }
  if ((uint32_t)(now - peakAt_) >= PRESSURE_CAL_PLATEAU_MS && peakBar_ > 1.0f) {
    const float seconds = (now - peakAt_) / 1000.0f;
    char flow[12];
    formatFixed(value, sizeof(value), bar, 1);
    formatFixed(flow, sizeof(flow), (inMl - inAtHalf_) / seconds, 1);
    snprintf(text, sizeof(text), "CAL OPV %s bar (plateau after %lu ms), %s ml/s back through it", value,
             (unsigned long)(peakAt_ - startedAt_), flow);
    finish(text);
    return;
  }
  if ((uint32_t)(now - startedAt_) >= PRESSURE_CAL_OPV_MAX_MS) {
    formatFixed(value, sizeof(value), peakBar_, 1);
    snprintf(text, sizeof(text), "CAL OPV no plateau in %lu ms (peak %s bar)", (unsigned long)PRESSURE_CAL_OPV_MAX_MS, value);
    finish(text);
  }
}

// The sweep: each level PRESSURE_CAL_HOLD_MS, the mean of its second half
void PressureCalibration::updateSweep(uint32_t now, float bar, float inMl) {
  char text[sizeof(line_)];
  if (bar >= PRESSURE_CAL_STOP_BAR) {
    snprintf(text, sizeof(text), "CAL SWEEP stopped at %u %%: over the limit of the calibration (overpressure safety)", (unsigned)level_);
    finish(text);
    return;
  }
  if ((int32_t)(now - halfAt_) < 0) {
    return;   // the first half: the pressure settles
  }
  if (samples_ == 0) {
    inAtHalf_ = inMl;
  }
  sumBar_ += bar;
  samples_++;
  if ((uint32_t)(now - startedAt_) < PRESSURE_CAL_HOLD_MS) {
    return;
  }

  // The level is over: its line, then the next level
  const float seconds = (now - halfAt_) / 1000.0f;
  const float flow = seconds > 0.0f ? (inMl - inAtHalf_) / seconds : 0.0f;
  char barText[12], flowText[12];
  formatFixed(barText, sizeof(barText), samples_ ? sumBar_ / samples_ : 0.0f, 2);
  formatFixed(flowText, sizeof(flowText), flow, 2);
  snprintf(text, sizeof(text), "CAL LEVEL %u %% %s bar %s ml/s", (unsigned)level_, barText, flowText);
  if (startLevel_ == 0 && flow >= PRESSURE_CAL_START_FLOW) {
    startLevel_ = level_;
  }

  if (level_ >= PUMP_LEVEL_FULL) {
    char end[sizeof(line_)];
    if (startLevel_ != 0) {
      snprintf(end, sizeof(end), "%s | CAL SWEEP END, the pump pumps from %u %% (PUMP_START_LEVEL %u)", text, (unsigned)startLevel_,
               (unsigned)PUMP_START_LEVEL);
    } else {
      snprintf(end, sizeof(end), "%s | CAL SWEEP END, no level gave water", text);
    }
    finish(end);
    return;
  }
  say(text);
  level_ = (uint8_t)(level_ + PRESSURE_CAL_SWEEP_STEP > PUMP_LEVEL_FULL ? PUMP_LEVEL_FULL : level_ + PRESSURE_CAL_SWEEP_STEP);
  startedAt_ = now;
  halfAt_ = now + PRESSURE_CAL_HOLD_MS / 2;
  sumBar_ = 0.0f;
  samples_ = 0;
}

// The step response: the baseline with the pump stopped, then the jump, sampled every PRESSURE_CAL_STEP_SAMPLE_MS
void PressureCalibration::updateStep(uint32_t now, float bar) {
  if (!jumped_) {
    if ((uint32_t)(now - startedAt_) >= PRESSURE_CAL_BASELINE_MS / 2) {   // the second half of the baseline
      baseline_ += bar;
      baselineCount_++;
    }
    if ((uint32_t)(now - startedAt_) >= PRESSURE_CAL_BASELINE_MS) {
      jumped_ = true;
      level_ = stepLevel_;
      startedAt_ = now;
      nextSampleAt_ = now;
      baseline_ = baselineCount_ ? baseline_ / baselineCount_ : bar;
    }
    return;
  }
  while (stepCount_ < STEP_SAMPLES && (int32_t)(now - nextSampleAt_) >= 0) {
    stepBar_[stepCount_++] = bar;
    nextSampleAt_ += PRESSURE_CAL_STEP_SAMPLE_MS;
  }
  if (stepCount_ < STEP_SAMPLES) {
    return;
  }

  // The end: the model, from the samples (their times are exact: one every PRESSURE_CAL_STEP_SAMPLE_MS)
  level_ = 0;
  static float times[STEP_SAMPLES];
  for (uint16_t i = 0; i < STEP_SAMPLES; i++) {
    times[i] = i * (PRESSURE_CAL_STEP_SAMPLE_MS / 1000.0f);
  }
  const uint16_t lastSecond = (uint16_t)(1000UL / PRESSURE_CAL_STEP_SAMPLE_MS);
  float after = 0.0f;
  for (uint16_t i = STEP_SAMPLES - lastSecond; i < STEP_SAMPLES; i++) {
    after += stepBar_[i];
  }
  after /= lastSecond;
  Model model;
  char text[sizeof(line_)];
  char before[12], end[12];
  formatFixed(before, sizeof(before), baseline_, 2);
  formatFixed(end, sizeof(end), after, 2);
  if (!fitStep(times, stepBar_, STEP_SAMPLES, baseline_, after, driveOfPumpLevel(stepLevel_), model)) {
    snprintf(text, sizeof(text), "CAL STEP %s -> %s bar: too small a change to fit (more resistance in the grouphead?)", before, end);
    finish(text);
    return;
  }
  char gain[12], dead[12], tau[12], kp[12], ki[12];
  formatFixed(gain, sizeof(gain), model.gain * 100.0f, 2);   // bar per 100 % of drive
  formatFixed(dead, sizeof(dead), model.deadTime, 2);
  formatFixed(tau, sizeof(tau), model.timeConstant, 2);
  formatFixed(kp, sizeof(kp), model.kp, 1);
  formatFixed(ki, sizeof(ki), model.ki, 1);
  snprintf(text, sizeof(text), "CAL STEP %s -> %s bar, %s bar/100%%, dead %s s, tau %s s | PI: KP %s KI %s", before, end, gain, dead,
           tau, kp, ki);
  finish(text);
}

// Two point method (28.3 % and 63.2 % of the change): tau = 1.5 (t63 - t28), dead time = t63 - tau. SIMC rules for a PI with the closed
// loop time constant equal to the dead time: Kc = tau / (K (2 theta)), Ti = min(tau, 8 theta). The dead time the regulation sees is
// longer than the one of the step: a new level reaches the dimmer at most every PUMP_LEVEL_HOLD_MS (half of it on average) and is
// computed every PRESSURE_CONTROL_PERIOD_MS.
bool PressureCalibration::fitStep(const float *times, const float *pressures, uint16_t count, float before, float after, float dDrive,
                                  Model &model) {
  const float change = after - before;
  if (fabsf(change) < PRESSURE_CAL_MIN_CHANGE_BAR || dDrive <= 0.0f || count < 2) {
    return false;
  }
  float t28 = -1.0f, t63 = -1.0f;
  for (uint16_t i = 1; i < count; i++) {
    const float a = (pressures[i - 1] - before) / change, b = (pressures[i] - before) / change;
    for (uint8_t k = 0; k < 2; k++) {
      const float level = k == 0 ? 0.283f : 0.632f;
      float &at = k == 0 ? t28 : t63;
      if (at < 0.0f && a < level && b >= level) {
        at = times[i - 1] + (times[i] - times[i - 1]) * (level - a) / (b - a);
      } else if (at < 0.0f && i == 1 && a >= level) {
        at = times[0];
      }
    }
  }
  if (t28 < 0.0f || t63 < 0.0f) {
    return false;
  }
  float tau = 1.5f * (t63 - t28);
  float theta = t63 - tau;
  tau = tau < 0.05f ? 0.05f : tau;
  theta = theta < 0.02f ? 0.02f : theta;

  model.gain = change / dDrive;
  model.deadTime = theta;
  model.timeConstant = tau;
  const float seen = theta + PUMP_LEVEL_HOLD_MS / 2000.0f + PRESSURE_CONTROL_PERIOD_MS / 2000.0f;
  model.kp = tau / (model.gain * 2.0f * seen);
  const float ti = tau < 8.0f * seen ? tau : 8.0f * seen;
  model.ki = model.kp / ti;
  return true;
}


// ---------------------------------------------------------------------------------------------------------------------------------
// The filter ("c filter"): every window of the transducer, raw and filtered, while the pump pushes against the closed valve (the OPV)

static int16_t hundredths(float bar) {
  const float h = bar * 100.0f;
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
    filterRaw_[filterCount_] = hundredths(rawBar);
    filterFiltered_[filterCount_] = hundredths(bar);
    if (filterCount_ % 5 == 0) {
      filterIn_[filterCount_ / 5] = inMl - filterInStart_;
      filterOut_[filterCount_ / 5] = outMl - filterOutStart_;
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

// A straight line through values[from..to) (hundredths of a bar, one every dt seconds): its value in the middle, its slope (bar/s) and
// the root mean square of what is left (bar): the noise, whatever the plateau does slowly
static void lineFit(const int16_t *values, uint16_t from, uint16_t to, float dt, float &middle, float &slope, float &rms) {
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
  float sum = 0.0f;
  for (uint16_t i = 0; i < n; i++) {
    const float residual = values[from + i] / 100.0f - (meanY + slope * (i * dt - meanT));
    sum += residual * residual;
  }
  rms = sqrtf(sum / n);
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

  float rawMiddle, rawSlope, rawResidual, filteredMiddle, filteredSlope, filteredResidual;
  lineFit(filterRaw_, from, n, dt, rawMiddle, rawSlope, rawResidual);   // the plateau and its slope (the residual is not the noise)
  lineFit(filterFiltered_, from, n, dt, filteredMiddle, filteredSlope, filteredResidual);
  const float rawNoise = roughness(filterRaw_, from, n);
  const float filteredNoise = roughness(filterFiltered_, from, n);

  // The lag of the filter: at each level of 1, 2, 3... bar up to the peak, how much later the filtered pressure reaches it than the raw
  // one (the mean): it does not depend on a plateau being reached
  int16_t peakRaw = filterRaw_[0], peakFiltered = filterFiltered_[0];
  for (uint16_t i = 1; i < n; i++) {
    peakRaw = filterRaw_[i] > peakRaw ? filterRaw_[i] : peakRaw;
    peakFiltered = filterFiltered_[i] > peakFiltered ? filterFiltered_[i] : peakFiltered;
  }
  float lagSum = 0.0f;
  uint8_t levels = 0;
  for (float level = 1.0f; level <= peakFiltered / 100.0f - 0.2f; level += 1.0f) {
    const float rawAt = timeAbove(filterRaw_, n, level, dt);
    const float filteredAt = timeAbove(filterFiltered_, n, level, dt);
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
    formatFixed(flowIn, sizeof(flowIn), (filterIn_[slotTo] - filterIn_[slotFrom]) / seconds, 1);
    formatFixed(flowOut, sizeof(flowOut), (filterOut_[slotTo] - filterOut_[slotFrom]) / seconds, 1);
  }

  char lag[12] = "-", plateau[12], slope[12], noiseRaw[12], noiseFiltered[12], peakR[12], peakF[12];
  if (levels > 0) formatFixed(lag, sizeof(lag), lagSum / levels * 1000.0f, 0);   // in ms
  formatFixed(plateau, sizeof(plateau), rawMiddle, 1);
  formatFixed(slope, sizeof(slope), rawSlope, 2);
  formatFixed(noiseRaw, sizeof(noiseRaw), rawNoise * 1000.0f, 0);   // in mbar: the filtered noise is a few
  formatFixed(noiseFiltered, sizeof(noiseFiltered), filteredNoise * 1000.0f, 0);
  formatFixed(peakR, sizeof(peakR), peakRaw / 100.0f, 1);
  formatFixed(peakF, sizeof(peakF), peakFiltered / 100.0f, 1);
  (void)filteredMiddle;
  (void)filteredSlope;
  (void)filteredResidual;
  (void)rawResidual;
  // When the flow of Out becomes significant: the OPV opens. The water of Out over 0.3 s (3 slots of 0.1 s) at or over OPV_OUT_ML_PER_S
  const float OPV_OUT_ML_PER_S = 0.5f;
  const uint16_t slots = (n - 1) / 5;
  char onset[64] = "Out never over 0.5 ml/s";
  for (uint16_t slot = 3; slot <= slots; slot++) {
    if ((filterOut_[slot] - filterOut_[slot - 3]) / (3 * 5 * dt) >= OPV_OUT_ML_PER_S) {
      char at[12], bar[12];
      formatFixed(at, sizeof(at), slot * 5 * dt, 1);
      formatFixed(bar, sizeof(bar), filterFiltered_[slot * 5] / 100.0f, 1);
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
  const int16_t *values = filtered ? filterFiltered_ : filterRaw_;
  int used = snprintf(line2_, sizeof(line2_), "CAL FILTER %s 40 ms from %u:", filtered ? "filt" : "raw", (unsigned)first);
  for (uint16_t i = first; i < first + DUMP_VALUES_PER_LINE && i * 2 < filterCount_ && used > 0 && (size_t)used < sizeof(line2_) - 8; i++) {
    used += snprintf(line2_ + used, sizeof(line2_) - used, " %d", (int)values[i * 2]);
  }
  dumpLine_++;
  return line2_;
}
