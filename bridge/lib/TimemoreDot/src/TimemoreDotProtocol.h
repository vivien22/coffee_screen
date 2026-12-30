/*
  TimemoreDotProtocol: the wire protocol of the Timemore Dot (TES017) scale, with no Arduino and no Bluetooth in it (so it is
  tested on the PC: test/run.sh).

  Every frame, in both directions, is big-endian:

      A5 5A | class | type | payload length (2 bytes) | payload | CRC (2 bytes)

  The CRC is CRC-16/MODBUS (initial value 0xFFFF, reflected polynomial 0xA001, no final XOR) over all the bytes before it. The
  commands written to the scale carry it. The notifications of the scale do not: its firmware leaves 00 00 there, so the parser
  trusts the magic bytes and the length only (Frame::crcValid tells whether the CRC happens to be right).

  Written to the command characteristic (FFF2), class 0x03:
      0x0D           tare
      0x02 [1|2|3]   timer start | stop | reset
      0x06 [unit]    weight unit, 0 = gram
      0x08 [01 00]   standard weighing mode
      0x0B           power off
  Class 0x02 is a query: the type names what to read back (0x05 = battery).

  Notified on the weight characteristic (FFF1), class 0x01 (spontaneous) or 0x02 (answer to a query):
      0x01  weight: int32 in tenths of g, flow: int16 in tenths of g/s, timer: uint16 in seconds, then one overload byte (1: limit exceeded)
      0x06  weight unit: 0 gram, 1 ounce (sent when it changes; the library asks for grams again, see UnitGuard)
      0x05  battery: a percentage (second payload byte, or the first one if there is only one)

  The same frames are used by the Basic 3 (TES016): the Beanconqueror app drives it, and the Dot, with the same code (same service FFF0,
  same characteristics, same frames, same CRC); isBasic3Name() recognises the name it advertises. The older "Timemore Scale" has another
  protocol (see README.md, "Other Timemore scales"): it is not handled here.

  References: Timemore "Black Mirror SCALE BLE Protocol" v1.0.3 (open-scale-protocol), the Decaid plugin for the Dot, the Dot
  driver of esp-arduino-ble-scales as used by GaggiMate (MIT), and the Dot / Basic 3 drivers of Beanconqueror (GPL-3.0: read, not copied).
  See README.md.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>

namespace timemore_dot {

static const uint8_t MAGIC_1 = 0xA5;
static const uint8_t MAGIC_2 = 0x5A;
static const size_t HEADER_LENGTH = 6;     // magic (2), class, type, payload length (2)
static const size_t TRAILER_LENGTH = 2;    // CRC
static const size_t MAX_PAYLOAD_LENGTH = 64;   // real frames carry 9 bytes at most: anything longer is a desynchronisation
static const size_t MAX_FRAME_LENGTH = HEADER_LENGTH + MAX_PAYLOAD_LENGTH + TRAILER_LENGTH;

enum FrameClass : uint8_t {
  CLASS_REPORT = 0x01,    // spontaneous report of the scale
  CLASS_QUERY = 0x02,     // a query to the scale, or the answer of the scale to it
  CLASS_COMMAND = 0x03    // a command to the scale
};

enum CommandType : uint8_t {
  CMD_TIMER = 0x02,
  CMD_UNIT = 0x06,
  CMD_MODE = 0x08,
  CMD_POWER_OFF = 0x0B,
  CMD_TARE = 0x0D
};

enum QueryType : uint8_t {
  QUERY_BATTERY = 0x05
};

enum ReportType : uint8_t {
  REPORT_WEIGHT = 0x01,
  REPORT_BATTERY = 0x05,
  REPORT_UNIT = 0x06
};

enum WeightUnit : uint8_t {
  UNIT_GRAM = 0x00,
  UNIT_OUNCE = 0x01
};

enum TimerAction : uint8_t {
  TIMER_START = 0x01,
  TIMER_STOP = 0x02,
  TIMER_RESET = 0x03
};

// CRC-16/MODBUS
uint16_t crc16(const uint8_t *data, size_t length);

// Builds a whole frame (header, payload, CRC) in out. Returns its length, 0 if the payload is too long or out too small.
size_t buildFrame(uint8_t frameClass, uint8_t type, const uint8_t *payload, size_t payloadLength, uint8_t *out, size_t outSize);

// A frame taken from the stream of the scale
struct Frame {
  uint8_t frameClass = 0;
  uint8_t type = 0;
  uint16_t payloadLength = 0;
  uint8_t payload[MAX_PAYLOAD_LENGTH];
  bool crcValid = false;   // the CRC that came with it is the right one (the Dot does not send one: usually false)
};

// The notifications are a stream of bytes: a frame can be split across several packets, or share one with the next frame.
// feed() the bytes as they come, then call next() until it returns false. Garbage before a frame is skipped.
class FrameParser {
  public:
    void reset() { length_ = 0; }
    void feed(const uint8_t *data, size_t length);
    bool next(Frame &frame);   // true: a frame was taken (and removed from the buffer)

  private:
    uint8_t buffer_[2 * MAX_FRAME_LENGTH];
    size_t length_ = 0;
    void drop(size_t count);
};

struct WeightReport {
  float grams = 0.0f;
  float gramsPerSecond = 0.0f;   // in grams per second when the unit is gram (the library forces it)
  uint16_t timerSeconds = 0;     // the timer of the scale, in seconds
  uint8_t flags = 0;             // byte 8 of the payload, 0 if absent; overload (1 when the positive or negative limit is exceeded)

  bool overloaded() const { return (flags & 1) != 0; }
};

// False if the frame is not a weight report
bool decodeWeight(const Frame &frame, WeightReport &report);

// False if the frame is not a battery report or the value is not a percentage
bool decodeBattery(const Frame &frame, uint8_t &percent);

// False if the frame is not a unit report (notification or answer to a query) with a known unit
bool decodeUnit(const Frame &frame, uint8_t &unit);

// Keeps the scale in grams: the weight and the flow are only right in that unit. onFrame() takes every frame of the scale. While
// wrongUnit() is true the samples must not be used, and the "gram" command must be sent each time shouldSendGram() says so. The
// guard is released by a "gram" unit report, or by the scale accepting a unit command.
class UnitGuard {
  public:
    static const uint32_t RETRY_MS = 1000;
    void reset() { wrongUnit_ = false; sent_ = false; }
    void onFrame(const Frame &frame);
    bool wrongUnit() const { return wrongUnit_; }
    bool shouldSendGram(uint32_t nowMs);   // true at once, then every RETRY_MS while the unit is still wrong

  private:
    volatile bool wrongUnit_ = false;   // set by onFrame() (Bluetooth task), read by the loop
    bool sent_ = false;
    uint32_t sentMs_ = 0;
};

// A link that is still open but says nothing any more: the Dot sends some 10 weights a second, also at rest (9.5 measured, 2026-12-30).
// Without it a scale that hangs stayed "connected" for ever, with its last weight, and the scale was no longer looked for.
class MuteGuard {
  public:
    static const uint32_t MUTE_MS = 10000;
    void heard(uint32_t nowMs) { heardMs_ = nowMs; }   // anything received (Bluetooth task), and the start of the link
    // True once every MUTE_MS of silence. Signed: heard() can come from the other task with a later time than nowMs
    bool shouldLeave(uint32_t nowMs) {
      if ((int32_t)(nowMs - heardMs_) < (int32_t)MUTE_MS) {
        return false;
      }
      heardMs_ = nowMs;
      return true;
    }

  private:
    volatile uint32_t heardMs_ = 0;
};

// The name that the Dot advertises: "TIMEMORE_Dot..." (any case), or the model code "TES017" somewhere in it
bool isDotName(const char *name);

// The name of the Basic 3 (TES016): contains "basic3" or "basic 3", or "timemore" and "basic" (the rule of Beanconqueror). Same protocol as the
// Dot; the library does not connect to it by itself (give its address to begin()).
bool isBasic3Name(const char *name);

}  // namespace timemore_dot
