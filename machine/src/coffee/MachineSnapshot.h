/*
  MachineSnapshot: what the machine is at the end of the control part of a pass (step 3a of logs/architecture_plan.md).

  Plain values, taken ONCE per pass by CoffeeMachine::takeSnapshot(), after the pressure, the extraction and the boiler have been
  updated (end of section 3 of CoffeeMachine::update()) and before the screen is fed (section 4, coffee/ScreenFeed). Whoever shows the state of the
  machine (the screen, later the console) reads it instead of asking each module: nothing is computed twice, and on the ESP32 the
  interface task will read a copy of it (under a mutex) without ever touching the control modules.

  Only what is SHOWN is here: what the machine decides with (learning, safeties, the flash) reads its modules as before. The settings
  are not here either: they are read from the editor (settings/ParameterEditor), their one owner.

  Kept small (RAM): one instance, a member of CoffeeMachine, no copy on the R4.
*/

#pragma once
#include <stdint.h>
#include "../settings/ExtractionState.h"

struct MachineSnapshot {
  uint32_t at = 0;                  // millis() of the pass it was taken in (the "now" of update())

  // ----- Boiler -----
  bool temperatureValid = false;    // false: the probe failed (ERR on the screen, the heater is off)
  float celsius = 0.0f;             // the temperature SHOWN: the probe minus the offset of the settings (tempOffset)
  bool heaterOn = false;            // the relay of the heater (the dot of the screen)

  // ----- Pressure -----
  bool pressurePresent = false;     // the transducer is read (PRESSURE_SENSOR)
  bool pressureValid = false;       // its value can be trusted
  float bar = 0.0f;                 // filtered; 0 while it cannot be trusted

  // ----- Extraction (also the flush, the warm up, MANUAL and the result of the last one) -----
  ExtractionState state = EXTRACTION_IDLE;
  bool active = false;              // something runs (the pump, or a paused extraction)
  bool weighed = false;             // the volume is the weight of the scale (the current or the last extraction)
  bool settlePending = false;       // the water that comes after the stop is still counted
  bool noWaterError = false;        // the drop blinks (no water, a pause, the overpressure)
  uint16_t volumeMl = 0;            // in the cup (ml or g), as the screen shows it
  uint16_t durationSeconds = 0;
  uint16_t phaseSecondsLeft = 0;    // the wait of the pre-infusion, the flush
  uint16_t preinfusionMlLeft = 0;
  float netVolumeMl = 0.0f;         // In - Out: what the arc of an extraction without the scale follows...
  float lossMl = 0.0f;              // ...against the target plus this loss...
  float waitElapsedSeconds = 0.0f;  // ...plus the wait of the pre-infusion
  float waitTotalSeconds = 0.0f;
  // The part done of what the arc shows for the phase that runs, 0..1, or -1 when the phase has no such arc: the pre-infusion in ml
  // and its wait (ExtractionController::preinfusionProgress, used when weighed), the flush and the warm up (onDemandProgress), the
  // duration of "Time" (timedProgress). The main phase of an extraction has none here: see netVolumeMl and cupGrams.
  float phaseProgress = -1.0f;

  // ----- Scale -----
  bool scaleReady = false;          // weights arrive: the target at rest is a weight
  bool scaleShown = false;          // a recent weight: the screen is the display of the scale
  float scaleGrams = 0.0f;          // that weight, as the scale gives it
  bool cupWeighed = false;          // the weight in the cup since the start of the extraction is known (a weighed one, a fresh weight)...
  float cupGrams = 0.0f;            // ...and here it is (the arc of a weighed extraction)
  uint8_t scaleBattery = 0;         // %, the last battery line of the scale
  bool scaleBatteryKnown = false;   // one was received

  // ----- Modes -----
  bool steaming = false;
  bool cooldown = false;            // the cooldown of the boiler after the steaming mode
  bool standby = false;
  bool screenOff = false;           // the standby has lasted screenOffMinutes: the backlight goes off
  bool settingsMode = false;
  bool settingsEditing = false;     // in the settings mode, a parameter is being edited (its row blinks)
};
