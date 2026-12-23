/*
  PumpDimmer: the dimmer of the pump, a RobotDyn DimmerLink in I2C mode (address 0x50) on the bus of platform/I2cBus.h (D1 = SDA,
  D0 = SCL). See "The pump dimmer" in docs/DOCUMENTATION.md. I2C and not UART: in UART the module hung when it was asked something
  while the pump ran (2026-11-29, after 12 s at one frame a second); in I2C it held 60 s at 20 register reads a second.

  The pump SSR is AFTER the dimmer (between its OUT and the pump): the SSR says whether the pump runs, the dimmer at which power. The
  extraction decides both: PumpController (pump/) switches the SSR and holds the level (ExtractionController::pumpLevel()); the machine passes it to setLevel() and
  calls update() on every pass of the loop.

  update() makes ONE bus transaction at most (1 to 2 ms): an operation is cut in steps, DIMMER_STEP_MS apart.
    - Reading a register: its address written, one byte read, twice, the second byte kept (a read of this module answers the register
      asked the time before).
    - Setting the level: register 0x10 written, read back after DIMMER_SET_WAIT_MS, confirmed within DIMMER_LEVEL_TOLERANCE (50 % reads
      back 49). It is done whenever the level asked is not the one confirmed; a new level replaces the one that waits.
    - Every DIMMER_CHECK_MS the frequency (0x20) and the level (0x10) are read in turn: a module that lost its level (it restarted)
      gets it again.
    - A module that started before the mains gives 0 Hz: it is reset (command register 0x01 = 0x01, at most every
      DIMMER_RESET_EVERY_MS, nothing sent for DIMMER_RESET_WAIT_MS) and measures the mains again. A single 0 between good readings
      resets nothing: after a good one, two in a row are needed.
    - A failed operation (no acknowledge, or a value that makes no sense) is tried again after DIMMER_RETRY_MS.
    - SILENT: no good operation for DIMMER_SILENT_MS and DIMMER_SILENT_MISSED failed in a row. The machine then stops the pump
      (silent()). The driver keeps asking, every DIMMER_SILENT_RETRY_MS: a good answer ends the silence.
  ready(): a frequency of 45 to 65 Hz was read in the last DIMMER_OFFLINE_MS.
*/

#pragma once

#include <stdint.h>

class PumpDimmer {
  public:
    void begin();
    void setLevel(uint8_t percent) { target_ = percent > 100 ? 100 : percent; }
    bool update(uint32_t now);   // true: the bus was used in this pass, nobody else may use it

    bool ready(uint32_t now) const;
    bool silent() const { return silent_; }            // the module does not answer any more (see above)
    // The line of the command d of the serial console (SerialConsole.h), printed by the machine through ConsoleOut (never blocking)
    void takeStatus(uint32_t now, char *line, uint16_t size) const;
    uint8_t frequency() const { return frequency_; }   // the last frequency read (Hz), 0 before any (read by the tests only)
    int16_t level() const { return applied_; }         // the level confirmed by the module (%), -1 if not known

  private:
    enum Operation : uint8_t { OP_NONE, OP_SET, OP_FREQUENCY, OP_LEVEL };

    void start(Operation operation);
    void step(uint32_t now);
    void succeed(uint8_t value, uint32_t now);
    void fail(uint32_t now);

    uint8_t target_ = 0;
    int16_t applied_ = -1;          // the level the module confirmed, -1 if not known
    uint8_t sentLevel_ = 0;         // the level of the OP_SET in progress
    uint8_t frequency_ = 0;
    uint32_t frequencyAt_ = 0;      // when a good frequency was read
    bool frequencyGood_ = false;    // one was ever read

    Operation operation_ = OP_NONE;
    uint8_t step_ = 0;              // the next transaction of the operation
    uint32_t nextAt_ = 0;           // no transaction before
    uint32_t checkAt_ = 0;          // the next frequency / level read
    bool checkLevel_ = false;       // the next read is the level (else the frequency)

    bool setTurnTaken_ = false;     // a level not confirmed is set again and again: a due check gets its turn in between (the 0 Hz)

    bool resetPending_ = false;     // the reset is sent on the next pass that can
    bool resetDone_ = false;
    uint32_t resetAt_ = 0;
    uint32_t answerAt_ = 0;         // the last good operation (or the start, or the end of the wait of a reset)
    uint8_t missed_ = 0;            // operations failed in a row
    bool silent_ = false;

    uint32_t operations_ = 0;       // operations started
    uint32_t lost_ = 0;             // of them, failed
    uint16_t resets_ = 0;           // resets sent (0 Hz)
    uint16_t silences_ = 0;         // times the module went silent
};
