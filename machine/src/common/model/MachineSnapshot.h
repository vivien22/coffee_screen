/*
  MachineSnapshot: what the machine is at the end of the control part of a pass.

  Plain values, taken ONCE per pass by MachineControl::takeSnapshot(), after the pressure, the extraction and the boiler have been
  updated (end of section 3 of CoffeeMachine::update()) and before the screen is fed (section 4, ui/UserInterface). Whoever shows the state of the
  machine (the screen, the console) reads it instead of asking each module: nothing is computed twice, and on the ESP32 the
  interface task will read a copy of it (under a mutex) without ever touching the control modules. (It is taken a second time in the
  pass where the steaming mode starts, after the screen was fed: the interface follows the mode in that very pass.)

  Only what the interface shows or judges the gestures with is here (in section 1 of a pass: the snapshot of the pass before): what the
  machine decides with (learning, safeties, the flash) reads its modules directly. The settings are not here either: the interface has
  its draft (ui/ParameterEditor). Nor is the settings mode, which is the interface's own (ui/UserInput).

  Kept small (RAM): one instance, a member of MachineControl, no copy on the R4.
*/

#pragma once
#include <stdint.h>
#include "ExtractionState.h"
#include "PastCoffee.h"
#include "PressureCurve.h"

struct MachineSnapshot {
  uint32_t at = 0;                  // millis() of the pass it was taken in (the "now" of update())

  // ----- Boiler -----
  bool temperatureValid = false;    // false: the probe failed (ERR on the screen, the heater is off, no other coffee starts: SafetyRules::probeFaultRefused())
  float celsius = 0.0f;             // the temperature SHOWN: the probe minus the offset of the settings (tempOffset)
  bool heaterOn = false;            // the relay of the heater (the dot of the screen)
  bool probeSilent = false;         // the probe has not been read for PROBE_SILENT_MS: no heat until it is. Not a fault: the screen says nothing of it

  // ----- Pressure -----
  bool pressurePresent = false;     // the transducer is read (PRESSURE_SENSOR)
  bool pressureValid = false;       // its value can be trusted
  bool pressureLost = false;        // it was good and is faulty, or never was good: a profile that needs it does not start (SafetyRules::pressureRefused())
  float bar = 0.0f;                 // filtered; 0 while it cannot be trusted
  // The phase that runs lets the encoder change its pressure, now (not in a pause): what it aims at (where its setpoint goes, not where it is on
  // the way), and a count of the turns taken in this phase, 0 before the first one (the screen then shows the target for a moment)
  bool pressureAdjustable = false;
  float pressureTargetBar = 0.0f;
  uint8_t pressureTurns = 0;

  // ----- Extraction (also the flush, the warm up, MANUAL and the result of the last one) -----
  ExtractionState state = EXTRACTION_IDLE;
  bool active = false;              // something runs (the pump, or a paused extraction)
  bool weighed = false;             // the volume is the weight of the scale (the current or the last extraction)
  bool settlePending = false;       // the water that comes after the stop is still counted...
  uint16_t settleMs = 0;            // ...for this long, from the stop, if nothing cuts it short (the cup taken off the scale, a flush)
  bool endedOnTarget = false;       // the last extraction stopped by itself on its target, a volume or a weight...
  bool endedOnTime = false;         // ...or it is a coffee that the duration of its last phase ended, before its target (coffeeEndedOnTime()): the tag TIME
  bool noWaterError = false;        // the drop blinks (no water, a pause, the overpressure)
  bool pressureLocked = false;      // the overpressure safety: nothing starts any more, only a reboot clears it
  bool utility = false;             // the profile that runs, or the last one that ran, is a utility ("Clean"): not a coffee, nothing to keep on the screen
  // The programme of a utility while it runs: its phases with the pump on are its steps. All 0 when none runs
  uint8_t step = 0;                 // the step in progress, from 1; in a phase with the pump off, the one just done
  uint8_t stepCount = 0;            // how many the programme has
  bool stepPumps = false;           // the pump pushes in the phase in progress; false: a pause between two steps
  bool descaling = false;           // the machine is locked in "Descale" (ExtractionController::descaling()): only the start button does something
  bool programmePaused = false;     // stopped, by the start button or by itself; the button resumes it: the step, the time and the arc stand still
  PauseReason pauseReason = PAUSE_NONE;   // why, of an extraction too
  bool basketMissing = false;       // it ended because the blind basket is not there; until something else than a flush is started
  uint16_t volumeTenths = 0;        // in the cup, tenths of ml or of g
  uint16_t flushTenths = 0;         // the water of the flush that runs, tenths of ml: volumeTenths stays the one of the last extraction
  uint16_t durationSeconds = 0;
  uint16_t phaseSecondsLeft = 0;    // the wait of the pre-infusion, the flush, the whole programme of a utility (ExtractionController::phaseSecondsLeft())
  uint16_t preinfusionTenths = 0;   // tenths of ml left to send in the pre-infusion, or in a phase of a utility that ends on its water; "Auto": sent so far
  float netVolumeMl = 0.0f;         // In - Out: what the arc of an extraction follows until the first drops are weighed...
  float lossMl = 0.0f;              // ...against the target plus this loss
  // The part done of the flush or of the warm up (ExtractionController::onDemandProgress), of the duration of "Time", or of the phase of a utility, its time or its water (timedProgress),
  // 0..1, for the arc; -1 for anything else (an extraction: see netVolumeMl and volumeTenths)
  float phaseProgress = -1.0f;
  // The pressure of the extraction in progress or of the last one, for the graph in live and the one of the result; "Manual"
  // and "Time" too, though the journal does not keep them. Nothing in it without a pressure to trust. While the extraction runs it
  // grows in a width that goes by steps (LIVE_GRAPH_SECONDS). After the stop it still grows while settlePending, by the pressure
  // that falls, in a width settled at the stop (MachineControl::takePressureCurve()).
  PressureCurve pressureCurve;
  Verdict verdict;                  // how the last coffee ran, once its last drops are counted; nothing for what is not a coffee of the journal
  PastCoffee pastCoffee;            // a coffee of the journal shown again at rest

