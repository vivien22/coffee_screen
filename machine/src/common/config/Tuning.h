/*
  Tuning.h: the machine itself: the limits and defaults of the settings, the thresholds, the calibrations, the safeties and the
  constants of the regulations. Included by Config.h.
*/

#pragma once

// ---------- The "Time" profile ----------
// The duration of the "Time" profile (s), set in the settings mode; its default is the one of docs/profiles/time.json
#define TIME_MIN_SECONDS         1
#define TIME_MAX_SECONDS         120      // as DURATION_MAX; from 100 s the digits are small (three large ones do not fit)

// ---------- Parameters (limits and defaults of the settings) ----------
#define VALUE_MIN            0
#define TEMPERATURE_MAX      150     // the steaming temperature (140-145 degrees C, set by hand)
// The temperature of the coffee is set between these two (decided by the user 2026-12-23). In the data flash a value out of them, as any
// setting out of its limits, takes its default; the console refuses it.
#define BREWING_TEMPERATURE_MIN  85
#define BREWING_TEMPERATURE_MAX  100
// The digits of a value have a fixed width (see Display.cpp): the volume has 2 digits at most, and the values
// shown next to a tag in the duration field (WAIT, FLUSH) 1 digit, so that nothing leaves the round screen or
// overlaps the tag.
#define VOLUME_MAX           99
#define DURATION_MAX         120     // the software limit of an extraction (s): it stops with an error after that
#define DEFAULT_TEMPERATURE  93      // used when the EEPROM has never been written
// The default volume, pre-infusion and wait are not here: they come from the AUTO profile (docs/profiles/current_auto.json).
// Steaming mode (the steam switch, between PIN_STEAM_SWITCH and GND with the internal pull-up: closed = steam, open = brewing.
// Only a move of the switch counts: closed at power-up, or still closed after the timeout, it has to be opened and closed again): the heater only regulates the steaming temperature (SteamingTemp in the EEPROM,
// the temperature of the brewing is BrewingTemp), no extraction, the screen shows the temperature alone. The temperature
// is set with the encoder (shown STEAM_SETPOINT_SHOW_MS after each turn, then the measured one is shown again).
#define DEFAULT_STEAMING_TEMPERATURE  135    // used when the EEPROM has never been written

// ---------- The calibration of the pressure regulation (pump/PressureCalibration.h, console line "c <step>") ----------
#define PRESSURE_CAL_STOP_BAR         11.5f    // the pump stops here (asked by the user 2026-12-11): the overpressure safety (PRESSURE_MAX_BAR) would lock the machine until a reboot
#define PRESSURE_CAL_OPV_MAX_MS       20000UL  // the OPV step gives up without a plateau
#define PRESSURE_CAL_PLATEAU_BAR      0.1f     // the OPV plateau: the peak grows by less than this...
#define PRESSURE_CAL_PLATEAU_MS       2000UL   // ...for this long
// The plateau is real only if the pump still pushes water and the pressure holds: a tank that runs dry on it lets the pressure fall by some
// 4 bar/s, without a new peak either. Not judged against the peak alone: the start of the pump overshoots (0.85 bar seen, 2026-12-11).
#define PRESSURE_CAL_OPV_MIN_BAR      3.0f     // no plateau under this: a pressure left over while the circuit fills (OPV: 9 to 11 bar)
#define PRESSURE_CAL_OPV_PULSE_MS     300UL    // the last pulse of In is newer than this (2 ml/s or more: one every 42 ms, 11.81 pulses/ml)
#define PRESSURE_CAL_OPV_HOLD_MS      500UL    // over the end of the plateau, this long...
#define PRESSURE_CAL_OPV_HOLD_BAR     0.3f     // ...the pressure falls by less than this
#define PRESSURE_CAL_OPV_UNDER_PEAK_BAR 1.5f   // and it is not further under the peak
// "c opv <count>": several measurements in a row. Between two the pump rests with the valve OPEN (asked by the user 2026-12-22: the
// pressure is let out through the grouphead so that the OPV closes again): each one is a new climb to the plateau, from no pressure.
#define PRESSURE_CAL_OPV_COUNT_MAX    10       // a measurement takes about 5 s of pump at 100 %: a minute of it in all, spread over the rests
#define PRESSURE_CAL_OPV_REST_BAR     0.5f     // the next measurement starts under this (the valve is open: the pressure is gone)...
#define PRESSURE_CAL_OPV_REST_MIN_MS  2000UL   // ...and not before this (the OPV has the time to close)
#define PRESSURE_CAL_OPV_REST_MAX_MS  30000UL  // the pressure does not fall (a blind basket in the grouphead): the series stops
// "c filter": the valve CLOSED (the pressure climbs to the OPV and stays), every window of the transducer recorded raw and
// filtered; the end of the record (the last PRESSURE_CAL_FILTER_WINDOW_MS) gives the noise of both and the slope, the rise gives the lag
#define PRESSURE_CAL_FILTER_LEVEL     80       // the pump level (less than 100 %: a smaller overshoot at the OPV)
#define PRESSURE_CAL_FILTER_MS        6000UL   // recorded from the start of the pump
#define PRESSURE_CAL_FILTER_WINDOW_MS 1500UL   // the end of the record that is judged
// The flow step: the two flow sensors against each other. With the valve closed all the water of In comes back through Out, so once the
// pressure has settled both count the same water; long enough for the pulses to give the ratio to better than 1 %.
#define PRESSURE_CAL_FLOW_LEVEL       60       // the pump level when none is given
#define PRESSURE_CAL_FLOW_SETTLE_MS   5000UL   // the pressure climbs and the circuit fills: not counted
#define PRESSURE_CAL_FLOW_MS          30000UL  // the whole step, the settling included
#define PRESSURE_CAL_NO_WATER_MS      3000UL   // no pulse of In this long at a level that pumps: stopped
#define PRESSURE_OPV_STORED_MIN_BAR   1.0f     // the pressure of the OPV kept by "c opv save" is read back from here to PRESSURE_CAL_STOP_BAR, else "none"
#define PRESSURE_ZERO_MIN_RATIO       0.08f    // the zero taken by "c zero" must be within 0.4..0.6 V (nominal 0.5 V)
#define PRESSURE_ZERO_MAX_RATIO       0.12f
// Without any action for STEAM_TIMEOUT_MINUTES the steaming mode is left by itself (through the cooldown, as when the switch is opened). 0 = never.
#define STEAM_TIMEOUT_MINUTES         5
// Leaving the steaming mode (switch opened, or timeout) cools the boiler down (boiler/BoilerCooldown.h): the pump pushes cold water through the
// boiler and out of the grouphead (valve open, into the drip tray) in pulses, until the probe is at most COOLDOWN_DONE_MARGIN above the
// brewing setpoint. The pulses are followed by a rest because the probe is outside the boiler and answers late (10 s or more).
// First guesses that work on the machine (2026-12-04): too much undershoot = a larger margin or a longer rest.
#define COOLDOWN_DONE_MARGIN          2.0f      // degrees C over the setpoint (probe): done under it
#define COOLDOWN_FIRST_PULSE_MS       10000UL   // the first pulse is longer: the boiler is far too hot, the probe is slow to show it
#define COOLDOWN_PULSE_MS             5000UL    // then the pump runs this long...
#define COOLDOWN_REST_MS              8000UL    // ...then rests this long: the probe shows nothing for about 7.5 s after the water starts
// The probe LAGS (pid-tuning data of 2026-11-17, 100 ml through the boiler: it starts to fall 6-9 s (mean 7.5 s) after the pump starts and
// falls on for 8-11 s after it stops, about 4.4 C more after 100 ml at 75 C over the inlet). So the end is decided on the probe minus what the
// water pumped in the last COOLDOWN_LAG_MS has still to take off (COOLDOWN_LAG_DEG_PER_ML per ml, a little above the measured 0.044 because
// the heater is off here and the boiler is hotter): first guesses that work on the machine.
#define COOLDOWN_LAG_MS               16000UL   // the water pumped during this time is not fully seen by the probe yet (at most 20 s)
#define COOLDOWN_LAG_DEG_PER_ML       0.07f
#define COOLDOWN_RINSE_MS             20000UL   // the last step: the pump with the valve CLOSED, so the water goes out through the OPV return and the
                                                // Out sensor (rated 100 C: steam came back there once), which it cools; then the cooldown is over
