// CurveFile.cpp: see CurveFile.h

#include "CurveFile.h"
#include <string.h>
#include "Crc32.h"

static const uint8_t MAGIC[4] = {'C', 'R', 'V', '1'};
static const size_t CHECKED_FROM = 8;   // the magic and the CRC are not in the CRC

static void put16(uint8_t *to, uint16_t value) {
  to[0] = (uint8_t)value;
  to[1] = (uint8_t)(value >> 8);
}
static void put32(uint8_t *to, uint32_t value) {
  put16(to, (uint16_t)value);
  put16(to + 2, (uint16_t)(value >> 16));
}
static uint16_t get16(const uint8_t *from) { return (uint16_t)(from[0] | (from[1] << 8)); }
static uint32_t get32(const uint8_t *from) { return get16(from) | ((uint32_t)get16(from + 2) << 16); }

uint32_t curveMark(JournalEntry line) {
  line.cal = 0;
  return crc32(reinterpret_cast<const uint8_t *>(&line), sizeof(line));
}

// ------------------------------------------------------------
// Recorded

// A value in steps of 1 / divisor. The Nano R4 rounds the same value to 1 / coarse: the result is held between the limits of that step, so that rounding it
// again gives the same one, whatever the last bit of the floats does (rounded() below is the way back)
static uint16_t nested(float value, uint16_t divisor, uint8_t coarse) {
  if (value <= 0.0f) {
    return 0;
  }
  const float most = 65534.0f / divisor;   // (0xFFFF is "none")
  const float kept = value < most ? value : most;
  const int32_t step = (int32_t)(kept * coarse + 0.5f);
  const int32_t from = (step * divisor - divisor / 2 + coarse - 1) / coarse;
  const int32_t to = ((step + 1) * divisor - divisor / 2 - 1) / coarse;
  return (uint16_t)constrain((int32_t)(kept * divisor), max(from, (int32_t)0), min(to, (int32_t)65534));
}

static uint16_t rounded(int32_t value, uint16_t divisor, uint8_t coarse) {
  return (uint16_t)((value * coarse + divisor / 2) / divisor);
}

static uint16_t valueOf(const CurveFileKind &kind, const CurveMoment &now) {
  switch (kind.id) {
    case FILE_PRESSURE: return now.bar ? nested(*now.bar, kind.divisor, 10) : kind.none;
    case FILE_PUMP: return now.pumpLevel;
    case FILE_IN: return nested(now.inMl, kind.divisor, 10);
    case FILE_OUT: return nested(now.outMl, kind.divisor, 10);
    case FILE_WEIGHT:
      if (!now.weightG) {
        return kind.none;
      }
      return (uint16_t)(int16_t)constrain(*now.weightG * kind.divisor + (*now.weightG < 0 ? -0.5f : 0.5f), -32767.0f, 32767.0f);
    case FILE_SETPOINT: return now.setpointBar ? (uint16_t)constrain(*now.setpointBar * kind.divisor + 0.5f, 0.0f, 255.0f) : kind.none;
    case FILE_TEMPERATURE: return now.celsius ? nested(*now.celsius, kind.divisor, 2) : kind.none;
    default: return now.heaterPercent;
  }
}

// Every series has its place, long enough for the longest coffee; makeFile() brings them together
void CurveInRam::add(const CurveMoment &now) {
  if (full()) {
    return;
  }
  ticks_++;
  const uint32_t ms = ticks_ * CURVE_TICK_MS;
  uint8_t *place = bytes_ + CURVE_FILE_HEADER + CURVE_KIND_COUNT * CURVE_FILE_ENTRY;
  for (const CurveFileKind &kind : CURVE_KINDS) {
    if (ms % kind.period == 0) {
      const uint16_t value = valueOf(kind, now);
      uint8_t *to = place + (ms / kind.period - 1) * kind.bytes();
      if (kind.bytes() == 1) {
        *to = (uint8_t)value;
      } else {
        put16(to, value);
      }
    }
    place += kind.most() * kind.bytes();
  }
}

void CurveInRam::makeFile(uint8_t sequence, uint32_t mark, uint8_t flags) {
  uint8_t held = 0;
  for (const CurveFileKind &kind : CURVE_KINDS) {
    held += kind.flag == 0 || (flags & kind.flag);
  }

  const uint8_t *place = bytes_ + CURVE_FILE_HEADER + CURVE_KIND_COUNT * CURVE_FILE_ENTRY;
  uint8_t *entry = bytes_ + CURVE_FILE_HEADER;
  uint8_t *to = entry + held * CURVE_FILE_ENTRY;   // (always towards the start: no place is written over before it is moved)
  for (const CurveFileKind &kind : CURVE_KINDS) {
    if (kind.flag == 0 || (flags & kind.flag)) {
      const uint16_t count = (uint16_t)(ticks_ * CURVE_TICK_MS / kind.period);
      entry[0] = kind.id;
      entry[1] = kind.type;
      put16(entry + 2, kind.divisor);
      put16(entry + 4, kind.period);
      put16(entry + 6, count);
      put16(entry + 8, kind.none);
      entry += CURVE_FILE_ENTRY;
      memmove(to, place, count * kind.bytes());
      to += count * kind.bytes();
    }
    place += kind.most() * kind.bytes();
  }

  size_ = to - bytes_;
  memcpy(bytes_, MAGIC, sizeof(MAGIC));
  put32(bytes_ + 8, (uint32_t)size_);
  bytes_[12] = CURVE_FILE_VERSION;
  bytes_[13] = sequence;
  bytes_[14] = held;
  bytes_[15] = 0;
  put32(bytes_ + 16, mark);
  put32(bytes_ + 20, startedAt_);
  put32(bytes_ + 4, crc32(bytes_ + CHECKED_FROM, size_ - CHECKED_FROM));
}

