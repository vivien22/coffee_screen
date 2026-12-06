/*
  Journal: the last JOURNAL_COUNT (50) AUTO extractions, kept in the EEPROM (a ring: the oldest one is overwritten). One entry per
  extraction, written when its values are final: how it ended and why, the volumes counted by the flow sensors, the final volume,
  the loss, the delay of the stop, the temperatures and the settings it used. The weight of the cup entered in the CAL parameter
  is added to the entry afterwards (setLastCal), only if it was changed: otherwise the field stays 0. The MANUAL extractions are not kept. It is read
  over the USB serial line: the machine answers the letter j (drivers/SerialConsole.cpp). Nothing else in the machine shows or uses it.

  EEPROM layout (the data flash of the R4 holds 8192 bytes), from the settings (addresses 0..21):
    24                    next slot of the journal (1 byte)                    JOURNAL_ADDRESS (Journal.cpp)
    25 .. 824             JOURNAL_COUNT (50) entries of 16 bytes
    825 .. 8084           CURVE_COUNT (20) slots of 3 + 2 x CURVE_SAMPLES (363) bytes: the sequence number of the entry, the number of
                          samples, a checksum, then the samples (In, Out of each, tenths of ml), then in the room they leave the
                          pressure (bit pressure of the entry) and the weight (bit weighed), see curvePressureCount()
    8085 .. 8099          free
    8100 .. 8107          the settings of the phone (settings/Settings.h)
    8110 .. 8126          the log of the restarts (settings/BootLog.h)
    8130 .. 8133          the stop delay learned on the scale (settings/Settings.h)
    8140 .. 8171          the stop delays learned for the profiles 1..8 (settings/Settings.h)
    8180 .. 8183          the zero of the pressure transducer (settings/Settings.h, "c zero")
    the rest              free
  A blank (0xFF) or unknown slot is empty. The curves (the flow In and Out of an extraction, see coffee/FlowRecorder.h) are kept for the
  last CURVE_COUNT extractions. The curve of the entry with sequence number n is in the slot n % CURVE_COUNT (no next slot is stored):
  it is valid only if the header of the slot says n, a number of samples that fits, and the checksum (CRC-8 of the sequence, the count and
  the samples) matches: an older curve, a curve cut by a power failure and the layout of an older version are simply not there.

  The data flash is erased and programmed one block of 1 KB at a time (settings/Flash.h): an entry and the next slot are ONE block
  operation, a curve is one or two (the slot is written in the block that does not hold its header first, the block of the header last).
  The curve is written by stepCurve(), one block operation per call, so that the loop of the machine never waits for more than one.
*/

#pragma once
#include <Arduino.h>
#include "../Config.h"

// Why the extraction ended (the first reason wins: the end of a flush does not replace it)
enum EndReason : uint8_t {
  END_NONE = 0,
  END_TARGET,      // the target volume was reached (AUTO)
  END_USER,        // the start / stop button
  END_NO_WATER,    // the no-flow safety: no water entering the boiler
  END_MAX_TIME,    // the maximum duration of an extraction (DURATION_MAX)
  END_TIMER,       // the last timed phase of the profile elapsed (the timeout of an "Auto" pre-infusion no longer ends the extraction)
  END_DIMMER,      // the pump dimmer stopped answering (drivers/PumpDimmer.h, silent)
  END_OVERPRESSURE // the pressure reached PRESSURE_MAX_BAR (drivers/PressureSensor.h): the last value of the 3 bits of the field
};

// 16 bytes, written as they are (packed: the same size on every board)
struct __attribute__((packed)) JournalEntry {
  uint8_t reason : 3;    // EndReason
  uint8_t weighed : 1;   // started on the weight of the scale: its curve has the weight too (0 in the entries made before 2026-12-05)
  uint8_t phase : 4;     // ExtractionState it was in when it ended (PREINFUSION, PREINFUSION_WAIT, RUNNING)
  uint8_t target;        // target volume (ml) of the settings
  uint8_t preinfusion;   // pre-infusion volume (ml) of the settings
  uint8_t wait : 4;      // wait time (s) of the settings (9 at most, PREINFUSION_WAIT_MAX_SECONDS): a whole byte before 2026-12-06,
                         // so the two fields below are 0 in the older entries
  uint8_t profile : 3;   // the profile it ran (index of PROFILE_LIST, coffee/Profiles.h: 0 = the AUTO profile)
  uint8_t pressure : 1;  // the pressure transducer was read: its curve has the pressure too
  uint8_t duration;      // duration of the extraction (s)
  uint16_t inTenths;     // water counted by the In sensor, in tenths of ml
  uint16_t outTenths;    // water counted by the Out sensor, in tenths of ml
  uint8_t loss;          // the loss (CAL) used, in ml, rounded (up to 255: LOSS_MAX_ML is 200). Quarters of ml before 2026-11-28,
                         // which wrapped above 63.75 ml
  uint8_t cup;           // final volume shown (ml): In - Out - loss
  uint8_t delay100;      // the delay of the stop before the target, in hundredths of a second of flow
  uint8_t tempStart;     // temperature shown at the start of the extraction (degrees C)
  uint8_t tempEnd;       // temperature shown when the entry was written (a few seconds after the end)
  uint8_t sequence;      // number of the extraction, from 0, wraps at 256: gives the order
  uint8_t cal;           // the cup weight (g = ml) entered in CAL and validated, 0 = not entered
};