#define COOLDOWN_MAX_ML               300.0f    // the steam wand left open: at most this much water
#define COOLDOWN_MAX_MS               140000UL
#define COOLDOWN_NO_FLOW_MS           3500UL    // less than COOLDOWN_NO_FLOW_ML by then in a pulse: no water, the pump stops (the drop blinks)
#define COOLDOWN_NO_FLOW_ML           1.0f
// The settings are written to the EEPROM this long after the last change (a block of the data flash is erased and programmed, the
// loop waits for it): turning the encoder in the steaming mode writes once, when the user stops, and never during an extraction.
#define SETTINGS_SAVE_DELAY_MS        1500UL
// A block of the data flash that could not be written is asked again this long after (storage/StorageScheduler.h), not in every pass:
// a try that fails may cost the time of a block operation
#define FLASH_RETRY_MS                1000UL
// Pre-infusion: volume (ml) and wait time (seconds). 0 skips the matching step (see docs/DOCUMENTATION.md, "Extraction phases").
// The setting of the pre-infusion: 0 = "Off" (none), 1 to PREINFUSION_MAX_ML = the volume (ml), PREINFUSION_AUTO = "Auto" (it ends
// when the puck resists, see below). The encoder goes Off, Auto, 1 ml, 2 ml... (ParameterEditor.cpp): Auto is stored above the
// volumes so that a volume keeps its value.
#define PREINFUSION_MAX_ML                50
#define PREINFUSION_AUTO                  (PREINFUSION_MAX_ML + 1)
#define PREINFUSION_WAIT_MAX_SECONDS      30   // long enough for a "bloom" (asked by the user 2026-12-08)
// The flush: water through the grouphead on a push of the select button, for the time of the setting.
#define FLUSH_MIN_SECONDS                 1
#define FLUSH_MAX_SECONDS                 10
#define DEFAULT_FLUSH_SECONDS             5
// The warm up of the cup (long or double push of the select button): this much water (In - Out, ml) into the cup.
#define WARM_MIN_ML                       30
#define WARM_MAX_ML                       100
#define DEFAULT_WARM_ML                   60

// The profile chosen at rest says how an extraction runs: up to a target volume (pre-infusion included), or manual (the
// "Manual" and "Time" profiles).
//
// The settings are saved in EEPROM by the machine, never by the user, and only at these moments (and
// only when a byte changed, so the EEPROM wears only when a value really changes):
//   - the validation of a parameter in the settings mode, and every way out of the mode,
//   - the start of an extraction, a flush or a warm up (what was being set is validated),
//   - the choice of a profile, a CAL weight, the loss corrected by the scale,
//   - the steaming temperature turned in the steaming mode,
//   - a line "s <name> <value>" of the phone.
// A temperature setpoint is applied to the heater at the same moments.

// ---------- Temperature offset and standby ----------
// On this coffee machine (Ascaso Steel Uno Pro) the temperature of the boiler probe is higher than the temperature
// of the water at the grouphead. The setpoint and the temperature shown are the temperature of the
// water at the grouphead: the heater regulates the probe at setpoint + TEMPERATURE_OFFSET and the screen shows
// probe - TEMPERATURE_OFFSET (degrees C). Set it to 0 if your probe reads the same as the water at the grouphead.
#define TEMPERATURE_OFFSET   5
// The offset, the standby, the steaming timeout and the level of the pump in the pre-infusion can be changed from the phone
// (console/RemoteSettings.h): TEMPERATURE_OFFSET, STANDBY_MINUTES and STEAM_TIMEOUT_MINUTES are then only the defaults.
#define TEMPERATURE_OFFSET_MAX     15
#define STANDBY_MINUTES_MAX        240   // 0 = no standby
#define STEAM_TIMEOUT_MINUTES_MAX  60    // 0 = never
#define PREINFUSION_PUMP_MIN       44    // %, the lowest level (0 = the level of the profile). Not 42 (FLOW_LIMIT_MIN_LEVEL): the no-flow
                                         // safety needs NO_FLOW_MIN_ML in NO_FLOW_TIMEOUT_MS (0.4 ml/s); measured 0.14 ml/s at 42, 0.93 at 44
// The timeout of the pre-infusion (s), in volume as in "Auto": ONE setting of the phone, its default is the duration of the
// pre-infusion phase of the profile (30 s). At the timeout a pre-infusion in volume goes on to the next phase (the wait); an "Auto" one
// whose puck did not resist goes on to the extraction itself, without the wait (asked by the user 2026-12-06), up to the target volume.
#define PREINFUSION_TIMEOUT_MIN_SECONDS       5
#define PREINFUSION_TIMEOUT_MAX_SECONDS       120

