/*
  FlowRecorder: the flow of the water During an extraction, kept as a curve for the journal (see settings/Journal.h).

  Every CURVE_SAMPLE_MS (Config.h) one sample is taken: the water that went through each sensor since the previous sample, in tenths of
  ml (0..255), In then Out, and the pressure, the change of the weight and the level of the pump. The tool that reads the journal turns them into flows (ml/s)
  and into the volume that came out. The samples are kept in RAM (CURVE_BYTES bytes, all of them: since 2026-12-06 the journal stores
  every sample of the pressure and of the weight) until the journal writes them in the EEPROM. When the curve is full (CURVE_SAMPLES)
  the end of the extraction is not recorded.

  Plain logic (no hardware): the machine gives it the volumes counted by the sensors, so that it is tested on the computer.
*/

#pragma once
#include <Arduino.h>
#include "../Config.h"
#include "../settings/Journal.h"

class FlowRecorder {
  public:
    // Starts a new curve (the previous one is dropped): the volumes of the sensors are 0 now.
    void begin(uint32_t now);

    // Call on every loop pass with the volumes counted since the start of the extraction (ml). Takes the samples that are due.
    // weightG: the weight in the cup since the start (g), nullptr without a recent one (no change is recorded then)
    // bar: the pressure now, nullptr without the transducer (0 is recorded)
    // pumpLevel: the level of the pump now (%, 0 = stopped)
    // setpointBar: the setpoint of the pressure now, nullptr when no phase regulates it (0 is recorded)
    void update(uint32_t now, float inMl, float outMl, const float *weightG = nullptr, const float *bar = nullptr,
                uint8_t pumpLevel = 0, const float *setpointBar = nullptr,
                const float *celsius = nullptr, uint8_t heaterPercent = 0);
    // celsius: the temperature shown now, nullptr without a valid one (0 is recorded); heaterPercent: the power asked of the heater

    // Once stopped: the pressure samples (pressure), the weight samples (weighed), then the pump samples (pump) are put after the
    // In / Out ones, as the journal stores them (settings/Journal.h)
    void appendExtras(bool weighed, bool pressure, bool pump = false, bool setpoint = false, bool heat = false);

    // No more samples (the curve is kept until the next begin())
    void stop() { recording_ = false; }
    void skip(uint32_t ms) { nextAt_ += ms; }   // a pause of the extraction (no water): its time is not recorded
    bool recording() const { return recording_; }

    // The samples: in[0], out[0], in[1], out[1]... (tenths of ml)
    uint16_t count() const { return count_; }
    const uint8_t *samples() const { return samples_; }

  private:
    uint8_t samples_[CURVE_BYTES] = {};   // In / Out of each sample, then the extras (appendExtras())
    uint16_t count_ = 0;
    bool recording_ = false;
    uint32_t nextAt_ = 0;
    int32_t lastIn_ = 0;    // the volumes (tenths of ml) already in the samples
    int32_t lastOut_ = 0;
    static uint8_t takeDelta(float ml, int32_t &last);
    int8_t weights_[CURVE_SAMPLES] = {};          // the change of the weight during each sample (tenths of g)
    int32_t lastWeight_ = 0;                      // the weight (tenths of g) already in the samples
    uint8_t pressures_[CURVE_SAMPLES] = {};        // the pressure at the end of each sample (tenths of bar)
    uint8_t pumps_[CURVE_SAMPLES] = {};            // the level of the pump at the end of each sample (%)
    uint8_t setpoints_[CURVE_SAMPLES] = {};        // the setpoint of the pressure at the end of each sample (tenths of bar)
    uint8_t temperatures_[CURVE_SAMPLES] = {};    // the temperature at the end of each sample (curveTemperatureByte(), 0 = none)
    uint8_t heater_[CURVE_SAMPLES] = {};          // the power asked of the heater at the end of each sample (%)
};
