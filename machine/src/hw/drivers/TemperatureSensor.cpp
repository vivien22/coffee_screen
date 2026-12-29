// TemperatureSensor.cpp: MAX31865 registers over SPI, PT100 resistance to degrees (polynomial), filter and validity.

#include "TemperatureSensor.h"
#include "../../common/config/Config.h"
#include "../platform/SpiBus.h"
#include <SPI.h>
#include <stdio.h>

// ---------- MAX31865 registers and bits ----------
static const uint8_t REG_CONFIG       = 0x00;
static const uint8_t REG_RTD_MSB      = 0x01;   // RTD value: 15 bits + fault flag (bit 0 of the LSB)
static const uint8_t REG_FAULT_STATUS = 0x07;
static const uint8_t WRITE_FLAG       = 0x80;

static const uint8_t CONFIG_BIAS         = 0x80;
static const uint8_t CONFIG_AUTO_CONVERT = 0x40;   // continuous conversion
static const uint8_t CONFIG_3WIRE        = 0x10;
static const uint8_t CONFIG_FAULT_CLEAR  = 0x02;
static const uint8_t CONFIG_FAULT_TEST   = 0x04;   // automatic fault detection cycle (D3:D2 = 01); both bits go back to 0 at its end
static const uint8_t CONFIG_FAULT_CYCLE  = 0x0C;
static const uint8_t CONFIG_FILTER_50HZ  = 0x01;   // rejects the 50 Hz of the mains (France), instead of 60 Hz
// The bits that keep what was written; the others (1-shot, fault detection, fault clear) go back to 0 by themselves
static const uint8_t CONFIG_KEPT = CONFIG_BIAS | CONFIG_AUTO_CONVERT | CONFIG_3WIRE | CONFIG_FILTER_50HZ;

// Temperature of a platinum RTD from its resistance: polynomial of degree 2 fitted on the
// Callendar-Van Dusen equation between 0 and 200 degrees C (it replaces the exact formula and its
// square root, which costs flash). With x = 100 * (R / RNOMINAL - 1), in "ohms of a PT100 above 0 degrees C":
//     T = RTD_C2 * x * x + RTD_C1 * x + RTD_C0
// Error against the exact formula: 0.019 degrees C at most between 0 and 200 degrees C (0.002 around 93),
// below the resolution of the MAX31865 (0.034 degrees C per step with RREF = 428). Not valid outside
// 0..200 degrees C: those values are rejected anyway (VALID_TEMPERATURE_MIN / MAX).
static const float RTD_C2 = 1.05828606e-3f;
static const float RTD_C1 = 2.55580861f;
static const float RTD_C0 = 1.83700867e-2f;

static float rtdOhms(uint16_t rtdRegister) {
  return (float)(rtdRegister >> 1) / 32768.0f * (float)RREF;
}

static float rtdCelsius(uint16_t rtdRegister) {
  const float x = rtdOhms(rtdRegister) * (100.0f / (float)RNOMINAL) - 100.0f;
  return (RTD_C2 * x + RTD_C1) * x + RTD_C0;
}

// ---------- SPI access (mode 1: the screen uses mode 0, so every access is a transaction) ----------
// The three functions below are called with the bus taken (SpiBus.h): by begin(), update() and takeDiagnosis(), which give it back.
static void writeRegister(uint8_t csPin, uint8_t reg, uint8_t value) {
  SPI.beginTransaction(SPISettings(MAX31865_SPI_HZ, MSBFIRST, SPI_MODE1));
  digitalWrite(csPin, LOW);
  SPI.transfer(reg | WRITE_FLAG);
  SPI.transfer(value);
  digitalWrite(csPin, HIGH);
  SPI.endTransaction();
}

// Minimal MAX31865 driver on the hardware SPI (the screen shares the bus: each device has its own chip select).
static uint8_t readRegister8(uint8_t csPin, uint8_t reg) {
  SPI.beginTransaction(SPISettings(MAX31865_SPI_HZ, MSBFIRST, SPI_MODE1));
  digitalWrite(csPin, LOW);
  SPI.transfer(reg);
  const uint8_t value = SPI.transfer(0);
  digitalWrite(csPin, HIGH);
  SPI.endTransaction();
  return value;
}

// The configuration and the RTD value of the same moment, in one transfer: the chip moves to the next address after each byte while CS stays low
// (datasheet, "Address and Data Bytes"). 4 bytes, 32 us at 1 MHz.
static_assert(REG_RTD_MSB == REG_CONFIG + 1, "the RTD value must follow the configuration");

static uint16_t readRtd(uint8_t csPin, uint8_t &config) {
  SPI.beginTransaction(SPISettings(MAX31865_SPI_HZ, MSBFIRST, SPI_MODE1));
  digitalWrite(csPin, LOW);
  SPI.transfer(REG_CONFIG);
  config = SPI.transfer(0);
  const uint8_t high = SPI.transfer(0);
  const uint8_t low = SPI.transfer(0);
  digitalWrite(csPin, HIGH);
  SPI.endTransaction();
  return ((uint16_t)high << 8) | low;
}