// "Auto" pre-infusion (asked by the user 2026-12-05): the pump runs until the puck resists (control/PuckResistance.h). While the puck
// is not full the water goes freely into it, without pressure; once it is full, the pressure rises.
//
// The PRESSURE tells it (decided by the user 2026-12-24): the pre-infusion ends when it stays at PREINFUSION_AUTO_PRESSURE_BAR or more for
// PREINFUSION_AUTO_CONFIRM_MS. The 2 bar are a first guess of the assistant, from four "Adaptive" curves (the pressure goes from 1.2 to
// 3.5 bar in 2.5 to 4.5 s, the noise of the transducer is 0.01 bar): to tune on the machine.
//
// Without a pressure that can be trusted (no transducer, or a fault), and only then, the FLOW tells it: the pressure rises to the
// OPV, which opens, the flow In drops and the flow Out appears (In + Out stays about the same). Both show in the flow of the water that
// stays (In - Out), which drops twice as fast as In alone: the pre-infusion ends when that flow falls under
// PREINFUSION_AUTO_DROP_PERCENT of the highest flow seen in the phase, for PREINFUSION_AUTO_CONFIRM_MS (the sensors give a new flow every
// FLOW_UPDATE_MS). It only works if the pressure reaches the one of the OPV (a pump level too low never makes it open).
//
// The first PREINFUSION_AUTO_SETTLE_MS are judged by neither: the pump starts, the valve has just opened.
#define PREINFUSION_AUTO_PRESSURE_BAR         2.0f
#define PREINFUSION_AUTO_SETTLE_MS            2000UL
#define PREINFUSION_AUTO_DROP_PERCENT         80      // at 60 % for 500 ms the end of the pre-infusion was often not detected
#define PREINFUSION_AUTO_CONFIRM_MS           300UL   // the pressure must stay over its threshold (the flow: under its own) this long
#define PREINFUSION_AUTO_MIN_PEAK_ML_PER_S    1.0f    // a lower highest flow is not judged (the pump hardly runs)

// Standby: after STANDBY_MINUTES without any action (encoder turn or push, extraction) the heater is switched
// off and the welcome picture replaces the screen. Any action wakes
// the machine up (that first action is ignored) and the screen comes back. Nothing is saved:
// after a reboot the machine is awake. 0 = no standby.
#define STANDBY_MINUTES      30
// The ON/OFF switch of the machine, on a board that stays powered (the ESP32): a new position counts once it has held that long (MachineSwitch.h)
#define MACHINE_SWITCH_HOLD_MS     100UL
// Switched on again, the board restarts once what waits is in the data flash. If it still is not this long after (a flash that refuses its
// writes), the board restarts all the same: the machine must not stay dark. Some tries, FLASH_RETRY_MS apart.
#define MACHINE_RESTART_WAIT_MS   5000UL
// A restart asked by the network of the ESP32 (a new firmware) waits until nobody has touched the machine for this long
#define RESTART_IDLE_MS           10000UL
// The same before a profile that came by the network takes its place: not under a hand that is about to push the start button
#define PROFILE_CHANGE_IDLE_MS    2000UL
// This long after the standby began, the screen is switched off (backlight off, the picture stays drawn under it); any action wakes
// the machine as above. Asked by the user 2026-12-08, the machine staying powered. 0 = the picture stays lit. The default of the
// setting "screenoff" of the phone (0 to STANDBY_MINUTES_MAX).
#define STANDBY_SCREEN_OFF_MINUTES  10

// ---------- Temperature sensor (MAX31865 + PT100) ----------
#define RREF                       428.0
#define RNOMINAL                   100.0
#define VALID_TEMPERATURE_MIN      0
#define VALID_TEMPERATURE_MAX      199
#define RTD_THREE_WIRE             false   // true for a 3-wire PT100 (2-wire and 4-wire: false)
#define MAX31865_SPI_HZ            1000000UL
#define SENSOR_PERIOD_MS           250UL
#define TEMP_FILTER_TIME_CONSTANT  2.0     // low-pass filter time constant (s)
// No good reading of the probe (TemperatureSensor) for longer than this: no heat until the next one (decided by the owner 2026-12-28, SafetyRules::probeSilentHeaterOff()).
// Four readings missed. Longer would let the boiler climb unseen, about 1.1 C per second at full power; shorter would come close to what is
// ordinary: a period (250 ms) plus the longest pass (a drawing of about 140 ms, a block of the data flash of about 50 ms).
#define PROBE_SILENT_MS            1000UL

// ---------- Heater ----------
// The power comes from a model of the boiler (boiler/BoilerControl.h): its gains and the values of the boiler (power, losses, inlet water)
// are in boiler/BoilerModel.h, generated by tools/mpc/export_firmware.py.
#define HEATER_WINDOW_MS     1000      // the relay is on for a part of each window
#define HEATER_MAX_LATE_MS   2000UL    // a loop blocked longer than this: the model starts again from the probe
// No heat with the probe more than this over the setpoint, whatever the model asks (asked by the user 2026-12-14). No message; the
// heat comes back under it. It protects neither from a relay that sticks nor from a probe that came loose and reads too low.
#define HEATER_OVERHEAT_C    10.0f
// The steaming mode: full power as soon as the temperature is STEAM_FULL_POWER_BELOW under the setpoint (the steam drawn makes it drop
// ~12 C in a few seconds, measured 2026-11-26); the model goes on and takes over above it
#define STEAM_FULL_POWER_BELOW  1.0f

// The heat meant for the water stops this long before the water (control/WaterEnd.h, tools/mpc/README.md): simulated, the overshoot after a
// coffee goes from 1.6 to 0.4 C, and an end predicted 3 s too early or too late hardly changes it
#define WATER_END_S          6.0f
#define WARM_END_S           3.0f      // the same for the warm up of the cup: longer only makes the drop larger (simulated)
#define WATER_END_BACK_S     2.0f      // once stopped, it comes back only if this much more than that is left
#define WATER_END_RATE_TAU_S 2.0f      // smoothing of the flow into the cup
#define WATER_END_MIN_RATE   0.3f      // ml/s: under it the end is not predicted

