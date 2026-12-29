/*
  CurveRecorderXiao: the recorder of the ESP32. It takes two things from the same passes: the points of 500 ms that the screen draws, by the FlowRecorder of the
  Nano R4 itself, and the curve of the file, each value at its period (storage/CurveFile.h), in a place of the CurvePool.
*/

#pragma once
#include "../../hw/platform/xiao_s3/WallClock.h"
#include "../storage/CurvePool.h"
#include "FlowRecorder.h"

class CurveRecorder {
  public:
    // (each function as in FlowRecorder.h)
    void begin(uint32_t now) {
      points_.begin(now);
      curve_ = curvePool().toRecord(wallClock());
      nextAt_ = now + CURVE_TICK_MS;
      recording_ = true;
    }

    void update(uint32_t now, float inMl, float outMl, const float *weightG = nullptr, const float *bar = nullptr, uint8_t pumpLevel = 0,
                const float *setpointBar = nullptr, const float *celsius = nullptr, uint8_t heaterPercent = 0) {
      points_.update(now, inMl, outMl, weightG, bar, pumpLevel, setpointBar, celsius, heaterPercent);
      const CurveMoment moment = {inMl, outMl, weightG, bar, pumpLevel, setpointBar, celsius, heaterPercent};
      while (recording_ && curve_ != nullptr && (int32_t)(now - nextAt_) >= 0) {   // (a late pass: those that were due come at once)
        curve_->add(moment);
        nextAt_ += CURVE_TICK_MS;
      }
    }

    void stop() {
      points_.stop();
      recording_ = false;
    }
    void skip(uint32_t ms) {
      points_.skip(ms);
      nextAt_ += ms;
    }
    bool recording() const { return recording_; }

    void appendExtras(uint8_t flags) { points_.appendExtras(flags); }
    CurveInRam *samples() const { return curve_; }   // for Journal::beginCurve(); nullptr: no memory

    // For the screen
    uint16_t count() const { return points_.count(); }
    uint16_t version() const { return points_.version(); }
    uint16_t recordingId() const { return points_.recordingId(); }
    const uint8_t *pressures() const { return points_.pressures(); }
    const uint8_t *setpoints() const { return points_.setpoints(); }
    const uint8_t *pumps() const { return points_.pumps(); }   // for the verdict

  private:
    FlowRecorder points_;
    CurveInRam *curve_ = nullptr;
    uint32_t nextAt_ = 0;
    bool recording_ = false;
};
