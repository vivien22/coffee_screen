// FlowSensor.cpp: pulse counting of the two flow sensors, volumes and flow rate.
#include "../../common/config/Config.h"

#include "FlowSensor.h"
#include "FlowInCorrection.h"
#include "../platform/Platform.h"

// Takes the pulses of the two flow sensors (counted by the board, see platform/), and turns them into volumes and flow rate.
FlowSensor::FlowSensor() :
    lastUpdateAt_(0),
    bar_(0.0f),
    volumeIn_(0.0f),
    volumeInPulsed_(0.0f),
    volumeOut_(0.0f),
    lastInRate_(0.0f),
    lastOutRate_(0.0f)
{
}

void FlowSensor::begin()
{
    platformPulsesBegin();
    lastUpdateAt_ = millis();
}

// Call from loop(): every FLOW_UPDATE_MS, the pulses counted since the last time are converted
// into volumes and flow rates (the actual elapsed time is used for the rates).
void FlowSensor::update()
{
    const uint32_t now = millis();
    const uint32_t durationMs = now - lastUpdateAt_;

    if (durationMs < FLOW_UPDATE_MS) {
        return;
    }
    lastUpdateAt_ = now;

    const FlowPulses pulses = platformPulsesTake();

    const float minutes = durationMs / 60000.0f;
    const float volumeInPulsed = flowInCorrectedMl(pulses.in, durationMs, bar_);
    const float volumeIn = volumeInPulsed + gap_.ml(pulses.in);
    gap_.counted(pulses.in, durationMs);
    volumeInPulsed_ += volumeInPulsed;
    const float volumeOut = pulses.out / FLOW_K_FACTOR_OUT;
    volumeIn_ += volumeIn;
    volumeOut_ += volumeOut;
    lastInRate_ = volumeIn / minutes;
    lastOutRate_ = volumeOut / minutes;
}

// In - Out including the pulses that update() has not converted yet (the pulses counted since it ran).
float FlowSensor::getNetVolumeLive()
{
    const FlowPulses pulses = platformPulsesWaiting();

    const float in = flowInCorrectedMl(pulses.in, millis() - lastUpdateAt_, bar_) + gap_.ml(pulses.in);   // corrected as update() will
    const float out = pulses.out / FLOW_K_FACTOR_OUT;
    return (volumeIn_ + in) - (volumeOut_ + out);
}

// Begin a new extraction and clear previous measurements.
void FlowSensor::startExtraction()
{
    resetVolume();
}

// Stop reporting instantaneous flow. Accumulated volumes are preserved.
void FlowSensor::stopExtraction()
{
    lastInRate_ = 0.0f;
    lastOutRate_ = 0.0f;
}

// Reset pulse counters and accumulated measurements.
void FlowSensor::resetVolume()
{
    platformPulsesTake();   // those that wait do not count

    lastUpdateAt_ = millis();
    volumeIn_ = 0.0f;
    volumeInPulsed_ = 0.0f;
    gap_.reset();
    volumeOut_ = 0.0f;
    lastInRate_ = 0.0f;
    lastOutRate_ = 0.0f;
}