// ---------- Flow sensors ----------
// Calibration, in pulses per millilitre. In: water entering the boiler. Out: return of the OPV valve.
// In: weighed on 2026-12-02 (cold water, no boiler, 10 runs, 1029 ml), docs/calibration/weighed_2026-12-02.csv.
// Out: the Digmesa Nano Brass 1.2 mm without divider, just before the OPV valve, weighed the same day.
// See docs/DOCUMENTATION.md, "Calibration of the flow sensors".
#define FLOW_K_FACTOR_IN             11.81f
#define FLOW_K_FACTOR_OUT            30.68f
// The In sensor does not read the same at every flow nor at every pressure: what it reads with FLOW_K_FACTOR_IN is corrected by a
// straight line and a term of the pressure, weighed on 2026-12-22 (drivers/FlowInCorrection.h; asked by the user). Out agreed with
// the scale and is not corrected.
#define FLOW_IN_GAIN                    0.906f   // real = FLOW_IN_GAIN x read...
#define FLOW_IN_OFFSET_ML_S             0.266f   // ...+ this (only while the sensor gives pulses)...
#define FLOW_IN_PRESSURE_ML_S_PER_BAR   0.0159f  // ...+ this per bar...
#define FLOW_IN_PRESSURE_FROM_BAR       5.0f     // ...over this pressure (no effect seen under it)
#define FLOW_IN_GAP_MAX_MS              1000UL   // counts without a pulse this long at most, between two that have some, get the offset too (a slow flow)
#define FLOW_UPDATE_MS               250UL     // period of the volume / flow rate computation
// The curve of the flow In and Out of each AUTO extraction, kept in the journal (see storage/Journal.h, control/FlowRecorder.h): one sample
// every CURVE_SAMPLE_MS (twice the period of the sensors: the pulses of In are 0.08 ml each, so a sample is good to 0.2 ml/s), up to
// CURVE_SAMPLES of them (90 s: an extraction lasts 40 to 50 s with its pre-infusion; a longer one is recorded up to 90 s).
// It stops with the extraction, once its values are final (a few seconds after the stop of the pump).
#define CURVE_SAMPLE_MS              500UL
#define CURVE_SAMPLES                180
// The same measures, printed on the console during the extraction for the bridge (console/ConsoleEvents.h): one line every LIVE_SAMPLE_MS
#define LIVE_SAMPLE_MS               100UL
// The past coffees shown again at rest (asked by the user 2026-12-23): an extraction shorter than this is no coffee to look at (a false
// start, a push by mistake), it is not in their list. Nor is one that did not go to its end (storage/Journal.h, wentToItsEnd())
#define PAST_COFFEE_MIN_SECONDS      10

// ---------- Extraction ----------
#define VOLUME_PERIOD_MS             250UL     // volume check / end of extraction

// The target volume is the volume wanted in the cup. The flow sensors measure the water that
// enters the boiler (In) and the water that comes back through the OPV valve (Out); the water
// that really stays in the system is In - Out. Not all of it ends in the cup: the puck retains some
// (it depends on the dose and on the coffee) and some is sent to the drip tray when the valve opens
// at the end of the extraction (backflush). The sum is the "loss":
//   volume shown on the screen = (In - Out) - loss, never below 0
// The extraction ends when it reaches the target volume, i.e. when In - Out reaches target + loss.
// The loss is a setting (saved in EEPROM), corrected by the machine itself: after an AUTO extraction
// the CAL parameter appears in the settings mode, the real weight of the cup is entered
// there (1 g = 1 ml), and its validation corrects the loss:
//     measured loss = (In - Out) - real volume
//     new loss = loss + CALIBRATION_GAIN * (measured loss - loss)        (kept between 0 and LOSS_MAX_ML)
// An extraction that gave less than CALIBRATION_MIN_ML (stopped at once...) is not offered.
#ifndef DEFAULT_LOSS_ML   // (the tests of the arithmetic of the extraction build with 30: test/run.sh)
#define DEFAULT_LOSS_ML              50.0f     // used when the EEPROM has never been written
#endif
#define LOSS_MAX_ML                  200.0f

// Without the scale, once the pressure shows that the group and the puck are full, the water is counted from that point.
// What enters before changes from one extraction to the next (In - Out - weight from 37 to 55 ml on journal #180, #189..#192); counted
// from 1 bar it is 3 to 7 ml above the weight on the same five. So the loss above is only used while (or if) the pressure never got
// there; from there on it is a small one of its own, per profile, corrected by the scale and by CAL like the other.
#define PUCK_FULL_BAR                1.0f      // the pressure that says the puck is full...
#define PUCK_FULL_HOLD_MS            500UL     // ...held this long (a spike of the pump that starts is not it)
#define PUCK_FULL_MIN_ML             20.0f     // ...and not before this much water (In - Out): no puck is full earlier
#define PUCK_SHOW_MIN_ML             65.0f     // until the puck is full or this much water, the cup stays at 0 while the extraction runs (no number that falls back)
#define DEFAULT_BAR_LOSS_ML          4.4f      // the loss counted from there, until it has been corrected (mean of the five above)
#define BAR_LOSS_MAX_ML              25.0f

// The first drop (volume/FirstDrop.h): from 1 bar, a learned delay; the water of that interval corrects the count from 1 bar.
// Only for a profile that ShotProfile::countsFirstDrop() accepts, and only once the scale has shown a first drop for that profile.
#define FIRST_DROP_WEIGHT_G            0.3f      // the cup weight that says the first drop fell (the Dot jumps 0.3 to 0.6 g at once)...
#define FIRST_DROP_WEIGHT_HOLD_MS      3000UL    // ...if it stays over it this long
#define FIRST_DROP_DELAY_MAX_S         25.0f     // a drop later than this after 1 bar teaches nothing (and the byte holds 25.5 s)
#define FIRST_DROP_VOLUME_MAX_ML       127.0f    // the most water of that interval that is kept (the byte holds halves of ml)
#define FIRST_DROP_GAIN                0.3f      // the part of the difference learned after the first coffee (as the stop delay)
#define FIRST_DROP_CORRECTION_MAX_ML   10.0f     // the most the cup is moved by it (the study saw -3 to +3 ml)