  // ----- Tank -----
  bool waterSensor = false;         // the water level sensor was detected at the start
  int8_t waterPercent = -1;         // the level, measured at rest and kept while water runs; -1 = not known
  bool tankEmpty = false;           // nothing that needs water starts (MachineControl::tankEmpty()): the drop blinks, to say why
  bool contactsLost = false;        // the buttons are not read any more: nothing that needs water starts either

  // ----- Scale -----
  bool scaleReady = false;          // weights arrive: the target at rest is a weight
  bool scaleShown = false;          // a recent weight: the screen is the display of the scale
  float scaleGrams = 0.0f;          // that weight, as the scale gives it
  uint8_t scaleBattery = 0;         // %, the last battery line of the scale
  bool scaleBatteryKnown = false;   // one was received
  // An event, not a state: the scale has just connected (it sends its battery once). The count goes up by one at each battery line
  // (it wraps around); whoever shows it keeps the count it handled last and acts when the two differ. Read late, or twice, the event is
  // still seen exactly once: nothing has to be told to the interface at the moment the line comes.
  uint8_t scaleBatteryLines = 0;
  uint8_t taresAsked = 0;           // an event too: a tare was asked of the scale (the line TARE), a count that wraps around
  uint32_t scaleBatteryAt = 0;      // millis() when the last one came: what it is shown from

  // ----- Modes -----
  bool steaming = false;
  bool cooldown = false;            // the cooldown of the boiler after the steaming mode
  bool standby = false;
  bool screenOff = false;           // the standby has lasted screenOffMinutes: the backlight goes off
  bool machineOff = false;          // its ON/OFF switch is open (a board that stays powered): a standby that nothing ends, the screen off
  uint32_t lastActivityAt = 0;      // the last action, or what counts as one (an extraction, a calibration...): the timeout of the settings mode

  // ----- What the gestures need to know -----
  bool calibrating = false;         // a step of the calibration of the pressure runs (console line c): a push stops it, nothing else
  bool calOffered = false;          // the last extraction can be calibrated with the weight of its cup (CAL is in the menu)...
  uint16_t calEstimateMl = 0;       // ...and what it gave: the first value of CAL
  float settingsLossMl = 0.0f;      // the loss of the settings in force: the control corrects it (CAL, scale), the draft follows
  // The settings in force were REPLACED (from the phone, MachineControl::replaceSettings()): an event to be seen once, so a count (it
  // wraps around), as scaleBatteryLines. Nobody reads it on the R4, where the application tells the interface in the very pass of
  // the line (ConsoleHost): it is the seam of the ESP32 port, where the draft of the interface will follow it.
  uint8_t settingsReplacedCount = 0;
};
