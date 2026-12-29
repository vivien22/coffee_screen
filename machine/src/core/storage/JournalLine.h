/*
  JournalLine: what a line of the journal says, and the curve of a coffee as the screen and the console read it: one sample every CURVE_SAMPLE_MS.
  Both boards share it; each keeps the lines and the curves in its own way (JournalR4.h, JournalXiao.h).
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../common/model/ExtractionState.h"

// Why the extraction ended (the first reason wins: the end of a flush does not replace it)
enum EndReason : uint8_t {
  END_NONE = 0,
  END_TARGET,      // the target volume was reached (AUTO)
  END_USER,        // the start / stop button
  END_NO_WATER,    // the no-flow safety: no water entering the boiler
  END_MAX_TIME,    // the maximum duration of an extraction (DURATION_MAX)
  END_TIMER,       // the last timed phase of the profile elapsed (not the timeout of an "Auto" pre-infusion: the extraction goes on)
  END_DIMMER,      // the pump dimmer stopped answering (drivers/PumpDimmer.h, silent)
  END_OVERPRESSURE, // the pressure reached PRESSURE_MAX_BAR (drivers/PressureSensor.h)
  END_NO_BASKET,   // a utility: the pressure did not rise, the blind basket is not there. Never in a line: a utility has none
  END_BUTTONS      // the buttons were not read any more (platform/Contacts.h, platformContactsLost())
};

// 20 bytes, written as they are (packed: the same size on every board), one field per value (asked by the user 2026-12-08: as plain as
// possible, rather than values packed in bits). What is measured to the tenth is ONE number of tenths on 16 bits.
struct __attribute__((packed)) JournalEntry {
  // ----- Which extraction, how it ended -----
  uint8_t sequence;      // number of the extraction, from 0, wraps at 256: gives the order
  uint8_t reason;        // EndReason
  uint8_t phase;         // ExtractionState it was in when it ended (PREINFUSION, PREINFUSION_WAIT, RUNNING)
  uint8_t profile;       // the slot of the profile it ran (ShotProfile::slot, 0 = the AUTO profile)
  uint8_t weighed : 1;   // started on the weight of the scale: its curve has the weight too
  uint8_t pressure : 1;  // the pressure transducer was read: its curve has the pressure too
  uint8_t slowPass : 6;  // the longest loop pass with the pump running, in steps of SLOW_PASS_STEP_MS (0 = also the entries before 2026-12-09)
  // ----- The settings it used -----
  uint8_t target;        // target volume (ml)
  uint8_t preinfusion;   // pre-infusion volume (ml)
  uint8_t wait;          // wait time (s)
  // ----- What was measured -----
  uint8_t duration;      // duration of the extraction (s)
  uint16_t inTenths;     // water counted by the In sensor, in tenths of ml
  uint16_t outTenths;    // water counted by the Out sensor, in tenths of ml
  uint8_t loss;          // the loss (CAL) used, in ml, rounded (up to 255: LOSS_MAX_ML is 200)
  uint16_t cupTenths;    // final volume in the cup, in tenths of ml (In - Out - loss) or of g (weighed by the scale)
  uint8_t cal;           // the cup weight (g = ml) entered in CAL and validated, 0 = not entered
  uint8_t delay100;      // the delay of the stop before the target, in hundredths of a second of flow (255: 2.55 s or more)
  uint8_t tempStart;     // temperature shown at the start of the extraction (degrees C)
  uint8_t tempEnd;       // temperature shown when the entry was written (a few seconds after the end)
};
static_assert(sizeof(JournalEntry) == 20, "the layout of the journal in the data flash");

// Did the coffee go to its end: its target reached (the weight or the volume), or the last phase of its profile over (the 80 s of "Adaptive")?
// The recall of the past coffees keeps these only (asked by the user 2026-12-24), as the box "only complete coffees" of the journal page does
// (wentToItsEnd() in web/journal_viewer.html): one rule, to be changed on both sides.
inline bool wentToItsEnd(const JournalEntry &line) { return line.reason == END_TARGET || line.reason == END_TIMER; }

// A coffee whose last phase was over before its target: the tag TIME of the screen. Not "Manual", "Time" or a utility (all EXTRACTION_MANUAL), whose
// duration is their usual end. phase: the one it was in when it ended.
inline bool coffeeEndedOnTime(uint8_t reason, uint8_t phase) { return reason == END_TIMER && phase != EXTRACTION_MANUAL; }

// The longest pass of the loop (CoffeeMachine::update(), the console included) while the pump ran, kept in the entry in steps of 2 ms (6 bits:
// 0..126 ms, more is kept as 126). The line of the journal says it whenever it is not 0 (0 = no pump pass, or an entry before 2026-12-09).
static const uint8_t SLOW_PASS_STEP_MS = 2;
static const uint8_t SLOW_PASS_MAX_STEPS = 63;

static const uint16_t CURVE_BYTES = 8 * CURVE_SAMPLES;         // the most data of one curve: In, Out, pressure, weight, pump, setpoint, temperature and heater
// The flags of a record: which values it has beside In and Out
static const uint8_t CURVE_FLAG_WEIGHED = 0x01;
static const uint8_t CURVE_FLAG_PRESSURE = 0x02;
static const uint8_t CURVE_FLAG_PUMP = 0x04;
static const uint8_t CURVE_FLAG_SETPOINT = 0x08;
static const uint8_t CURVE_FLAG_HEAT = 0x10;                   // temperature and heater power
static const uint8_t CURVE_FLAGS_KNOWN = 0x1F;                 // a record with another one is not read

// These values, one byte per sample each, in their order in a record (after In and Out), and the flag that says a record has them. This
// order is known here only: the recorder, the journal and the console go through curveSeriesStart() (JournalText.cpp adds a label to each).
enum CurveSeries : uint8_t { SERIES_PRESSURE, SERIES_WEIGHT, SERIES_PUMP, SERIES_SETPOINT, SERIES_TEMPERATURE, SERIES_HEATER, CURVE_SERIES };
static const uint8_t CURVE_SERIES_FLAG[] = {CURVE_FLAG_PRESSURE, CURVE_FLAG_WEIGHED, CURVE_FLAG_PUMP, CURVE_FLAG_SETPOINT, CURVE_FLAG_HEAT, CURVE_FLAG_HEAT};
static_assert(sizeof(CURVE_SERIES_FLAG) == CURVE_SERIES, "a flag for every series");
static_assert(CURVE_BYTES == (2 + CURVE_SERIES) * CURVE_SAMPLES, "room for every series");

// Where a series starts in the data of a curve of count samples with these flags
inline uint16_t curveSeriesStart(uint16_t count, uint8_t flags, uint8_t series) {
  uint16_t start = (uint16_t)(2 * count);
  for (uint8_t before = 0; before < series; before++) {
    if (flags & CURVE_SERIES_FLAG[before]) {
      start = (uint16_t)(start + count);
    }
  }
  return start;
}
inline uint16_t curveDataBytes(uint16_t count, uint8_t flags) { return curveSeriesStart(count, flags, CURVE_SERIES); }

// The temperature of a sample (the one SHOWN: probe - offset) in one byte: steps of 0.5 C from 20 C (20.5 .. 147.5), 0 = no reading
static const uint8_t CURVE_TEMPERATURE_ZERO_C = 20;
inline uint8_t curveTemperatureByte(float celsius) {
  const float steps = (celsius - CURVE_TEMPERATURE_ZERO_C) * 2.0f + 0.5f;
  return steps < 1.0f ? 1 : (steps > 255.0f ? 255 : (uint8_t)steps);
}
static_assert(CURVE_SAMPLES < 255, "the number of samples is one byte and 255 (blank) means no curve");

// The name a line of the journal keeps when the slot of its profile went to another one, or when that profile was renamed (the ESP32:
// storage/ProfileFilesXiao.h). None on the Nano R4, whose slots never change hands.
class JournalNames {
  public:
    virtual const char *nameOf(const JournalEntry &entry) const = 0;   // nullptr: the profile that has the slot now
  protected:
    ~JournalNames() {}
};
void journalUseNames(const JournalNames *names);
const char *journalKeptName(const JournalEntry &entry);   // nullptr too without names
