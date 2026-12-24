#ifndef FLOWSENSOR_H
#define FLOWSENSOR_H

#include <Arduino.h>

// Two pulse flow sensors. The pulses are counted in an interrupt (platform/Platform.h: one external interrupt per input on the
// Nano R4), which calls flowPulseIn() / flowPulseOut().
// The inputs (PIN_FLOW_IN, PIN_FLOW_OUT), the calibration (FLOW_K_FACTOR_IN / OUT, pulses per millilitre) and
// FLOW_UPDATE_MS are in Config.h. The water of In is corrected for its flow and for the pressure (FlowInCorrection.h). Only one instance is supported (the interrupt handlers use a single instance).
class FlowSensor {
public:
    FlowSensor();

    // Configure the pins and attach their external interrupts (attachInterrupt(), on both edges).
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
    float getNetVolume() { return volumeIn_ - volumeOut_; }   // inflow minus outflow
    // How old these volumes are (ms): the time since update() last converted the pulses. A flow is a volume over the time
    // between two such moments, not over the time between two readings.
    uint32_t volumeAgeMs() { return millis() - lastUpdateAt_; }

    // The same at this very moment: the pulses counted since the last update() are added (that one is only up to date every
    // FLOW_UPDATE_MS). Used to stop the pump at the right volume.
    float getNetVolumeLive();

    // Called by flowPulseIn() / flowPulseOut() from the interrupt; do not call from application code.
    void countPulseIn()  { ++pulsesIn_; }
    void countPulseOut() { ++pulsesOut_; }

    // Used by the interrupt handler to access the single active instance.
    static FlowSensor* instance_;

private:
    // Modified by the ISR and copied/reset atomically in update().
    // 16 bits are enough: the counters are emptied every FLOW_UPDATE_MS.
    volatile uint16_t pulsesIn_;
    volatile uint16_t pulsesOut_;

    uint32_t lastUpdateAt_;
    float bar_;   // the pressure given by setPressureBar()

    float volumeIn_;
    float volumeOut_;
    float lastInRate_;
    float lastOutRate_;
};

#endif