// ------------------------------------------------------------
// Read

bool CurveFileReader::open(const uint8_t *bytes, size_t size) {
  bytes_ = bytes;
  if (size < CURVE_FILE_HEADER || memcmp(bytes, MAGIC, sizeof(MAGIC)) != 0 || get32(bytes + 8) != size || bytes[12] != CURVE_FILE_VERSION ||
      get32(bytes + 4) != crc32(bytes + CHECKED_FROM, size - CHECKED_FROM)) {
    return false;
  }
  // The table and its series fill the file: nothing is read past its end, whoever wrote it
  size_t needed = CURVE_FILE_HEADER + bytes[14] * CURVE_FILE_ENTRY;
  if (needed > size) {
    return false;
  }
  for (uint8_t i = 0; i < bytes[14]; i++) {
    const uint8_t *entry = bytes + CURVE_FILE_HEADER + i * CURVE_FILE_ENTRY;
    const uint8_t width = entry[1] & 0x0F;
    if (width < 1 || width > 2 || get16(entry + 2) == 0 || get16(entry + 4) == 0) {
      return false;
    }
    needed += (size_t)get16(entry + 6) * width;
  }
  return needed == size;
}

uint32_t CurveFileReader::mark() const { return get32(bytes_ + 16); }

const uint8_t *CurveFileReader::entry(uint8_t id, const uint8_t *&values) const {
  values = bytes_ + CURVE_FILE_HEADER + bytes_[14] * CURVE_FILE_ENTRY;
  for (uint8_t i = 0; i < bytes_[14]; i++) {
    const uint8_t *entry = bytes_ + CURVE_FILE_HEADER + i * CURVE_FILE_ENTRY;
    if (entry[0] == id) {
      return entry;
    }
    values += get16(entry + 6) * (entry[1] & 0x0F);
  }
  return nullptr;
}

bool CurveFileReader::value(uint8_t id, uint32_t ms, int32_t &value, uint16_t &divisor) const {
  const uint8_t *values;
  const uint8_t *series = entry(id, values);
  if (series == nullptr) {
    return false;
  }
  const uint32_t number = ms / get16(series + 4);   // (between two values: the last one there was)
  if (number == 0 || number > get16(series + 6)) {
    return false;
  }
  uint16_t raw;
  if ((series[1] & 0x0F) == 1) {
    raw = values[number - 1];
  } else {
    raw = get16(values + 2 * (number - 1));
  }
  divisor = get16(series + 2);
  value = (series[1] & 0x10) ? (int32_t)(int16_t)raw : (int32_t)raw;
  return raw != get16(series + 8);
}

// As FlowRecorder::takeDelta(): what a byte cannot hold comes with the next samples
static uint8_t takeDelta(int32_t now, int32_t &last, int32_t least, int32_t most) {
  const int32_t delta = constrain(now - last, least, most);
  last += delta;
  return (uint8_t)delta;
}

void CurveFileReader::toSamples(uint8_t *samples, uint16_t &count, uint8_t &flags) const {
  const uint8_t *values;
  flags = 0;
  for (const CurveFileKind &kind : CURVE_KINDS) {
    if (entry(kind.id, values) != nullptr) {
      flags |= kind.flag;
    }
  }
  const uint8_t *in = entry(FILE_IN, values);
  const uint32_t whole = in != nullptr ? (uint32_t)get16(in + 6) * get16(in + 4) / CURVE_SAMPLE_MS : 0;
  count = (uint16_t)min(whole, (uint32_t)CURVE_SAMPLES);

  int32_t lastIn = 0, lastOut = 0, lastWeight = 0;
  for (uint16_t i = 0; i < count; i++) {
    const uint32_t ms = (i + 1) * CURVE_SAMPLE_MS;
    int32_t raw;
    uint16_t divisor;
    samples[2 * i] = value(FILE_IN, ms, raw, divisor) ? takeDelta(rounded(raw, divisor, 10), lastIn, 0, 255) : 0;
    samples[2 * i + 1] = value(FILE_OUT, ms, raw, divisor) ? takeDelta(rounded(raw, divisor, 10), lastOut, 0, 255) : 0;

    uint8_t of[CURVE_SERIES] = {};
    if (value(FILE_PRESSURE, ms, raw, divisor)) {
      of[SERIES_PRESSURE] = (uint8_t)min(rounded(raw, divisor, 10), (uint16_t)255);
    }
    if (value(FILE_WEIGHT, ms, raw, divisor)) {
      of[SERIES_WEIGHT] = takeDelta(raw * 10 / divisor, lastWeight, -127, 127);
    }
    if (value(FILE_PUMP, ms, raw, divisor)) {
      of[SERIES_PUMP] = (uint8_t)raw;
    }
    if (value(FILE_SETPOINT, ms, raw, divisor)) {
      of[SERIES_SETPOINT] = (uint8_t)min(rounded(raw, divisor, 10), (uint16_t)255);
    }
    if (value(FILE_TEMPERATURE, ms, raw, divisor)) {
      of[SERIES_TEMPERATURE] = (uint8_t)constrain((int32_t)rounded(raw, divisor, 2) - 2 * CURVE_TEMPERATURE_ZERO_C, (int32_t)1, (int32_t)255);
    }
    if (value(FILE_HEATER, ms, raw, divisor)) {
      of[SERIES_HEATER] = (uint8_t)raw;
    }
    for (uint8_t series = 0; series < CURVE_SERIES; series++) {
      if (flags & CURVE_SERIES_FLAG[series]) {
        samples[curveSeriesStart(count, flags, series) + i] = of[series];
      }
    }
  }
}
