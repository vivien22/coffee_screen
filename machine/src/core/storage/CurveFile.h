/*
  CurveFile: the curve of ONE coffee on the ESP32, from its recording to its file. Each value has its own period, and the file says how to read itself: a period,
  a unit or a new value can change later, the files already written stay readable (this reader, web/journal_viewer.html, tools/journal/curve_file.py).

  The file (little endian):
     0  "CRV1"                4
     4  CRC-32 of the rest    4    from the byte 8 to the end
     8  size of the file      4
    12  version               1    CURVE_FILE_VERSION. Another one is not read: only for a change that the table below cannot say
    13  number of the coffee  1    the sequence of its line
    14  number of series      1
    15  0                     1
    16  mark of its line      4    curveMark(): a file left in the place of an older coffee does not pass for the curve of a newer one
    20  start of the coffee   4    seconds since 1970, UTC; 0 = not known (no network since the power came)
    24  one entry per series  10   id 1 | type 1 (low half: bytes per value, 0x10: signed) | divisor 2 | period 2 (ms) | count 2 | none 2
        then the values of each series, one series after the other, in the order of the table

  The value number i of a series is the one at (i + 1) x period ms after the push (the pauses of the extraction not counted); value / divisor gives the unit
  below; `none` = there was nothing to read then. A series that the coffee did not have is not in the file.

    series                      period   type  divisor
    pressure (bar)               50 ms   u16   100
    level of the pump (%)        50 ms   u8    1
    water In, Out (ml)          100 ms   u16   40     since the start. 0.025 ml: under one pulse of either sensor (0.085 and 0.033 ml), up to 1638 ml
    weight (g)                  100 ms   s16   10     since the start. What the scale gives
    setpoint of the pressure    100 ms   u8    10     0 = no phase regulates it
    temperature (C)             500 ms   u16   100
    power of the heater (%)     500 ms   u8    1

  So 136 bytes per second: 12.3 KB for 90 s, 17.8 KB at most (CURVE_FILE_MS).

  The screen draws points of 500 ms, as on the Nano R4, and draws the SAME ones: a value is kept on the same side of the rounding of the Nano R4 as the measure
  was (nested() in the .cpp), so what is read back from a file is to the unit what FlowRecorder had (test/test_xiao_curves.cpp).
*/

#pragma once
#include <Arduino.h>
#include "JournalLine.h"

// The whole of the longest coffee: DURATION_MAX, then the last drops until its line is made (SCALE_SETTLE_MS), and some seconds to spare
static const uint32_t CURVE_FILE_MS = DURATION_MAX * 1000UL + SCALE_SETTLE_MS + 5000UL;
static const uint32_t CURVE_TICK_MS = 50;                 // the shortest period: every other one is a multiple of it
static const uint16_t CURVE_TICKS = CURVE_FILE_MS / CURVE_TICK_MS;

static const uint8_t CURVE_FILE_VERSION = 1;
static const size_t CURVE_FILE_HEADER = 24;
static const size_t CURVE_FILE_ENTRY = 10;

enum CurveFileSeries : uint8_t {   // the ids of the file: never given again to something else
  FILE_PRESSURE = 1, FILE_PUMP, FILE_IN, FILE_OUT, FILE_WEIGHT, FILE_SETPOINT, FILE_TEMPERATURE, FILE_HEATER
};

struct CurveFileKind {
  uint8_t id;
  uint8_t type;
  uint16_t divisor;
  uint16_t period;
  uint16_t none;
  uint8_t flag;       // the CURVE_FLAG_ that says a coffee has it, 0 = every coffee
  constexpr uint8_t bytes() const { return type & 0x0F; }
  constexpr uint16_t most() const { return (uint16_t)(CURVE_FILE_MS / period); }
};
static const uint8_t TYPE_U8 = 0x01, TYPE_U16 = 0x02, TYPE_S16 = 0x12;

