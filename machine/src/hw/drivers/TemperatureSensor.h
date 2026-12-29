/*
  TemperatureSensor: MAX31865 reading every SENSOR_PERIOD_MS, validity check
  (sensor fault, implausible value) and low-pass filter.
  Minimal driver on the hardware SPI (shared with the screen, own chip select):
  the chip converts continuously, so reading it never blocks the loop. The bus is asked for, never waited for (platform/SpiBus.h).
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

    // False until the first good reading, and for good after ONE faulty reading (sensor fault or implausible value): the heater
    // must stay off until the next reboot.
    bool isValid() const { return valid_; }

    // How long ago the last good reading was (ms; an hour at most, 0 before the first one). The value of celsius() is that old, and isValid()
    // says nothing of it. To be asked in every pass, after update(): the hour is what keeps the wrap of millis() from making an old reading a new one.
    uint32_t sinceReading(uint32_t now);

    // The longest time between two good readings since the last call, the one going on included (ms), for the command p; then starts again
    uint32_t takeLongestGap();

    // How many readings since the start were dropped because the chip had lost its configuration: it was set again each time (command p)
    uint16_t configsLost() const { return configsLost_; }

    // Filtered temperature (degrees C), meaningful when isValid().
    double celsius() const { return filtered_; }

    // What the probe gave since the last call, for the command p of the serial console (console/SerialConsole.h), then starts again:
    // "PROBE ok | config 0xC1 test 0x00 | 40 readings, 0 faults (bits 0x00), 0 out of range | 93.1 to 93.4 C | last rtd 0x2E4C"
    // config: the register read back (0xC1 expected: bias, conversion, 50 Hz; 0xD1 for 3 wires); test: the fault bits found by the
    // fault detection of the chip, run there (0x00: the inputs are fine).
    // The fault bits are those of the MAX31865 (0x80 RTD high, 0x40 RTD low, 0x20 / 0x10 REFIN-, 0x08 RTDIN-, 0x04 over / under
    // voltage); "last rtd" is the raw register (0x0000 or 0xFFFF: the chip does not answer).
    // On the ESP32, while the screen has the bus: "PROBE ok | not tested, the screen is being drawn: ask again", and nothing starts again.
    void takeDiagnosis(char *text, size_t size);

    // The readings out of range, one line each, for the command p after the one of takeDiagnosis(): the OUT_OF_RANGE_KEPT first
    // ones since the start (the first of them made the probe invalid), kept until the reboot. index from 0, false past the last:
    // "PROBE out 1/7 | 12 s | rtd 0x0000 | 0.0 ohm | -245.0 C"
    // 1/7: the first of 7 seen since the start; 12 s: after the start; C: what the conversion gives, approximate that far out.
    bool outOfRangeLine(uint8_t index, char *text, size_t size) const;

    static const uint8_t OUT_OF_RANGE_KEPT = 8;

  private:
    void sample(uint32_t now);
    void fail();
    uint8_t testInputs();
    double filter(double raw, uint32_t now);

    uint8_t csPin_;
    bool valid_;
    bool failed_;               // a faulty reading was seen (fault flag or implausible value): invalid until the reboot
    bool filterInitialized_;
    double filtered_;
    uint32_t lastFilterAt_;
    uint32_t goodAt_ = 0;       // the last good reading (sinceReading())
    uint32_t longestGapMs_ = 0;
    uint16_t configsLost_ = 0;
    uint32_t lastSampleAt_;     // the last reading, or the restart of the conversion by a diagnosis

    // Since the last takeDiagnosis()
    uint16_t readings_ = 0, faults_ = 0, outOfRange_ = 0;
    uint8_t faultBits_ = 0;                  // all the fault bits seen
    int16_t minTenths_ = 0, maxTenths_ = 0;  // the raw temperatures accepted (not filtered), tenths of degree
    uint16_t lastRtd_ = 0;

    // Since the start
    struct OutOfRange {
      uint32_t seconds;
      uint16_t rtd;
    };
    OutOfRange kept_[OUT_OF_RANGE_KEPT] = {};
    uint16_t outOfRangeSeen_ = 0;
};
