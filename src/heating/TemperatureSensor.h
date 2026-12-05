/*
  TemperatureSensor: MAX31865 reading every SENSOR_PERIOD_MS, validity check
  (sensor fault, implausible value) and low-pass filter.
  Minimal driver on the hardware SPI (shared with the screen, own chip select):
  the chip converts continuously, so reading it never blocks the loop.
  Knows nothing about the heater or the screen.
*/

#pragma once
#include <Arduino.h>

class TemperatureSensor {
  public:
    explicit TemperatureSensor(uint8_t csPin);

    // Configure the sensor and take a first sample.
    void begin();

    // Call on every loop pass; the sensor is read once per SENSOR_PERIOD_MS.
    void update(uint32_t now);

    // False after SENSOR_FAULT_TOLERANCE faulty readings in a row (sensor fault or implausible value): the heater
    // must stay off. One or two stray readings do not count: the last good temperature is kept meanwhile.
    bool isValid() const { return valid_; }

    // Filtered temperature (degrees C), meaningful when isValid().
    double celsius() const { return filtered_; }

    // What the probe gave since the last call, for the command p of the serial console (drivers/SerialConsole.h), then starts again:
    // "PROBE ok | config 0xC1 test 0x00 | 40 readings, 0 faults (bits 0x00), 0 out of range | 93.1 to 93.4 C | last rtd 0x2E4C"
    // config: the register read back (0xC1 expected: bias, conversion, 50 Hz; 0xD1 for 3 wires); test: the fault bits found by the
    // fault detection of the chip, run there (0x00: the inputs are fine).
    // The fault bits are those of the MAX31865 (0x80 RTD high, 0x40 RTD low, 0x20 / 0x10 REFIN-, 0x08 RTDIN-, 0x04 over / under
    // voltage); "last rtd" is the raw register (0x0000 or 0xFFFF: the chip does not answer).
    void takeDiagnosis(char *text, size_t size);

  private:
    void sample(uint32_t now);
    void countBadReading();
    uint8_t testInputs();
    double filter(double raw, uint32_t now);

    uint8_t csPin_;
    bool valid_;
    uint8_t badReadings_;       // faulty readings in a row (fault flag or implausible value)
    bool filterInitialized_;
    double filtered_;
    uint32_t lastFilterAt_;
    uint32_t lastSampleAt_;

    // Since the last takeDiagnosis()
    uint16_t readings_ = 0, faults_ = 0, outOfRange_ = 0;
    uint8_t faultBits_ = 0;                  // all the fault bits seen
    int16_t minTenths_ = 0, maxTenths_ = 0;  // the raw temperatures accepted (not filtered), tenths of degree
    uint16_t lastRtd_ = 0;
};
