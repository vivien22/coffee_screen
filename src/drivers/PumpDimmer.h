/*
  PumpDimmer: the dimmer of the pump, a RobotDyn DimmerLink in UART mode on Serial1 (D0 = RX of the Nano on the TX of the module,
  D1 = TX of the Nano on its RX, DIMMER_BAUD 8N1). See "The pump dimmer" in docs/DOCUMENTATION.md.

  The pump SSR is AFTER the dimmer (between its OUT and the pump): the SSR says whether the pump runs, the dimmer at which power. The
  extraction sets the SSR itself and gives the level (ExtractionController::pumpLevel()); the machine passes it to setLevel() and
  calls update() on every pass of the loop.

  Never blocks: one exchange at a time, a frame is sent and its answer is read on the next passes (DIMMER_ANSWER_MS at most).
  Frames: 02 53 00 L sets the level (answer 00), 02 52 the mains frequency (answer 00 F), 02 47 00 the level (answer 00 L), 02 58 a
  software reset (no answer). A lost or wrong answer is tried again after DIMMER_RETRY_MS (bytes are lost when the USB serial is
  written while an answer arrives).
    - The level is sent whenever it differs from the one the module confirmed.
    - Every DIMMER_CHECK_MS the frequency and the level are read in turn: a module that lost its level (it restarted) gets it again.
    - The module calibrates on the mains when it starts: started before the mains reached its L / N, it answers 0 Hz. It is then
      reset (02 58, at most every DIMMER_RESET_EVERY_MS) and measures again. Started without the mains it does not answer at all.
  ready(): a frequency of 45 to 65 Hz was read in the last DIMMER_OFFLINE_MS. A dimmer that is not ready does not run the pump: the
  extraction then stops on its no-flow safety.
*/

#pragma once

#include <stdint.h>

class PumpDimmer {
  public:
    void begin();
    void setLevel(uint8_t percent) { target_ = percent > 100 ? 100 : percent; }
    void update(uint32_t now);

    bool ready(uint32_t now) const;
    void printStatus(uint32_t now) const;   // the line of the command d of the serial console (SerialConsole.h)
    uint8_t frequency() const { return frequency_; }   // the last frequency read (Hz), 0 before any
    int16_t level() const { return applied_; }         // the level confirmed by the module (%), -1 if not known

  private:
    enum Exchange : uint8_t { EXCHANGE_NONE, EXCHANGE_SET, EXCHANGE_FREQUENCY, EXCHANGE_LEVEL, EXCHANGE_RESET };

    void send(Exchange exchange, const uint8_t *frame, uint8_t length, uint8_t answerLength, uint32_t now);
    void finish(uint32_t now);

    uint8_t target_ = 0;
    int16_t applied_ = -1;          // the level the module confirmed, -1 if not known
    uint8_t frequency_ = 0;
    uint32_t frequencyAt_ = 0;      // when a good frequency was read
    bool frequencyGood_ = false;    // one was ever read
    Exchange exchange_ = EXCHANGE_NONE;
    uint8_t sentLevel_ = 0;
    uint8_t answer_[4];
    uint8_t answerLength_ = 0;      // the length of a complete answer
    uint8_t received_ = 0;
    uint32_t sentAt_ = 0;
    uint32_t quietUntil_ = 0;       // nothing is sent before (after a lost answer, after a reset)
    uint32_t checkAt_ = 0;          // the next frequency / level read
    bool checkLevel_ = false;       // the next read is the level (else the frequency)
    bool resetDone_ = false;
    uint32_t resetAt_ = 0;
    uint32_t exchanges_ = 0;        // frames sent that wait for an answer
    uint32_t lost_ = 0;             // of them, answers lost, short or wrong
    uint16_t resets_ = 0;           // resets sent (0 Hz)
};