// ---------- Flow limit of the main extraction (see pump/FlowLimit.h) ----------
#define DEFAULT_FLOW_LIMIT_TENTHS         0      // default: 0 = no limit (0.0 ml/s on the screen), also when the EEPROM is blank
#define FLOW_LIMIT_MIN_TENTHS             5      // 0.5 ml/s, the lowest limit: the no-flow safety needs 2 ml in 5 s
#define FLOW_LIMIT_MAX_TENTHS             80     // 8.0 ml/s, the highest limit (the setting goes up in steps of 0.1 ml/s)
// The pressure a profile holds in its main extraction, when it lets the user choose it (ShotProfile::takesPressure(): "Flat"),
// in whole bar (asked by the user 2026-12-24, from 1 bar since 2026-12-26). Its default is the pressure of the JSON.
#define PRESSURE_TARGET_MIN_BAR           1
#define PRESSURE_TARGET_MAX_BAR           9
// The same pressure changed by the encoder while the extraction runs, between the same limits, in a phase that allows it
// (ProfilePhase::adjustable, asked by the user 2026-12-26): what one notch adds, and how fast the setpoint goes to the new target.
// That speed is the one of the ramp of "Flat" (6 bar in 3 s): a step would make the regulation overshoot, and a notch still takes a
// quarter of a second only.
#define PRESSURE_TURN_STEP_BAR            0.5f
#define PRESSURE_TURN_BAR_PER_S           2.0f
#define FLOW_LIMIT_WINDOW_MS              1000UL // the flow In is measured this often, and the level of the pump corrected
#define FLOW_LIMIT_START_LEVEL            60     // level of the pump (%) at the start of RUNNING, before the first measure (to tune)
#define FLOW_LIMIT_MIN_LEVEL              PUMP_START_LEVEL // the lowest level the limit uses (%), the one floor of the pump (asked by the user 2026-12-24): measured 2026-12-08, nothing up to 40 %, 0.14 ml/s at 42, 0.93 at 44
#define FLOW_LIMIT_GAIN                   5.0f   // correction of the level per window: % per ml/s of difference with the limit
// The "constant-flow" pump of a profile (asked by the user 2026-12-08, FIRST GUESSES; no profile has it today): the phase starts with the pump at
// 100 %, the flow In - Out is measured once the puck has settled, and that flow is then a ceiling (FlowLimit on In - Out, the gain above)
#define CONSTANT_FLOW_SETTLE_MS           3000UL // full pump before the measure: the puck is pressed and the flow steadies
#define CONSTANT_FLOW_MEASURE_MS          2000UL // the flow In - Out is averaged over this time (8 updates of the flow sensors)
// Once measured, the pump goes straight to this level, then the limit takes over (journal #148 / #149 of 2026-12-08: from 100 % the limit
// needed 5 to 7 s to get down to about 85 %, above which the level hardly changes the flow: In - Out rose 35 % over the measured flow)
#define CONSTANT_FLOW_START_LEVEL         85     // % (to tune)
// A flow of -1 in a profile (last phase of "Adaptive", decided by the user 2026-12-24): the flow through the puck (In - Out) at the end of
// the phase before, which held a pressure, is held (pump/HoldMeasure.h, PumpController::takeMeasuredFlow()). Apart from the values of
// the "constant-flow" pump, which measures at full power: each is tuned on its own.
#define HELD_FLOW_TAU_S                   1.0f   // the filter of what the phase before held: as a mean over 2 s
#define HELD_FLOW_PRESSURE_MARGIN_BAR     0.5f   // that phase held its pressure if it ended at most this much under its setpoint...
#define HELD_FLOW_DEFAULT_ML_PER_S        2.2f   // ...else this flow of the pump (In) is held, whatever the puck lets through
#define HELD_FLOW_MIN_ML_PER_S            1.0f   // the lowest flow held: a puck measured before it opens (coffee #9 of 2026-12-29, 0.45 ml/s) would be held there to the end
#define HELD_FLOW_START_LEVEL             85     // %, the most the phase starts with (the reason of CONSTANT_FLOW_START_LEVEL)
// The level of the pump follows the measured pressure (% per bar), for the flow held In - Out only (decided by the user 2026-12-25): the
// puck opens, the pressure falls, the same level gives more water and the OPV takes less back, faster than the flow is corrected.
// SIMULATED on real coffees #3 and #4, NOT YET TRIED on the machine. It is a positive feedback (a falling level lowers the pressure
// further): it hunts at 5 in simulation, do not raise it without a new look.
#define HELD_FLOW_PERCENT_PER_BAR         3.0f

// ---------- The pump: SSR (pin PIN_PUMP_RELAY) after the dimmer (DimmerLink, I2C on D1 / D0), see drivers/PumpDimmer.h ----------
#define PUMP_LEVEL_FULL                   100    // the level of the pump when it runs without a limit (%)
// The levels of the pump in the phases of an extraction are not here: they are in the profiles (docs/profiles/*.json).
#define PUMP_START_LEVEL                  42     // % of the dimmer under which the pump does not pump: measured 2026-12-08 without pressure (docs/calibration/). The one floor of the pump, also of the flow limit (it was 45 here, a guess, until 2026-12-24)

// ---------- Regulation of the pressure (pump/PressureControl.h): PRESSURE pumps and pressure limits of the profiles ----------
// Tuned on the machine 2026-12-12, with the transducer: PRESSURE_KP and the two limits of the integral (PRESSURE_KI_START_MIN,
// PRESSURE_KI_RAMP_BAR_PER_S). The feedforward, PRESSURE_KI and PRESSURE_KD still have their first values, from a simulation (2026-12-06).
// The drive is 0..100 % of PUMP_START_LEVEL..100 % of the dimmer.
#define PRESSURE_FF_PERCENT_PER_BAR       6.0f   // drive for each bar of the setpoint (9 bar: 54 %), before any correction
#define PRESSURE_KP                       20.0f  // % of drive per bar of error (at 12 the ramp lagged 1.5 bar: journal #184 of 2026-12-12)
#define PRESSURE_KI                       10.0f  // % of drive per bar of error and per second
#define PRESSURE_KD                       1.0f   // % of drive per bar/s of the measured rate (damping)
#define PRESSURE_KI_START_MIN             20.0f  // the integral at the start of a phase is not below minus this (% of drive)
#define PRESSURE_KI_RAMP_BAR_PER_S        0.3f   // the integral waits while the setpoint moves faster than this (a ramp: journal #181)
#define PRESSURE_CONTROL_PERIOD_MS        50UL   // the level of the pump is computed this often...
#define PUMP_LEVEL_HOLD_MS                200UL  // ...and given to the dimmer at most this often (each write is read back 150 ms later)
// The pressure and flow targets of a phase are not judged in its first moment: the pressure of the boiler at rest (closed valve, hot
// water) or the start of the pump would end it at once
#define PROFILE_TARGET_SETTLE_MS          1000UL
#ifdef BOARD_XIAO_S3
#define DIMMER_STEP_MS                    6UL    // as below, and a transaction may wait 2.5 ms for its slot on the bus (xiao_s3/BusSchedule.h)
#else
#define DIMMER_STEP_MS                    3UL    // between two transactions of an operation (the module needs 2 ms before a read)
#endif
#define DIMMER_SET_WAIT_MS                150UL  // between the write of a level and its read back
#define DIMMER_LEVEL_TOLERANCE            2      // % between the level set and the one read back (50 reads back 49)
#define DIMMER_RETRY_MS                   100UL  // after a failed operation
#define DIMMER_SILENT_MS                  3000UL // no good operation for this long, and...
#define DIMMER_SILENT_MISSED              3      // ... this many failed in a row: silent, the pump is stopped
#define DIMMER_SILENT_RETRY_MS            1000UL // silent: the module is still asked, this often
#define DIMMER_CHECK_MS                   1000UL // the frequency of the mains and the level are read in turn this often
#define DIMMER_OFFLINE_MS                 3000UL // no good frequency for this long: the dimmer is not ready
#define DIMMER_RESET_EVERY_MS             10000UL// a module that answers 0 Hz (it started before the mains) is reset at most this often
#define DIMMER_RESET_WAIT_MS              3000UL // nothing is sent this long after a reset (the module restarts and measures the mains)