static uint8_t baseConfig() {
  return CONFIG_BIAS | CONFIG_AUTO_CONVERT | CONFIG_FILTER_50HZ | (RTD_THREE_WIRE ? CONFIG_3WIRE : 0);
}

// The filter must not change while the chip converts: first set without the conversion, then the conversion
static void writeConfig(uint8_t csPin) {
  writeRegister(csPin, REG_CONFIG, (uint8_t)(baseConfig() & ~CONFIG_AUTO_CONVERT));
  writeRegister(csPin, REG_CONFIG, baseConfig() | CONFIG_FAULT_CLEAR);
}

// ------------------------------------------------------------

// The sensor value is invalid until the first good reading.
TemperatureSensor::TemperatureSensor(uint8_t csPin) :
  csPin_(csPin),
  valid_(false),
  failed_(false),
  filterInitialized_(false),
  filtered_(0.0),
  lastFilterAt_(0),
  lastSampleAt_(0)
{
}

// Configures the MAX31865 (bias on, automatic conversion, wiring set by RTD_THREE_WIRE) and takes a first reading.
void TemperatureSensor::begin() {
  pinMode(csPin_, OUTPUT);
  digitalWrite(csPin_, HIGH);
  SPI.begin();

  spiBusTake();
  writeConfig(csPin_);
  spiBusGive();

  delay(100);   // bias settling + first conversion (setup only)

  spiBusTake();
  sample(millis());
  spiBusGive();
}

// Reads every SENSOR_PERIOD_MS. The difference is signed: the stamp of a diagnosis (testInputs()) may be later than the `now` of the pass,
// where an unsigned one would wrap to 49 days and read at once.
// A bus that the screen holds (the ESP32 only) is not a fault: nothing is noted, the reading stays due and the next pass tries again. If that
// lasts, the age of the last reading switches the heater off (SafetyRules::probeSilentHeaterOff()).
void TemperatureSensor::update(uint32_t now) {
  if ((int32_t)(now - lastSampleAt_) < (int32_t)SENSOR_PERIOD_MS) {
    return;
  }
  if (!spiBusTryTake(true)) {
    return;
  }
  sample(now);
  spiBusGive();
}

// One reading: resistance -> degrees, validity check (fault flag, plausible range, configuration), then a low-pass filter.
void TemperatureSensor::sample(uint32_t now) {
  lastSampleAt_ = now;

  uint8_t config;
  const uint16_t rtdRegister = readRtd(csPin_, config);
  lastRtd_ = rtdRegister;
  if (readings_ < 0xFFFF) {
    readings_++;
  }

  if (rtdRegister & 0x01) {   // fault flag
    const uint8_t fault = readRegister8(csPin_, REG_FAULT_STATUS);
    writeRegister(csPin_, REG_CONFIG, baseConfig() | CONFIG_FAULT_CLEAR);
    fail();
    faultBits_ |= fault;
    if (faults_ < 0xFFFF) {
      faults_++;
    }
    return;
  }

  const float raw = rtdCelsius(rtdRegister);

  if (raw <= VALID_TEMPERATURE_MIN || raw > VALID_TEMPERATURE_MAX) {
    fail();
    if (outOfRange_ < 0xFFFF) {
      outOfRange_++;
    }
    if (outOfRangeSeen_ < OUT_OF_RANGE_KEPT) {
      kept_[outOfRangeSeen_] = {now / 1000UL, rtdRegister};
    }
    if (outOfRangeSeen_ < 0xFFFF) {
      outOfRangeSeen_++;
    }
    return;
  }

  // A chip that has lost its configuration no longer converts (or not as asked), and gives its last value for ever: a temperature that looks good. It is
  // not used, and the chip is set again; the heater goes off if that lasts (SafetyRules::probeSilentHeaterOff()). After the two faults, on purpose: a
  // reading that is wrong in itself stays a fault, whatever the configuration. So does a chip that restarted (all its registers at 0) or
  // does not answer. What this does not see: a chip that is stuck with the right configuration.
  if (((config ^ baseConfig()) & CONFIG_KEPT) != 0) {
    readings_--;   // (not one: minTenths_ and maxTenths_ start at the first good one)
    if (configsLost_ < 0xFFFF) {
      configsLost_++;
    }
    writeConfig(csPin_);
    lastSampleAt_ = millis();   // a whole period for the first conversion, as in testInputs()
    return;
  }

  const int16_t tenths = (int16_t)(raw * 10.0f + 0.5f);
  const bool first = readings_ - faults_ - outOfRange_ == 1;   // the first accepted reading since the last diagnosis
  if (first || tenths < minTenths_) {
    minTenths_ = tenths;
  }
  if (first || tenths > maxTenths_) {
    maxTenths_ = tenths;
  }

  const uint32_t gap = sinceReading(now);   // (before the filter, which knows whether there was a reading before)
  if (gap > longestGapMs_) {
    longestGapMs_ = gap;
  }
  filtered_ = filter(raw, now);
  goodAt_ = now;
  valid_ = !failed_;
}

static const uint32_t OLDEST_READING_MS = 3600000UL;

