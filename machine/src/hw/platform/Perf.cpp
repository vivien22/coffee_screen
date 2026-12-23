// Perf.cpp: see Perf.h

#include "Perf.h"
#include <stdio.h>

// What is kept for each category: a count, the sum and the sum of the squares of the times (integers: a few cycles per measure, no
// division, no float), and the longest. The mean and the standard deviation are computed only when the line is printed.
static uint32_t counts[PERF_COUNT];
static uint32_t maxima[PERF_COUNT];
static uint64_t sums[PERF_COUNT];
static uint64_t sumsOfSquares[PERF_COUNT];

// How many passes with the pump on took what: under 1 ms, 1-2, 2-5, 5-10, 10-20, 20 and more (the limits in microseconds)
static const uint32_t HISTOGRAM_LIMITS[HISTOGRAM_BUCKETS - 1] = {1000, 2000, 5000, 10000, 20000};
static uint32_t histogram[HISTOGRAM_BUCKETS];

void perfRecord(PerfCategory category, uint32_t micros) {
  counts[category]++;
  sums[category] += micros;
  sumsOfSquares[category] += (uint64_t)micros * micros;
  if (micros > maxima[category]) {
    maxima[category] = micros;
  }
  if (category == PERF_LOOP_PUMP) {
    uint8_t bucket = 0;
    while (bucket < HISTOGRAM_BUCKETS - 1 && micros >= HISTOGRAM_LIMITS[bucket]) {
      bucket++;
    }
    histogram[bucket]++;
  }
}

// microseconds -> "12.3" (milliseconds, one decimal, rounded)
static void tenthsOfMs(char *text, size_t size, uint32_t micros) {
  const uint32_t tenths = (micros + 50) / 100;
  snprintf(text, size, "%lu.%lu", (unsigned long)(tenths / 10), (unsigned long)(tenths % 10));
}

// microseconds -> "0.42" (milliseconds, two decimals, rounded)
static void hundredthsOfMs(char *text, size_t size, uint32_t micros) {
  const uint32_t hundredths = (micros + 5) / 10;
  snprintf(text, size, "%lu.%02lu", (unsigned long)(hundredths / 100), (unsigned long)(hundredths % 100));
}

// The integer square root (the bits from the top: no float, only when the line is printed)
static uint32_t squareRoot(uint64_t value) {
  uint64_t result = 0;
  for (uint64_t bit = (uint64_t)1 << 62; bit != 0; bit >>= 2) {
    if (value >= result + bit) {
      value -= result + bit;
      result = (result >> 1) + bit;
    } else {
      result >>= 1;
    }
  }
  return (uint32_t)result;
}

// "avg 0.42 sd 0.31 max 12.3" of one category (0.00 and 0.0 without a measure)
static void statistics(char *text, size_t size, PerfCategory category) {
  const uint32_t n = counts[category];
  uint32_t mean = 0, deviation = 0;
  if (n > 0) {
    mean = (uint32_t)(sums[category] / n);
    const uint64_t meanOfSquares = sumsOfSquares[category] / n;
    const uint64_t squareOfMean = (uint64_t)mean * mean;
    deviation = squareRoot(meanOfSquares > squareOfMean ? meanOfSquares - squareOfMean : 0);   // the whole microseconds of the mean cost nothing here
  }
  char avg[16], sd[16], max[16];
  hundredthsOfMs(avg, sizeof(avg), mean);
  hundredthsOfMs(sd, sizeof(sd), deviation);
  tenthsOfMs(max, sizeof(max), maxima[category]);
  snprintf(text, size, "avg %s sd %s max %s", avg, sd, max);
}

static uint32_t taskMaxima[TASK_COUNT];
static uint32_t taskMaximaPump[TASK_COUNT];
static uint32_t passTimes[TASK_COUNT];   // the longest run of each task in the pass going on (classed at its end)
static const char *const TASK_NAMES[TASK_COUNT] = {
  "console", "inputs", "pressure", "extraction", "dimmer", "recall", "flash", "probe", "heater", "show", "screen", "graph", "ring"
};

void perfTask(PerfTask task, uint32_t micros) {
  if (micros > taskMaxima[task]) {
    taskMaxima[task] = micros;
  }
  if (micros > passTimes[task]) {
    passTimes[task] = micros;
  }
}

void perfEndTasks(bool pumpPass) {
  for (uint8_t i = 0; i < TASK_COUNT; i++) {
    if (pumpPass && passTimes[i] > taskMaximaPump[i]) {
      taskMaximaPump[i] = passTimes[i];
    }
    passTimes[i] = 0;
  }
}

static void resetTasks() {
  for (uint8_t i = 0; i < TASK_COUNT; i++) {
    taskMaxima[i] = 0;
    taskMaximaPump[i] = 0;
  }
}

size_t perfTakeTaskLine(char *out, size_t size) {
  if (size == 0) {
    resetTasks();   // as perfTakeLine(): the maxima start again even without a line
    return 0;
  }
  size_t length = 0;
  int n = snprintf(out, size, "TASKS max ms (pump on)");
  length = (n < 0) ? 0 : ((size_t)n < size ? (size_t)n : size - 1);
  for (uint8_t i = 0; i < TASK_COUNT && length < size - 1; i++) {
    char all[16], pump[16];
    tenthsOfMs(all, sizeof(all), taskMaxima[i]);
    tenthsOfMs(pump, sizeof(pump), taskMaximaPump[i]);
    n = snprintf(out + length, size - length, " | %s %s (%s)", TASK_NAMES[i], all, pump);
    if (n < 0) {
      break;
    }
    length += ((size_t)n < size - length) ? (size_t)n : size - length - 1;
  }
  resetTasks();
  return length;
}

size_t perfTakeLine(char *out, size_t size) {
  char loop[40], screen[40], pump[40], flash[16];
  statistics(loop, sizeof(loop), PERF_LOOP);
  statistics(screen, sizeof(screen), PERF_SCREEN);
  statistics(pump, sizeof(pump), PERF_LOOP_PUMP);
  tenthsOfMs(flash, sizeof(flash), maxima[PERF_FLASH]);
  const int n = snprintf(out, size, "PERF loop %s ms | screen %s ms | flash %lu ops max %s ms | pump %lu passes loop %s ms | pump hist ms <1:%lu 1-2:%lu 2-5:%lu 5-10:%lu 10-20:%lu >=20:%lu",
                         loop, screen, (unsigned long)counts[PERF_FLASH], flash, (unsigned long)counts[PERF_LOOP_PUMP], pump,
                         (unsigned long)histogram[0], (unsigned long)histogram[1], (unsigned long)histogram[2],
                         (unsigned long)histogram[3], (unsigned long)histogram[4], (unsigned long)histogram[5]);
  for (uint8_t i = 0; i < PERF_COUNT; i++) {
    counts[i] = 0;
    maxima[i] = 0;
    sums[i] = 0;
    sumsOfSquares[i] = 0;
  }
  for (uint8_t i = 0; i < HISTOGRAM_BUCKETS; i++) {
    histogram[i] = 0;
  }
  if (n < 0 || size == 0) {
    return 0;
  }
  return ((size_t)n < size) ? (size_t)n : size - 1;
}