// ---------- Water level of the tank (I2C, see drivers/WaterLevel.h) ----------
#define WATER_LEVEL_PERIOD_MS             2000UL // between two measurements, at rest only
#define WATER_LEVEL_MEASURE_MS            200UL  // between the order of a measurement and the read of its distance (the maker's example; the sensor takes 120 ms at most, RCWL-9610 datasheet V3.0)
#define WATER_LEVEL_DETECT_TRIES          3      // measurements asked at the start before the sensor is taken as absent, for good
#define WATER_LEVEL_LOST                  3      // that many measurements in a row without a distance: the level is not known
#define WATER_LEVEL_MIN_MM                20     // the range of the sensor (2 to 450 cm): out of it, no echo
#define WATER_LEVEL_MAX_MM                4500
#define WATER_LEVEL_MEDIAN                5      // the distance is the median of that many: one bad echo, or two, change nothing (WaterLevel::measured())
#define WATER_LEVEL_STEP_PERCENT          1      // a change of the level this small is the tremble of the sensor, +-2 % (WaterLevel::percent())
// Two settings of the phone (Settings::tankFullMm, tankEmptyMm): their defaults, given by the user 2026-12-23 as approximate, and their
// limits, apart from each other so that "full" is always nearer than "empty".
#define WATER_LEVEL_FULL_MM               50     // from the sensor to the water, the tank full...
#define WATER_LEVEL_FULL_MIN_MM           20
#define WATER_LEVEL_FULL_MAX_MM           150
#define WATER_LEVEL_EMPTY_MM              250    // ...and at 0 %, with a margin: the tank is not quite empty
#define WATER_LEVEL_EMPTY_MIN_MM          160
#define WATER_LEVEL_EMPTY_MAX_MM          450

// ---------- Pressure transducer (PIN_PRESSURE, see drivers/PressureSensor.h) ----------
// G1/4, 5 V, 0.5 to 4.5 V for 0 to 12 bar, mounted between the pump and the boiler. It is fed by the same 5 V as the Nano (its 5V
// pin), which is also the reference of the ADC: the reading is a RATIO of the supply, so a change of the 5 V cancels out.
// A timer interrupt reads it PRESSURE_SAMPLE_HZ times a second, and every PRESSURE_WINDOW_SAMPLES readings (20 ms = one period
// of the 50 Hz mains, so the ripple of the vibration pump cancels out) their average goes to the Kalman filter.
// PRESSURE_SENSOR: the transducer is fitted. Without it nothing is read (no timer), the pressure stays 0 and the overpressure safety
// cannot act: an input left open "floats" and could read anything, even a false overpressure that would stop the machine until
// the reboot. Fit a 100 kOhm resistor from A7 to GND with the transducer: if its wire is cut, the input reads 0 V (a fault), not noise.
// (NO_PRESSURE_SENSOR is for the host test of the menu of a machine without the transducer, see test/run.sh)
#ifndef NO_PRESSURE_SENSOR
#define PRESSURE_SENSOR
#endif
#define PRESSURE_SAMPLE_HZ            1000      // readings per second (timer interrupt, platform/PressureAdcRenesas.cpp)
#define PRESSURE_WINDOW_SAMPLES       20        // readings averaged into one window: 20 ms
#define PRESSURE_FULL_SCALE_BAR       12.0f     // the pressure at the top of the span (1.2 MPa)
#define PRESSURE_ZERO_RATIO           0.100f    // the output at 0 bar, as a ratio of the 5 V: 0.5 V (nominal, until it is calibrated)
#define PRESSURE_SPAN_RATIO           0.800f    // from 0 to PRESSURE_FULL_SCALE_BAR: 0.5 to 4.5 V
#define PRESSURE_FAULT_LOW_RATIO      0.040f    // a window under 0.2 V: unplugged, a cut wire or a short to GND
#define PRESSURE_FAULT_HIGH_RATIO     0.960f    // over 4.8 V: a short to the 5 V
#define PRESSURE_FAULT_WINDOWS        5         // that many windows in a row (100 ms) make a fault of the sensor
// Overpressure (asked by the user 2026-12-06): the transducer is rated 12 bar and the pump can give much more. Over the range
// (PRESSURE_FAULT_HIGH_RATIO) while the pump runs counts too (PressureSensor::saturated()). That many windows in a
// row at or over PRESSURE_MAX_BAR (100 ms: a short peak is tolerated) stop the pump EVERYWHERE (extraction, MANUAL, flush, warm up,
// cooldown) with the error of the no-water safety (the drop blinks), but only a reboot clears it; it is written in the journal (OVERPRESSURE).
// The 20 ms windows are compared, not the filtered pressure (the filter overshoots the end of a ramp a little).
#define PRESSURE_MAX_BAR              12.0f     // the top of the range of the transducer (asked by the user 2026-12-11)
#define PRESSURE_MAX_WINDOWS          5         // (asked by the user 2026-12-23, 3 before: the machine locked during a cooldown)
// The Kalman filter (drivers/PressureFilter.h). RETUNED on the machine 2026-12-11 (asked by the user) from "c filter": against the closed
// valve the raw windows have only 8 mbar of noise (second differences), and the values of GaggiMate (R 0.01 / Q 0.5, kept at first as
// settings proven elsewhere) assume 100 mbar: 138 ms behind on the rise (0.3 bar of mean error), for nothing. Replaying the recorded
// rise through the filter gave, R 0.001 / Q 5: 26 ms behind (0.07 bar of mean error), 1 mbar of noise left (7 times less than the raw
// windows), the same overshoot (+0.01 bar). The leak stays 0.95: 0.98 overshoots by 0.06 to 0.2 bar at the end of the rise.
// Only measured against the OPV: the noise through a puck may be higher (then raise R first).
#define PRESSURE_KF_MEASUREMENT_NOISE 0.001f    // R (bar^2): (0.03 bar)^2, 4 times the noise measured (8 mbar), on purpose
#define PRESSURE_KF_ACCEL_NOISE       5.0f      // Q scale ((bar/s^2)^2): higher follows faster, lower smooths more
#define PRESSURE_KF_RATE_LEAK         0.95f     // pull of the rate back to 0, per 30 ms (scaled to the window): lower = less
                                                // overshoot after a ramp, but more lag during it

#define CALIBRATION_GAIN             0.75f     // 1 = a weighing replaces the loss, 0.75 = converges faster
#define CALIBRATION_MIN_ML           10
// Stop before the target. When the pump stops the water goes on for a moment (the pulses not yet counted, the water in
// the pipes and the pump slowing down): measured on 2026-11-19, 100 ml of In were followed by 2 to 3 ml more. The pump is
// stopped when the volume counted so far PLUS what is still to come reaches the target; what is still to come is the
// flow at that moment times a delay, STOP_DELAY_* seconds. The delay is LEARNED: after every extraction that ends in the main
// phase (but on its duration) the water that came after the stop (STOP_SETTLE_MS later) is compared with what was expected, and the delay moves
// STOP_DELAY_GAIN of the way toward the one that would have been right. It is saved (EEPROM) and used by the next extraction.
#define STOP_DELAY_DEFAULT_S         0.40f     // first value (2 ml at 5 ml/s), used while nothing was learned
#define STOP_DELAY_MAX_S             1.5f      // the delay is kept between 0 and this
// How far each extraction moves the delay, in tenths; a setting of the phone ("flowgain"): 10 = the last extraction decides alone,
// 0 = no learning
#define STOP_DELAY_GAIN_TENTHS       3
#define STOP_DELAY_GAIN              (STOP_DELAY_GAIN_TENTHS / 10.0f)
#define STOP_GAIN_MAX_TENTHS         10        // the highest of "flowgain" and "scalegain"
#define STOP_SETTLE_MS               2000UL    // how long after the stop the water that still comes is measured
#define STOP_LEARN_MIN_ML_PER_S      2.0f      // no learning from an extraction stopped under this flow (too noisy)
#define STOP_ANTICIPATION_MAX_ML     6.0f      // the pump never stops more than this before the target