uint32_t TemperatureSensor::sinceReading(uint32_t now) {
  if (!filterInitialized_) {   // never a good reading yet
    return 0;
  }
  if ((uint32_t)(now - goodAt_) > OLDEST_READING_MS) {
    goodAt_ = now - OLDEST_READING_MS;
  }
  return now - goodAt_;
}

uint32_t TemperatureSensor::takeLongestGap() {
  const uint32_t current = sinceReading(millis());
  const uint32_t longest = current > longestGapMs_ ? current : longestGapMs_;
  longestGapMs_ = 0;
  return longest;
}

// The automatic fault detection of the MAX31865: it checks the voltages of the inputs (open or shorted probe, wrong wiring). The
// conversion stops for it (a few ms) and starts again: the next reading comes SENSOR_PERIOD_MS after that, never in the middle of the first
// conversion (a single bad reading turns the heater off until the reboot).
uint8_t TemperatureSensor::testInputs() {
  const uint8_t config = baseConfig();
  writeRegister(csPin_, REG_CONFIG, (uint8_t)((config & ~CONFIG_AUTO_CONVERT) | CONFIG_FAULT_TEST));
  for (uint8_t i = 0; i < 10 && (readRegister8(csPin_, REG_CONFIG) & CONFIG_FAULT_CYCLE) != 0; i++) {
    delay(1);   // the cycle lasts about 0.5 ms
  }
  const uint8_t fault = readRegister8(csPin_, REG_FAULT_STATUS);
  writeRegister(csPin_, REG_CONFIG, config | CONFIG_FAULT_CLEAR);
  lastSampleAt_ = millis();   // (not the `now` of the pass: the answers already printed in it may have taken long)
  return fault;
}

// The bus is kept for the whole of it, the wait for the test included (1 ms, 10 at most): the configuration must not be read by a sample() in the middle.
void TemperatureSensor::takeDiagnosis(char *text, size_t size) {
  if (!spiBusTryTake(false)) {   // (the ESP32 only; whoever asked does it again)
    snprintf(text, size, "PROBE %s | not tested, the screen is being drawn: ask again", valid_ ? "ok" : "ERR");
    return;
  }
  const uint8_t config = readRegister8(csPin_, REG_CONFIG);   // what the chip keeps, before the test changes it
  const uint8_t test = testInputs();
  spiBusGive();

  const int written = snprintf(text, size, "PROBE %s | config 0x%02X test 0x%02X | %u readings, %u faults (bits 0x%02X), %u out of range",
                               valid_ ? "ok" : "ERR", (unsigned)config, (unsigned)test, (unsigned)readings_, (unsigned)faults_,
                               (unsigned)faultBits_, (unsigned)outOfRange_);
  if (written > 0 && (size_t)written < size) {
    char *more = text + written;
    const size_t left = size - written;
    if (readings_ > faults_ + outOfRange_) {
      snprintf(more, left, " | %d.%d to %d.%d C | last rtd 0x%04X", minTenths_ / 10, minTenths_ % 10, maxTenths_ / 10, maxTenths_ % 10,
               (unsigned)lastRtd_);
    } else {
      snprintf(more, left, " | last rtd 0x%04X", (unsigned)lastRtd_);
    }
  }
  readings_ = faults_ = outOfRange_ = 0;
  faultBits_ = 0;
}

bool TemperatureSensor::outOfRangeLine(uint8_t index, char *text, size_t size) const {
  if (index >= OUT_OF_RANGE_KEPT || index >= outOfRangeSeen_) {
    return false;
  }
  const uint16_t rtd = kept_[index].rtd;
  const long ohms = (long)(rtdOhms(rtd) * 10.0f + 0.5f);   // tenths
  const float celsius = rtdCelsius(rtd);
  const long degrees = (long)(celsius * 10.0f + (celsius < 0.0f ? -0.5f : 0.5f));   // tenths
  const long magnitude = degrees < 0 ? -degrees : degrees;
  snprintf(text, size, "PROBE out %u/%u | %lu s | rtd 0x%04X | %ld.%ld ohm | %s%ld.%ld C", (unsigned)(index + 1),
           (unsigned)outOfRangeSeen_, (unsigned long)kept_[index].seconds, (unsigned)rtd, ohms / 10, ohms % 10,
           degrees < 0 ? "-" : "", magnitude / 10, magnitude % 10);
  return true;
}

// A faulty reading, even a single one: the temperature is not to be trusted any more, until the next reboot (asked by the user
// 2026-12-05). The sensor is still read, for the diagnosis of the command p.
void TemperatureSensor::fail() {
  failed_ = true;
  valid_ = false;
}

// First-order low-pass filter, time constant TEMP_FILTER_TIME_CONSTANT.
double TemperatureSensor::filter(double raw, uint32_t now) {
  if (!filterInitialized_) {
    filterInitialized_ = true;
    lastFilterAt_ = now;
    return raw;
  }

  const double dt = (now - lastFilterAt_) / 1000.0;
  lastFilterAt_ = now;
  if (dt <= 0.0) {
    return filtered_;
  }

  const double alpha = dt / (TEMP_FILTER_TIME_CONSTANT + dt);
  return filtered_ + alpha * (raw - filtered_);
}
