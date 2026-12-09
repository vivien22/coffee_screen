/*
  Perf: a tiny trace of the time the machine spends in a few places, to find what blocks the loop (the screen animations and the
  heater need a pass every few milliseconds). Three categories are measured with micros():
    LOOP    one pass of CoffeeMachine::update() (without the serial console: printing the line is not a pass of the machine)
    SCREEN  the drawing, ScreenController::update()
    FLASH   one block operation of the data flash (erase + program of 1 KB, see settings/Flash.h)
    PUMP    the passes of the loop that ran while the pump was on (the pressure control needs them regular): their number and the
            longest one, so that a long pass of the idle machine (screen, flash) does not hide it
  For each one the trace keeps the number of times and the longest time since the last reset. The serial console prints it with the
  command p (drivers/SerialConsole.h) and resets the maxima. Costs a few microseconds per pass.
*/

#pragma once
#include <Arduino.h>

static const uint8_t HISTOGRAM_BUCKETS = 6;   // of the passes with the pump on, see perfTakeLine()

enum PerfCategory : uint8_t { PERF_LOOP, PERF_SCREEN, PERF_FLASH, PERF_LOOP_PUMP, PERF_COUNT };

// One measure of that category, in microseconds
void perfRecord(PerfCategory category, uint32_t micros);

// The line for the console, without a newline:
//   PERF loop avg 0.42 sd 0.31 max 12.3 ms | screen avg 0.10 sd 0.50 max 9.8 ms | flash 3 ops max 45.1 ms | pump 120 passes loop avg 0.40 sd 0.30 max 8.2 ms
//   | pump hist ms <1:20000 1-2:600 2-5:200 5-10:20 10-20:5 >=20:0   (the passes with the pump on, by duration: how often a long one happens)
// (avg = mean, sd = standard deviation; each measure only adds to a count, a sum and a sum of squares, integers: no cost to speak of)
// then the counters are reset. Integers only. Returns the length; never more than size bytes (size 260 is enough).
size_t perfTakeLine(char *out, size_t size);

// Measures the time of the block that contains it (the destructor records it)
class PerfScope {
  public:
    explicit PerfScope(PerfCategory category) : category_(category), start_(micros()) {}
    ~PerfScope() {
      const uint32_t elapsed = (uint32_t)(micros() - start_);
      perfRecord(category_, elapsed);
      if (alsoRecord_) {
        perfRecord(also_, elapsed);
      }
    }
    // The same time is recorded in a second category too (e.g. PERF_LOOP_PUMP while the pump is on)
    void also(PerfCategory category) { also_ = category; alsoRecord_ = true; }
  private:
    PerfCategory category_;
    PerfCategory also_ = PERF_COUNT;
    bool alsoRecord_ = false;
    uint32_t start_;
};
