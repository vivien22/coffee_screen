// TimemoreDotProtocol.cpp: see TimemoreDotProtocol.h

#include "TimemoreDotProtocol.h"
#include <string.h>

namespace timemore_dot {

uint16_t crc16(const uint8_t *data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; i++) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; bit++) {
      crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
  }
  return crc;
}

size_t buildFrame(uint8_t frameClass, uint8_t type, const uint8_t *payload, size_t payloadLength, uint8_t *out, size_t outSize) {
  const size_t total = HEADER_LENGTH + payloadLength + TRAILER_LENGTH;
  if (payloadLength > MAX_PAYLOAD_LENGTH || outSize < total || (payloadLength > 0 && payload == nullptr)) {
    return 0;
  }
  out[0] = MAGIC_1;
  out[1] = MAGIC_2;
  out[2] = frameClass;
  out[3] = type;
  out[4] = (uint8_t)(payloadLength >> 8);
  out[5] = (uint8_t)payloadLength;
  for (size_t i = 0; i < payloadLength; i++) {
    out[HEADER_LENGTH + i] = payload[i];
  }
  const uint16_t crc = crc16(out, HEADER_LENGTH + payloadLength);
  out[HEADER_LENGTH + payloadLength] = (uint8_t)(crc >> 8);
  out[HEADER_LENGTH + payloadLength + 1] = (uint8_t)crc;
  return total;
}

void FrameParser::drop(size_t count) {
  if (count >= length_) {
    length_ = 0;
    return;
  }
  memmove(buffer_, buffer_ + count, length_ - count);
  length_ -= count;
}

void FrameParser::feed(const uint8_t *data, size_t length) {
  if (length > sizeof(buffer_)) {   // more than the buffer holds: only the end can still be the beginning of a frame
    data += length - sizeof(buffer_);
    length = sizeof(buffer_);
  }
  if (length_ + length > sizeof(buffer_)) {
    drop(length_ + length - sizeof(buffer_));   // the oldest bytes go
  }
  memcpy(buffer_ + length_, data, length);
  length_ += length;
}

bool FrameParser::next(Frame &frame) {
  for (;;) {
    // Skip what comes before the first magic byte
    size_t skip = 0;
    while (skip < length_ && buffer_[skip] != MAGIC_1) {
      skip++;
    }
    if (skip > 0) {
      drop(skip);
    }
    if (length_ < HEADER_LENGTH + TRAILER_LENGTH) {
      return false;   // not enough bytes yet (a frame has at least a header and a CRC)
    }
    const size_t payloadLength = ((size_t)buffer_[4] << 8) | buffer_[5];
    if (buffer_[1] != MAGIC_2 || payloadLength > MAX_PAYLOAD_LENGTH) {
      drop(1);   // not a frame start after all: look for the next magic byte
      continue;
    }
    const size_t total = HEADER_LENGTH + payloadLength + TRAILER_LENGTH;
    if (length_ < total) {
      return false;   // the rest of the frame is still to come
    }
    frame.frameClass = buffer_[2];
    frame.type = buffer_[3];
    frame.payloadLength = (uint16_t)payloadLength;
    memcpy(frame.payload, buffer_ + HEADER_LENGTH, payloadLength);
    const uint16_t expected = crc16(buffer_, HEADER_LENGTH + payloadLength);
    const uint16_t received = (uint16_t)((buffer_[total - 2] << 8) | buffer_[total - 1]);
    frame.crcValid = (expected == received);
    drop(total);
    return true;
  }
}

static bool isReport(const Frame &frame) {
  return frame.frameClass == CLASS_REPORT || frame.frameClass == CLASS_QUERY;
}

bool decodeWeight(const Frame &frame, WeightReport &report) {
  if (!isReport(frame) || frame.type != REPORT_WEIGHT || frame.payloadLength < 8) {
    return false;
  }
  const uint8_t *p = frame.payload;
  const uint32_t rawWeight = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
  const int16_t rawFlow = (int16_t)(((uint16_t)p[4] << 8) | p[5]);
  report.grams = (int32_t)rawWeight / 10.0f;   // signed: the scale shows negative values after a tare with a load removed
  report.gramsPerSecond = rawFlow / 10.0f;
  report.timerSeconds = (uint16_t)(((uint16_t)p[6] << 8) | p[7]);
  report.flags = (frame.payloadLength >= 9) ? p[8] : 0;
  return true;
}

bool decodeBattery(const Frame &frame, uint8_t &percent) {
  if (!isReport(frame) || frame.type != REPORT_BATTERY || frame.payloadLength == 0) {
    return false;
  }
  const uint8_t value = (frame.payloadLength >= 2) ? frame.payload[1] : frame.payload[0];
  if (value > 100) {
    return false;
  }
  percent = value;
  return true;
}

bool decodeUnit(const Frame &frame, uint8_t &unit) {
  if (!isReport(frame) || frame.type != REPORT_UNIT || frame.payloadLength != 1 || frame.payload[0] > UNIT_OUNCE) {
    return false;
  }
  unit = frame.payload[0];
  return true;
}

void UnitGuard::onFrame(const Frame &frame) {
  uint8_t unit;
  if (decodeUnit(frame, unit)) {
    wrongUnit_ = (unit != UNIT_GRAM);
  } else if (frame.frameClass == CLASS_COMMAND && frame.type == CMD_UNIT && frame.payloadLength == 1 && frame.payload[0] == 0x01) {
    wrongUnit_ = false;   // the scale accepted "gram" (the only unit that is ever written)
  }
}

bool UnitGuard::shouldSendGram(uint32_t nowMs) {
  if (!wrongUnit_) {
    sent_ = false;
    return false;
  }
  if (sent_ && nowMs - sentMs_ < RETRY_MS) {
    return false;
  }
  sent_ = true;
  sentMs_ = nowMs;
  return true;
}

static char lower(char c) {
  return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

// Case-insensitive: does text contain needle (needle in lower case)? With atStart, only at the beginning.
static bool containsLower(const char *text, const char *needle, bool atStart) {
  const size_t n = strlen(needle);
  const size_t t = strlen(text);
  if (n > t) {
    return false;
  }
  for (size_t start = 0; start + n <= t; start++) {
    size_t i = 0;
    while (i < n && lower(text[start + i]) == needle[i]) {
      i++;
    }
    if (i == n) {
      return true;
    }
    if (atStart) {
      break;
    }
  }
  return false;
}

bool isDotName(const char *name) {
  if (name == nullptr) {
    return false;
  }
  return containsLower(name, "timemore_dot", true) || containsLower(name, "tes017", false);
}

bool isBasic3Name(const char *name) {
  if (name == nullptr) {
    return false;
  }
  return containsLower(name, "basic3", false) || containsLower(name, "basic 3", false) ||
         (containsLower(name, "timemore", false) && containsLower(name, "basic", false));
}

}  // namespace timemore_dot
