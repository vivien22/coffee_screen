#ifndef FLOWSENSOR_H
#define FLOWSENSOR_H

#include <Arduino.h>
#include "FlowInCorrection.h"

// Two pulse flow sensors. The pulses are counted by the board (platform/Platform.h: one external interrupt per input on the
// Nano R4) and taken here.
// The inputs (PIN_FLOW_IN, PIN_FLOW_OUT), the calibration (FLOW_K_FACTOR_IN / OUT, pulses per millilitre) and
// FLOW_UPDATE_MS are in Config.h. The water of In is corrected for its flow and for the pressure (FlowInCorrection.h). Only one instance is supported (it takes the pulses of the board).
class FlowSensor {
public:
    FlowSensor();

    // The board starts to count the pulses.
    void begin();

    // Call on every loop pass, in every mode, from ONE place (MachineControl::updatePressure()): In is corrected with the time since
    // the last call. Calculations are rate-limited internally.
    void update();

    // The pressure now (bar, 0 when it is not known), for the correction of In: give it on every pass, before update().
    void setPressureBar(float bar) { bar_ = bar; }

    // Start a new extraction (reset accumulated values) or stop rate reporting.
    void startExtraction();
    void stopExtraction();

    // Clear pulse counters, measured rates and accumulated volumes.
    void resetVolume();

    // Flow rates are returned in mL/min.
    float getInflowRate() { return lastInRate_; }
    float getOutflowRate() { return lastOutRate_; }

    // Accumulated volumes are returned in mL.
    float getVolumeIn() { return volumeIn_; }
    float getVolumeOut() { return volumeOut_; }
    // In without what FlowInGap adds: for the no-flow safety, which must not take a few pulses of a sensor that draws air for a flow.
    float getVolumeInPulsed() { return volumeInPulsed_; }
    float getNetVolume() { return volumeIn_ - volumeOut_; }   // inflow minus outflow
    // The time of these volumes: when update() last converted the pulses. A flow is a volume over the time between two such moments, not
    // over the time between two readings. (The time itself, not an age: taken off a `now` read earlier in the pass, an age went back by 1 ms.)
    uint32_t volumeAt() const { return lastUpdateAt_; }

    // The same at this very moment: the pulses counted since the last update() are added (that one is only up to date every
    // FLOW_UPDATE_MS). Used to stop the pump at the right volume.
    float getNetVolumeLive();

private:
    uint32_t lastUpdateAt_;
    float bar_;   // the pressure given by setPressureBar()

    float volumeIn_;
    float volumeInPulsed_;
    FlowInGap gap_;
    float volumeOut_;
    float lastInRate_;
    float lastOutRate_;
};

#endif