static const uint8_t JOURNAL_COUNT = 50;
static const uint8_t CURVE_COUNT = 20;
static const uint16_t CURVE_BYTES = 2 * CURVE_SAMPLES;         // In and Out of each sample (tenths of ml)
static const uint8_t CURVE_HEADER_SIZE = 3;                    // sequence, number of samples, checksum
static const uint16_t CURVE_SLOT_SIZE = CURVE_HEADER_SIZE + CURVE_BYTES;
static const uint16_t CURVE_ADDRESS = 24 + 1 + JOURNAL_COUNT * 16;   // just after the entries of the journal (16 bytes each)
// In the room the In / Out samples leave in the slot (the more samples, the less room: the first ones only in a long extraction):
// - the pressure, when the transducer was read (bit pressure of the entry): one byte per sample, the pressure at its end in tenths of
//   bar (2026-12-06). All of them up to CURVE_BYTES / 3 samples (60 s).
// - then the weight of a weighed extraction (bit weighed): one signed byte per sample, the change of the weight in tenths of g. All of
//   them up to CURVE_BYTES / 3 samples (60 s) alone, CURVE_BYTES / 4 (45 s) after the pressure.
static const uint16_t CURVE_WEIGHT_SAMPLES = CURVE_BYTES / 3;
inline uint16_t curvePressureCount(uint16_t count, bool pressure = true) {
  const uint16_t room = (uint16_t)(CURVE_BYTES - 2 * count);
  return !pressure ? 0 : (count < room ? count : room);
}
inline uint16_t curveWeightCount(uint16_t count, bool pressure = false) {
  const uint16_t room = (uint16_t)(CURVE_BYTES - 2 * count - curvePressureCount(count, pressure));
  return count < room ? count : room;
}
static_assert(CURVE_ADDRESS + CURVE_COUNT * CURVE_SLOT_SIZE <= 8192, "the journal and the curves must fit in the 8 KB of the EEPROM");
static_assert(CURVE_SAMPLES < 255, "the number of samples is one byte and 255 (blank) means no curve");

class Journal {
  public:
    // Writes an entry (the sequence is given here): the next slot of the ring. Returns the sequence.
    uint8_t add(JournalEntry entry) const;

    // The cup weight entered in CAL (validated, changed) goes to the last entry: the extraction CAL was offered for.
    void setLastCal(uint8_t cal) const;

    // age 0 = the last extraction, 1 = the one before... Returns false if there is none.
    bool read(uint8_t age, JournalEntry &entry) const;

    // ----- The curves -----
    // The curve of the extraction whose entry has this sequence number (count samples, In and Out of each, see FlowRecorder) goes to its
    // slot (sequence % CURVE_COUNT). samples must stay as it is until stepCurve() has returned false (or flushCurve() was called).
    // Nothing is written here: stepCurve() does it.
    // pressure: curvePressureCount(count) bytes of pressure follow the 2 x count samples; weighed: then curveWeightCount(count, pressure)
    // bytes of weight
    void beginCurve(uint8_t sequence, const uint8_t *samples, uint16_t count, bool weighed = false, bool pressure = false);
    // Writes the next part: ONE block operation of the data flash (the whole curve when its slot is in one block, else the part in the
    // second block, then the part with the header). Returns true while there is more to write.
    bool stepCurve();
    // Writes what remains, at once (before the samples are needed for another curve)
    void flushCurve() { while (stepCurve()) {} }
    bool curvePending() const { return stage_ != STAGE_NONE; }

    // The curve of the extraction with this sequence number, into samples (CURVE_BYTES bytes). Returns false if there is none (blank,
    // another sequence number, too many samples, wrong checksum).
    bool readCurve(uint8_t sequence, uint8_t *samples, uint16_t &count, bool weighed = false, bool pressure = false) const;

  private:
    enum Stage : uint8_t { STAGE_NONE, STAGE_SECOND_BLOCK, STAGE_FIRST_BLOCK };
    Stage stage_ = STAGE_NONE;
    int address_ = 0;                       // of the slot
    uint8_t header_[CURVE_HEADER_SIZE] = {0, 0, 0};
    const uint8_t *samples_ = nullptr;
    uint16_t bytes_ = 0;                    // of the samples (and of the weight)
    int boundary_ = 0;                      // the first address of the second block of the slot (when it has two)
    void writePart(int from, int to) const;   // the bytes of the slot between these addresses
};
