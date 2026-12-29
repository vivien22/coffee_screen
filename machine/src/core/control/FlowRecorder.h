/*
  FlowRecorder: the flow of the water During an extraction, kept as a curve for the journal (see storage/Journal.h).

  Every CURVE_SAMPLE_MS (Config.h) one sample is taken: the water that went through each sensor since the previous sample, in tenths of
  ml (0..255), In then Out, and the pressure, the change of the weight and the level of the pump. The tool that reads the journal turns them into flows (ml/s)
  and into the volume that came out. The samples are kept in RAM (CURVE_BYTES bytes, all of them: the journal stores
  every sample of the pressure and of the weight) until the journal writes them in the EEPROM. When the curve is full (CURVE_SAMPLES)
  the end of the extraction is not recorded.

  Plain logic (no hardware): the machine gives it the volumes counted by the sensors, so that it is tested on the computer.
*/

#pragma once
#include <Arduino.h>
#include "../../common/config/Config.h"
#include "../../common/model/PressureCurve.h"   // newCurveVersion()
#include "../storage/Journal.h"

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

    // Once stopped, once per curve: the series of these flags (CURVE_FLAG_...) are moved right after the In / Out samples, as the journal
    // stores them (storage/Journal.h)
    void appendExtras(uint8_t flags);

    // No more samples (the curve is kept until the next begin())
    void stop() { recording_ = false; }
    void skip(uint32_t ms) { nextAt_ += ms; }   // a pause of the extraction (no water): its time is not recorded
    bool recording() const { return recording_; }

    // The samples: in[0], out[0], in[1], out[1]... (tenths of ml)
    uint16_t count() const { return count_; }
    const uint8_t *samples() const { return samples_; }

    // Another version = other samples (model/PressureCurve.h): a new one at begin() and at each sample. Not in appendExtras(): the same
    // samples, at another place.
    uint16_t version() const { return version_; }
    // Which curve this is, whatever the number of its samples so far: the version of its begin()
    uint16_t recordingId() const { return recordingId_; }

    // The pressure of each sample (count() of them, tenths of bar), wherever they are now: in their own place while the curve is
    // recorded, right after the In / Out samples once appendExtras() has moved them. nullptr when no pressure over 0 was read (no
    // transducer, a fault from start to end, nothing recorded yet): there is no curve to show then.
    const uint8_t *pressures() const {
      return pressureRead_ ? samples_ + pressuresAt_ : nullptr;
    }
    // The setpoint of the pressure of each sample, in the same way. nullptr when no phase has regulated the pressure so far.
    const uint8_t *setpoints() const {
      return setpointSeen_ ? samples_ + setpointsAt_ : nullptr;
    }

    // The level of the pump of each sample: only until appendExtras(), which moves the values. nullptr: nothing recorded.
    const uint8_t *pumps() const { return count_ > 0 ? samples_ + (2 + SERIES_PUMP) * CURVE_SAMPLES : nullptr; }

  private:
    // In / Out of each sample, then one place of CURVE_SAMPLES bytes for each of the other values, which appendExtras() packs. No
    // array of their own: the RAM of the Nano R4 has no room for the samples twice.
    uint8_t *place(uint8_t series) { return samples_ + (2 + series) * CURVE_SAMPLES; }
    uint8_t samples_[CURVE_BYTES] = {};
    uint16_t count_ = 0;
    uint16_t version_ = 0;
    uint16_t recordingId_ = 0;
    bool recording_ = false;
    bool pressureRead_ = false;   // a sample of this curve has a pressure over 0
    bool setpointSeen_ = false;   // a sample of this curve has a setpoint over 0
    uint16_t pressuresAt_ = 0;    // where these values are now in samples_: appendExtras() moves them
    uint16_t setpointsAt_ = 0;
    uint32_t nextAt_ = 0;
    int32_t lastIn_ = 0;       // the volumes (tenths of ml) already in the samples
    int32_t lastOut_ = 0;
    int32_t lastWeight_ = 0;   // the weight (tenths of g) already in the samples
    static uint8_t takeDelta(float ml, int32_t &last);
};