// ---------- The scale (a Timemore Dot read by the phone app, which sends "w <grams>" on the serial line: volume/Scale.h) ----------
// An AUTO extraction started while the weight arrives is stopped on the WEIGHT in the cup (volume/ScaleVolume.h, 1 g = 1 ml of the
// target), the flow sensors still count beside it: if the weight stops coming (phone, Bluetooth) or drops (cup taken), the extraction
// goes on with them at once. The weight comes ~10 times a second and late (the filter of the scale, Bluetooth, the phone): the stop
// before the target is learned on the weight, with a delay of its own (it is longer than the one of the flow sensors).
#define SCALE_TIMEOUT_MS             600UL     // no weight for this long: the scale is not there (the Dot sends one every 100 ms)
#define SCALE_RATE_WINDOW_MS         1000UL    // the flow into the cup (g/s) is the slope of the weight over this time
#define SCALE_RATE_MIN_SPAN_MS       300UL     // fewer milliseconds of samples than this: no flow yet (0)
#define SCALE_EXTRAPOLATE_MAX_MS     150UL     // between two samples the weight goes on at that flow, for this long at most
#define SCALE_DROP_G                 5.0f      // the weight falls this far below the start: the cup was taken, the scale is left
// The cup being lifted: the weight falls through every value on its way down, so the last one under SCALE_DROP_G would become the result
// (journal #180, 2026-12-11: 7 g for a cup of 60 g). A weight this far under the highest of the last samples is not followed: the
// result stays that peak (ScaleVolume::update(); the samples kept are SCALE_LIFT_SAMPLES, about 1.6 s at 10 a second).
#define SCALE_LIFT_G                 3.0f
#define SCALE_LIFT_SAMPLES           16
// The cup moved on the scale during an extraction (ScaleVolume.h): the weight is left for the estimate of the flow sensors, then
// followed again once steady
#define SCALE_JUMP_G                 4.0f      // a rise of this much more than the water sent: a hand on the cup
#define SCALE_STABLE_G               1.0f      // steady: no step above this between two weights...
#define SCALE_STABLE_MS              1000UL    // ...for this long
#define SCALE_RECOVER_UNDER_G        2.0f      // followed again from the last good weight less this...
#define SCALE_RECOVER_TOL_G          4.0f      // ...to the estimate plus this
#define SCALE_DISTURB_MAX_MS         10000UL   // the cup off the scale, or no weight, this long: the flow sensors take over
#define SCALE_STOP_DELAY_DEFAULT_S   1.00f     // the first delay (the drops after the stop + the lag of the scale), then learned
#define SCALE_STOP_DELAY_MAX_S       4.0f
// What falls into the cup after the stop grows less than the flow: delay x REF x (flow / REF)^EXPONENT, so the delay is the one at REF. Fitted on 19
// weighed coffees of 0.6 to 4.3 g/s (exponent 0.60 to 0.64 when any one is left out): a delay the same at any flow ended the fast ones 2 g short
#define SCALE_STOP_FLOW_REF_G_PER_S  2.0f
#define SCALE_STOP_FLOW_EXPONENT     0.6f
// How far each weighed extraction moves the delay toward the one that would have been right (STOP_DELAY_GAIN_TENTHS for the flow sensors),
// in tenths; a setting of the phone ("scalegain"), 0 = the delay is not learned any more
#define SCALE_STOP_GAIN_TENTHS       5
#define SCALE_SETTLE_MS              5000UL    // the weight after the stop is measured this long (the last drops, the lag of the scale)
// A cap of 8 g (as GaggiMate) is too low: water tests of 2026-12-05 (journal #107 to #111, no coffee, about 5 g/s) ended 6 g over the
// target every time, with a delay learned up to 2 s that such a cap does not let act.
#define SCALE_ANTICIPATION_MAX_G     20.0f
#define SCALE_LEARN_MIN_G_PER_S      0.5f      // nothing is learned from a weaker flow into the cup
// Tare: the machine asks for it with the console line "TARE" (the ESP32 bridge or the phone app tares the scale). At the start button,
// when the scale is there and does not read about 0, the line is printed and the pump starts AT ONCE (asked by the user 2026-12-21:
// nothing falls into the cup for a while, the tare has the time to come). The zero of the cup is the weight at the start, and it is
// taken again when the tared weight arrives (ScaleVolume::expectTare()). Also a short push of the encoder at rest.
#define TARE_ZERO_G                  0.5f      // closer to 0 than this: already tared, no tare is asked at the start
#define TARE_WINDOW_MS               2000UL    // the tared weight is expected this long after the start; later, a weight that falls is the cup taken away
#define TARE_ARRIVED_G               1.0f      // the tared weight: within this of 0 (the scale reads 0 after its tare, plus the drops of a sample or two)
// The loss of the flow sensors is calibrated by the weight after every extraction stopped on the scale (no CAL to enter): it moves
// this part of the way toward the measured one (In - Out - weight), only when they differ by SCALE_CALIBRATION_MIN_ML at least
// (no write of the EEPROM for nothing). Gentler than CALIBRATION_GAIN: it happens on every cup, and the puck changes the loss.
#define SCALE_CALIBRATION_GAIN       0.30f
#define SCALE_CALIBRATION_MIN_ML     0.5f
// Pre-infusion: the puck is wetted at low pressure, then left to rest, before the full extraction.
//   PREINFUSION       pump ON  + valve open   (until the pre-infusion VOLUME has entered the boiler)
//   PREINFUSION_WAIT  pump OFF + valve open   (wait TIME, set on the screen)
//   RUNNING           pump ON  + valve open   (until the target volume is reached)
// The pre-infusion volume (0 to PREINFUSION_MAX_ML, or PREINFUSION_AUTO) and the wait time (0 to PREINFUSION_WAIT_MAX_SECONDS)
// are settings saved in EEPROM:
//   pre-infusion volume = 0: no pre-infusion at all (the wait is skipped too), shown "Off"
//   pre-infusion volume = PREINFUSION_AUTO: "Auto", until the puck resists (see PREINFUSION_AUTO_PRESSURE_BAR); at the timeout the extraction goes on without the wait
//   wait time = 0:           only the wait is skipped
// The pre-infusion volume is the water counted by the flow sensors (In - Out), not the volume
// in the cup. Safety: the pre-infusion ends after the duration of its phase in the profile even if the
// volume is not reached (flow sensor or pump problem).

