/*
  WaterLevel: the water in the tank, from an ultrasonic sensor above it (HC-SR04P). How it is spoken to, I2C or Trig / Echo, is not
  known here: platform/DistanceSensor.h. See "The water level of the tank" in docs/DOCUMENTATION.md.

  A measurement: asked in one pass, its distance taken in another, 200 ms later. In I2C each is a transaction on the bus of the pump dimmer:
  update() makes ONE at most and never waits for the sound. The machine calls it only at rest, in a pass where the dimmer left the bus
  free (MachineControl::updateDimmer()): a sensor that hangs the bus can not delay a pump that runs.

  The sensor is DETECTED at the start: it is there if it answers one of the first WATER_LEVEL_DETECT_TRIES measurements, for the
  whole run. One that was not detected is never asked again (on the ESP32 it is still looked for, DISTANCE_SEARCH_ENDS). One that was and gives
  no good distance WATER_LEVEL_LOST times in a row has no level any more (unknown), and is still asked: a loose wire that holds again brings it back.

  The level is the median of the last WATER_LEVEL_MEDIAN distances, and is not known before that many were measured, at the start as
  after a loss: a bad echo is never the level, even the first one.
*/

#pragma once

#include <stdint.h>
#include "../../common/config/Config.h"

class WaterLevel {
  public:
    void update(uint32_t now);

    bool present() const { return present_; }            // detected at the start
    int16_t distanceMm() const { return distanceMm_; }   // from the sensor to the water, -1 = not known

    // The level in %, 0 at emptyMm or further and 100 at fullMm or nearer, -1 = not known. It holds against the tremble of the sensor
    // (+-2 %): a change of WATER_LEVEL_STEP_PERCENT is ignored, but for the two ends, which are always reached.
    int8_t percent(int16_t fullMm, int16_t emptyMm);

    // The line of the command l of the serial console, after "WATER"
    void takeStatus(char *line, uint16_t size) const;

  private:
    void measured(int16_t mm);
    void missed();

    int16_t window_[WATER_LEVEL_MEDIAN] = {};      // the last distances, the oldest at next_
    uint8_t next_ = 0;
    uint8_t held_ = 0;                 // the distances measured since the start or the last loss, WATER_LEVEL_MEDIAN at most
    int16_t distanceMm_ = -1;          // their median
    int16_t lastMm_ = -1;              // the last good one, as measured
    int8_t percent_ = -1;              // the last level given

    bool present_ = false;
    bool asked_ = false;               // a measurement was asked once
    bool waiting_ = false;             // it was acknowledged: its distance is to be read
    uint32_t askedAt_ = 0;
    uint8_t tries_ = 0;                // measurements asked before the detection
    uint8_t missedInRow_ = 0;
    uint32_t readings_ = 0, lost_ = 0; // good distances, and measurements that gave none
};
