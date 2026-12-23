/*
  Perf: a tiny trace of the time the machine spends in a few places, to find what blocks the loop (the screen animations and the
  heater need a pass every few milliseconds). Three categories are measured with micros():
    LOOP    one pass of CoffeeMachine::update(), the serial console included (the journal goes out in pieces; the pass
            that prints the line of p counts in the next one)
    SCREEN  the drawing, ScreenController::update()
    FLASH   one block operation of the data flash (erase + program of 1 KB, see storage/Flash.h)
    PUMP    the passes of the loop that ran while the pump was on (the pressure control needs them regular): their number and the
            longest one, so that a long pass of the idle machine (screen, flash) does not hide it
  For each one the trace keeps the number of times and the longest time since the last reset. The serial console prints it with the
  command p (console/SerialConsole.h) and resets the maxima. Costs a few microseconds per pass.

  The TASKS of a pass are measured one by one too (asked by the user 2026-12-09: to know which ones are long, before keeping them away
  from the steps of the pump regulation): the longest time of each, over all the passes and over those with the pump on. The console
  is part of it, though it is not counted in the pass (LOOP).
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

// The tasks of a pass of CoffeeMachine::update(), in their order
enum PerfTask : uint8_t {
  TASK_CONSOLE,      // the serial console: the commands, their answers (the journal: j), the settings lines, the weights
  TASK_INPUTS,       // the encoder, the buttons, the steam switch; an extraction they start (it writes the settings first)
  TASK_PRESSURE,     // the windows of the transducer, filtered; the overpressure safety
  TASK_EXTRACTION,   // the extraction (phases, regulation, volumes, journal recording), the cooldown, the calibration
  TASK_DIMMER,       // the pump dimmer (I2C)
  TASK_RECALL,       // the data flash read for a past coffee shown again: their list, or one of them
  TASK_FLASH,        // the writes of the data flash that are due (settings, journal, curves)
  TASK_PROBE,        // the temperature probe (MAX31865, SPI)
  TASK_HEATER,       // the standby and the heater
  TASK_SHOW,         // what the screen shows (the values given to it)
  TASK_SCREEN,       // the drawing
  TASK_GRAPH,        // the graph of the pressure on the result screen alone: a part of TASK_SCREEN (asked by the user 2026-12-23)
  TASK_RING,         // the ring around the screen alone (progress arc, settings mode): a part of TASK_SCREEN too
  TASK_COUNT
};

// The time of one run of a task, in microseconds
void perfTask(PerfTask task, uint32_t micros);

// The end of a pass: its task times count with the pump on when pumpPass (the same rule as PERF_LOOP_PUMP: the pump ran from the
// start of the pass to its end), else only in the maxima of all the passes
void perfEndTasks(bool pumpPass);

// The line for the console, without a newline: the longest time of each task, over all the passes and (in brackets) over those with
// the pump on, then the maxima are reset:
//   TASKS max ms (pump on) | console 0.3 (0.2) | inputs 0.1 (0.1) | ... | screen 57.1 (12.0) | graph 9.8 (0.0) | ring 2.1 (2.1)
// Returns the length; never more than size bytes (size 400 is enough).
size_t perfTakeTaskLine(char *out, size_t size);

// Measures the time of the block that contains it, as one run of that task
class TaskScope {
  public:
    explicit TaskScope(PerfTask task) : task_(task), start_(micros()) {}
    ~TaskScope() { perfTask(task_, (uint32_t)(micros() - start_)); }
  private:
    PerfTask task_;
    uint32_t start_;
};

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
