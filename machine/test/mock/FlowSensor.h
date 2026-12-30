// Test replacement of src/hw/drivers/FlowSensor.h: the flow sensor values are set by the tests.
//
// It is hardware, as pins[] is: a test reaches the sensor of a machine from outside, without opening the machine, with
// mockFlowSensorOf(machine). Every mock sensor alive is known here, and the one of a machine is the one that lies inside it (a member
// of one of its members): several machines may be alive at once, each has its own.
#pragma once
#include <Arduino.h>
#include <stdio.h>
#include <stdlib.h>

class FlowSensor {
  public:
    FlowSensor() {
      if (count() >= MOST) { fprintf(stderr, "mock FlowSensor: more than %d alive at once\n", MOST); abort(); }
      alive()[count()++] = this;
    }
    ~FlowSensor() {
      for (int i = 0; i < count(); i++) {
        if (alive()[i] == this) { alive()[i] = alive()[--count()]; break; }
      }
    }
    FlowSensor(const FlowSensor &) = delete;   // (a copy would be a second sensor at another place: nothing copies one)

    float in = 0, out = 0, rate = 0;   // volumes In / Out (ml) and inflow rate (ml/min), set by the tests
    float &vol = in;                  // old name of In, used by some tests
    void begin() {}
    int updates = 0;                  // the calls of update(): the machine makes ONE per pass, in every mode
    void update() { updates++; }
    void setPressureBar(float) {}     // (the correction of In is tested on its own: test_flow_in_correction)
    void startExtraction() { in = 0; out = 0; }
    void stopExtraction() { rate = 0; }
    float outRate = 0;                // outflow rate (ml/min), set by the tests
    float getInflowRate() { return rate; }
    float getOutflowRate() { return outRate; }
    float getNetVolume() { return in - out; }
    float getNetVolumeLive() { return in - out; }
    float getVolumeIn() { return in; }
    float credited = 0;               // the part of In that the no-flow safety must not see, set by the tests
    float getVolumeInPulsed() { return in - credited; }
    float getVolumeOut() { return out; }
    uint32_t volumeAt() const { return stubNow; }   // the volumes set by the tests are always those of now

    // The mock sensor that lies in the `size` bytes at `owner`. A test that asks for the sensor of an object that has none is wrong:
    // it stops there.
    static FlowSensor &within(const void *owner, size_t size) {
      const char *first = (const char *)owner;
      for (int i = 0; i < count(); i++) {
        const char *at = (const char *)alive()[i];
        if (at >= first && at < first + size) return *alive()[i];
      }
      fprintf(stderr, "mockFlowSensorOf(): no flow sensor in this object\n");
      abort();
    }

  private:
    // The sensors alive (no <vector> here: the min() and max() macros of the Arduino stub break the standard headers included after it)
    static const int MOST = 32;
    static FlowSensor **alive() { static FlowSensor *all[MOST]; return all; }
    static int &count() { static int n = 0; return n; }
};

// The flow sensor of a machine (or of anything that holds one), whose `in`, `out`, `rate` and `outRate` the test feeds
template <class Owner> FlowSensor &mockFlowSensorOf(const Owner &owner) { return FlowSensor::within(&owner, sizeof(owner)); }