// Manual extraction (the "Manual" and "Time" profiles): the pump on (valve open) until a push of the start button, or the
// duration of "Time".
// No target volume, no pre-infusion, no flush. The screen shows the water that stays in the system (In - Out,
// without the loss) and the elapsed time; they stay
// EXTRACTION_RESULT_DISPLAY_MS at the end, like an extraction without flush. The no-flow safety and
// the DURATION_MAX limit are active.

// No-flow safety: while the pump runs (PREINFUSION and RUNNING), the water that enters the boiler
// (In sensor alone) must increase by at least NO_FLOW_MIN_ML every NO_FLOW_TIMEOUT_MS. Otherwise
// the pump is stopped (AUTO / profile: the extraction pauses, the valve as it is, the drop blinks, and goes on at the push of the start
// button; MANUAL and the warm up end in ERROR_NO_WATER) (empty tank, pump or In sensor
// problem). Out is not used: with a choked puck the water comes back through the OPV (In - Out
// stops), but the tank is not empty. Not used during the flush.
// Keep NO_FLOW_MIN_ML well below the real flow x NO_FLOW_TIMEOUT_MS.
#define NO_FLOW_TIMEOUT_MS           5000UL
#define NO_FLOW_MIN_ML               2.0f
// A utility ("Clean", a blind basket) moves almost no water by design: while the pressure is at UTILITY_PRESSURE_BAR or more, no flow is not
// "no water". The same pressure says that the basket is there: a phase with the pump that ends under it ends the programme.
// 5 bar is about half way between the two cases: 9 bar held by a blind basket, and under 2 bar for water that goes out freely (what the
// pre-infusions show before the puck is full, PREINFUSION_AUTO_PRESSURE_BAR). Chosen by the assistant 2026-12-27, not measured yet.
#define UTILITY_PRESSURE_BAR         5.0f
// Where the pump of a utility runs with the valve closed ("Descale"), the water goes out by the steam wand, opened by hand: the same pressure says that
// it is closed, and the programme pauses long before the OPV and the overpressure lock.
//
// Without a pressure to trust, a utility works on the flow (the owner, 2027-01-02). The values are from the measurements of that day, cold:
// - the pump never runs over this level (%): against a closed way it gives 8.6 to 8.8 bar, under the opening of the OPV (at 65 % 10 bar). The overpressure
//   safety sees nothing then
#define UTILITY_BLIND_LEVEL          60
// - a phase that pumps may last this many times its duration, as the pump is slower: the first 10 s of "Clean" need about 20 (40 ml fill the grouphead and
//   press its air), the 900 ml of "Descale" about 450 s at 2 ml/s for 300
#define UTILITY_BLIND_STRETCH        3
// - the way out is closed (control/BlockedWay.h) when In - Out does not grow by BLOCKED_NET_ML in BLOCKED_MS, i.e. under 0.5 ml/s: between the -0.35 to 0
//   of a closed way and the 1.5 to 2 of one that fills or is open. 2 s are 8 counts of the flow sensors, and 1 ml about 12 pulses of In
#define BLOCKED_NET_ML               1.0f
#define BLOCKED_MS                   2000UL
//
// The programme of a utility ends in error this long (s) after the sum of the durations of its phases, in place of DURATION_MAX (blind: UTILITY_BLIND_STRETCH
// times both)
#define UTILITY_TIME_MARGIN_S        10
// "Descale" begins to wait for the start button ("Fill tank"): a push this soon was meant to pause the soak that has just ended, and it would start the
// rinse with the descaler that is still in the tank. It does nothing. The same when it begins to wait for the wand to be closed ("Close wand").
#define FILL_TANK_PUSH_IGNORED_MS    1500
// A flush with a utility chosen (none starts then: a backstop, SafetyRules::flushOnBasket()) stops when the pressure climbs this fast over UTILITY_PRESSURE_BAR: the blind basket is still in place, and the pump
// at full power would go up to the overpressure lock. The climb and not the pressure alone: the boiler side keeps the one of the programme
// that has just ended, and lets it go when the valve opens.
#define UTILITY_FLUSH_RISE_BAR_S     1.0f
// A pause for lack of water that nobody ends (the start button) ends the extraction in ERROR_NO_WATER after this long: the pump stays
// off, the valve closes, and the standby can come again (a paused extraction counts as activity and keeps the boiler hot). The same for the
// pause of a utility: the programme is over, without an error. Not for its phase that waits for the start button, nor for any
// pause of "Descale", which the machine is locked in (ExtractionController::descaling()).
#define NO_WATER_PAUSE_MAX_MS        300000UL   // 5 min
// After a no-flow error the drop icon blinks (DROP_BLINK_MS) until a push of the start button resets the error;
// a short or double push does nothing meanwhile.
//
// Flush and warm up are not part of an extraction: they are asked with the select button when nothing runs.
//   FLUSHING          pump ON  + valve open   (flush time, set on the screen; no volume, no safety on the water)
//   WARMING           pump ON  + valve open   (until the warm up volume, In - Out, has entered; the no-water safety applies)

// ---------- Watchdog ----------
// If loop() does not run for WATCHDOG_MS, the board resets itself: the pump, the valve and the heater relays are released
// (pins back to inputs) until the setup runs again.
// The watchdog of the R4 counts PCLKB (24 MHz) / prescaler up to a reload value, and the library rounds the time UP to the next of these
// steps: 4000 ms gave 8192 x 16384 = 5592 ms, the longest one. So it is written as it is. The next shorter step is 2796 ms. Over 5592
// the watchdog would not start at all: PlatformRenesas.cpp refuses to build.
#define WATCHDOG_MS        5592UL

// The cause of a start (storage/BootLog.h) is written to the data flash this long after it, not at once: a supply that fails again and
// again would erase the block of the profile values at every start.
#define BOOT_LOG_WRITE_DELAY_MS   30000UL

// ---------- Memory ----------
// The line STACK of the command p (platform/MemoryUse.h) ends with "LOW" when fewer bytes than this were never touched between the stack
// and the heap. A word on the console and nothing else: no stop, no reset. Why 2000: the deepest chain of calls with every interrupt
// nested is estimated at 3.6 KB of stack, 1.6 KB more than the 2008 B measured on the board (2026-12-24). Under 2000 that worst case
// has hardly any room left.
#define MEMORY_LOW_BYTES   2000