// To change a period (a multiple of CURVE_TICK_MS) or a divisor: here only
static constexpr CurveFileKind CURVE_KINDS[] = {
  {FILE_PRESSURE,    TYPE_U16, 100, 50,  0xFFFF, CURVE_FLAG_PRESSURE},
  {FILE_PUMP,        TYPE_U8,  1,   50,  0xFF,   CURVE_FLAG_PUMP},
  {FILE_IN,          TYPE_U16, 40,  100, 0xFFFF, 0},
  {FILE_OUT,         TYPE_U16, 40,  100, 0xFFFF, 0},
  {FILE_WEIGHT,      TYPE_S16, 10,  100, 0x8000, CURVE_FLAG_WEIGHED},
  {FILE_SETPOINT,    TYPE_U8,  10,  100, 0,      CURVE_FLAG_SETPOINT},
  {FILE_TEMPERATURE, TYPE_U16, 100, 500, 0xFFFF, CURVE_FLAG_HEAT},
  {FILE_HEATER,      TYPE_U8,  1,   500, 0xFF,   CURVE_FLAG_HEAT},
};
static const uint8_t CURVE_KIND_COUNT = sizeof(CURVE_KINDS) / sizeof(CURVE_KINDS[0]);

constexpr size_t curveKindsBytes(uint8_t kind) {
  return kind == CURVE_KIND_COUNT ? 0 : CURVE_KINDS[kind].most() * CURVE_KINDS[kind].bytes() + curveKindsBytes(kind + 1);
}
static const size_t CURVE_FILE_MAX = CURVE_FILE_HEADER + CURVE_KIND_COUNT * CURVE_FILE_ENTRY + curveKindsBytes(0);

// What a line and its file have in common beside the number, which wraps at 256: all of the line but the weight entered afterwards
uint32_t curveMark(JournalEntry line);

// What the machine measures at one moment; nullptr: there is nothing to read
struct CurveMoment {
  float inMl;
  float outMl;
  const float *weightG;
  const float *bar;
  uint8_t pumpLevel;
  const float *setpointBar;
  const float *celsius;
  uint8_t heaterPercent;
};

// A curve in RAM: recorded value by value, then turned into its file where it is
class CurveInRam {
  public:
    void begin(uint32_t startedAt) {                             // startedAt: the date, 0 = not known (WallClock.h)
      ticks_ = 0;
      startedAt_ = startedAt;
    }
    void add(const CurveMoment &now);                            // the next tick
    bool full() const { return ticks_ >= CURVE_TICKS; }
    uint16_t ticks() const { return ticks_; }

    // Once recorded, once per curve: bytes_ becomes the file. flags: what the coffee has (CURVE_FLAG_...)
    void makeFile(uint8_t sequence, uint32_t mark, uint8_t flags);
    const uint8_t *bytes() const { return bytes_; }
    size_t size() const { return size_; }
    uint8_t sequence() const { return bytes_[13]; }

  private:
    uint16_t ticks_ = 0;
    uint32_t startedAt_ = 0;
    size_t size_ = 0;
    uint8_t bytes_[CURVE_FILE_MAX];
};

// A file read whole in RAM. The bytes stay where they are
class CurveFileReader {
  public:
    // false: damaged, cut, of another version, or not a curve. Nothing else may be asked then
    bool open(const uint8_t *bytes, size_t size);
    uint8_t sequence() const { return bytes_[13]; }
    uint32_t mark() const;

    // The value of a series at this time after the push, as it is in the file. false: none (no such series, nothing to read then, after its end)
    bool value(uint8_t id, uint32_t ms, int32_t &value, uint16_t &divisor) const;

    // The curve as the Nano R4 keeps it, for the screen and the command j: count samples of CURVE_SAMPLE_MS (CURVE_SAMPLES at most, the first ones), in the
    // layout of JournalLine.h. samples: CURVE_BYTES bytes
    void toSamples(uint8_t *samples, uint16_t &count, uint8_t &flags) const;

  private:
    const uint8_t *entry(uint8_t id, const uint8_t *&values) const;   // nullptr: the file has no such series
    const uint8_t *bytes_ = nullptr;
};
