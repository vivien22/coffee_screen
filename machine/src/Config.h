/*
  Config.h: every pin, limit, timing and tuning constant of the machine, in one place.
*/

#pragma once
#include <Arduino.h>

// ---------- Pins ----------
#define PIN_ENCODER_GA    3     // interrupt pins: D2 and D3 on Nano (Ga on D3, Gb on D2)
#define PIN_ENCODER_GB    2
#define PIN_TFT_CS        10
#define PIN_TFT_DC        7
#define PIN_TFT_RST       8
#define PIN_TFT_BL        9     // backlight
#define PIN_HEATER_RELAY  5
#define PIN_PUMP_RELAY    4
#define PIN_VALVE_RELAY   A3
#define PIN_MAX31865_CS   6
#define PIN_START_BUTTON  A0    // the start / stop button of the extraction (see "Start / stop button" below)
// The select button (momentary, to GND, internal pull-up): push = flush (at once), held LONG_PUSH_MS or double push = warm up the
// cup (a push stops either). Settings mode: a long push of the encoder enters and leaves it (SETTINGS_MODE_TIMEOUT_MS too); there a
// turn goes to the next / previous parameter (navigation) and the select button starts / validates the edit of the one shown
// (2026-12-08). Polled: no interrupt.
#define PIN_SELECT_BUTTON A5
// Flow sensors: they need an external interrupt. On the Nano R4, A1 is external interrupt channel 6 and A2 channel 7 (A0 has
// none; D2 / D3, the encoder, are channels 0 / 1; keep A4 free: it shares channel 1 with D3, and A5: it shares channel 2 with
// A3, the valve relay, a plain output).
#define PIN_FLOW_IN       A1
#define PIN_FLOW_OUT      A2
// Pressure transducer (G1/4, 5 V, 0.5 to 4.5 V for 0 to 1.2 MPa), see drivers/PressureSensor.h. A7 is an analog input without
// an external interrupt.
#define PIN_PRESSURE      A7
// Reserved, not read yet: an ultrasonic sensor (HC-SR04P) for the water level of the tank, in its one wire mode (Trig and Echo
// on the same pin). A4 gets no interrupt (see above): the echo will have to be timed by waiting for it, with a short timeout.
#define PIN_WATER_LEVEL   A4
// The two position switch of the steaming mode (see STEAM_SWITCH_DEBOUNCE_MS below). A6: free, and it leaves A4 / A5 (Wire) alone.
#define PIN_STEAM_SWITCH  A6
// D1 (SDA) and D0 (SCL): the hardware I2C of the pump dimmer (DimmerLink, see platform/DimmerBus.h, drivers/PumpDimmer.h and "The pump dimmer" in
// docs/DOCUMENTATION.md); the pump SSR (PIN_PUMP_RELAY) is after it, between its OUT and the pump

// ---------- CJMCU-111 rotary encoder ----------
#define ENCODER_STEP      1     // value change per detent
#define LONG_PUSH_MS      800   // a push held this long (ms) is a long push (reported before the release):
                                // warm up (select), settings mode (encoder)
#define DOUBLE_PUSH_MS    350   // max delay (ms) from the release of a push to the next one for a double push
// Filters of the push of the encoder (drivers/CJMCU111.cpp, asked by the user 2026-12-08: a turn stopped half way through a detent
// looked like a push):
// - a push whose press starts less than ENCODER_PUSH_AFTER_TURN_MS after the last counted detent (a turn step) is rejected;
// - a push is cancelled when Gb moves (any edge) between the press and the release, or within ENCODER_PUSH_GB_QUIET_MS after the
//   release: the push is only reported once Gb has stayed still that long after the release (a push is reported that much later).
// The long push (LONG_PUSH_MS) is not concerned by the first rule: holding 0.8 s is deliberate.
#define ENCODER_PUSH_AFTER_TURN_MS 300
#define ENCODER_PUSH_GB_QUIET_MS   100
// Settings mode (asked by the user 2026-12-08): the progress arc fills from 0 to full over LONG_PUSH_MS while the encoder is held (to
// enter or to leave the mode), shown only after ENCODER_HOLD_ARC_AFTER_MS of hold so that a brush does not flash it; nothing running only.
#define ENCODER_HOLD_ARC_AFTER_MS  150
// In the navigation of the settings mode, the parameters of a quick turn are selected at once but only the one finally reached is
// drawn (and faded in): it is drawn once the turning has paused this long (ms). 0 or no fades: every parameter is drawn at once.
#define NAVIGATION_SETTLE_MS       70
// The duration of the "Time" profile (s), set in the settings mode; its default is the one of docs/profiles/time.json
#define TIME_MIN_SECONDS         1
#define TIME_MAX_SECONDS         120      // as DURATION_MAX; from 100 s the digits are small (three large ones do not fit)
#define SETTINGS_MODE_TIMEOUT_MS 5000UL    // the settings mode is left after this long without any action (30 s before 2026-12-07)

// ---------- Start / stop button ----------
// A push button between PIN_START_BUTTON and GND (the internal pull-up is used: no resistor) that only starts and stops the
// extraction. Nothing running: whatever was being set is kept (saved), the volume is selected again and an extraction starts.
// During an extraction: it ends it (it also stops the flush or the warm up). A push held longer does nothing more.
// After a no-water error a push clears the error (nothing is started); in standby the first push only wakes the machine.
#define START_BUTTON_DEBOUNCE_MS  30UL   // the level has to stay this long (ms) to count

// ---------- Parameters (limits and defaults of the settings) ----------
#define VALUE_MIN            0
#define TEMPERATURE_MAX      150     // up to the steaming temperature (140-145 degrees C): set by hand when needed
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
#define STEAM_SWITCH_DEBOUNCE_MS      30UL   // the level has to stay this long (ms) to count
#define DEFAULT_STEAMING_TEMPERATURE  135    // used when the EEPROM has never been written
#define STEAM_SETPOINT_SHOW_MS        2000UL
// The profile screen (a turn of the encoder at rest) stays this long after the last turn, then the usual screen comes back
#define PROFILE_NAME_SHOW_MS          2500UL   // the profile screen stays this long after the last turn (5 s until 2026-12-07)

// ---------- The calibration of the pressure regulation (pump/PressureCalibration.h, console line "c <step>", 2026-12-06) ----------
#define PRESSURE_CAL_STOP_BAR         11.5f    // (10.5 until 2026-12-11) the pump stops here: the overpressure safety (PRESSURE_MAX_BAR) would lock the machine until a reboot
#define PRESSURE_CAL_OPV_MAX_MS       20000UL  // the OPV step gives up without a plateau
#define PRESSURE_CAL_PLATEAU_BAR      0.1f     // the OPV plateau: the peak grows by less than this...
#define PRESSURE_CAL_PLATEAU_MS       2000UL   // ...for this long
// "c filter" (2026-12-11): the valve CLOSED (the pressure climbs to the OPV and stays), every window of the transducer recorded raw and
// filtered; the end of the record (the last PRESSURE_CAL_FILTER_WINDOW_MS) gives the noise of both and the slope, the rise gives the lag
#define PRESSURE_CAL_FILTER_LEVEL     80       // the pump level (less than 100 %: a smaller overshoot at the OPV)
#define PRESSURE_CAL_FILTER_MS        6000UL   // recorded from the start of the pump
#define PRESSURE_CAL_FILTER_WINDOW_MS 1500UL   // the end of the record that is judged
#define PRESSURE_CAL_NO_WATER_MS      3000UL   // no pulse of In this long at a level that pumps: stopped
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
// the heater is off here and the boiler is hotter): first guesses that work on the machine; the serial trace of the cooldown helps to tune them.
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
// Pre-infusion: volume (ml) and wait time (seconds). 0 skips the matching step (see docs/DOCUMENTATION.md, "Extraction phases").
// The setting of the pre-infusion: 0 = "Off" (none), 1 to PREINFUSION_MAX_ML = the volume (ml), PREINFUSION_AUTO = "Auto" (it ends
// when the puck resists, see below). The encoder goes Off, Auto, 1 ml, 2 ml... (ParameterEditor.cpp): Auto is stored above the
// volumes so that a volume keeps its value.
#define PREINFUSION_MAX_ML                50
#define PREINFUSION_AUTO                  (PREINFUSION_MAX_ML + 1)
#define PREINFUSION_WAIT_MAX_SECONDS      30   // 9 until 2026-12-08 (a long "bloom", asked by the user)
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
// only the bytes that changed are written, so the EEPROM wears only when a value really changes):
//   - the validation of a parameter in the settings mode,
//   - the start of an extraction (the volume that was edited is validated).
// A temperature setpoint is applied to the heater at the same moments.

// ---------- Temperature offset and standby ----------
// On this coffee machine (Ascaso Steel Uno Pro) the temperature of the boiler probe is higher than the temperature
// of the water at the grouphead. The setpoint and the temperature shown are the temperature of the
// water at the grouphead: the heater regulates the probe at setpoint + TEMPERATURE_OFFSET and the screen shows
// probe - TEMPERATURE_OFFSET (degrees C). Set it to 0 if your probe reads the same as the water at the grouphead.
#define TEMPERATURE_OFFSET   5
// The offset, the standby, the steaming timeout and the level of the pump in the pre-infusion can be changed from the phone
// (settings/RemoteSettings.h): TEMPERATURE_OFFSET, STANDBY_MINUTES and STEAM_TIMEOUT_MINUTES are then only the defaults.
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

// "Auto" pre-infusion (asked by the user 2026-12-05): the pump runs until the puck resists. While the puck is not full the water goes
// freely into it (flow In high, nothing through the OPV); once it resists, the pressure rises to the OPV, which opens: the flow In
// drops and the flow Out appears (In + Out stays about the same). Both show in the flow of the water that stays (In - Out), which
// drops twice as fast as In alone: the pre-infusion ends when that flow falls under PREINFUSION_AUTO_DROP_PERCENT of the highest
// flow seen in the phase, for PREINFUSION_AUTO_CONFIRM_MS (the sensors give a new flow every FLOW_UPDATE_MS). The first
// PREINFUSION_AUTO_SETTLE_MS are not judged (the pump starts). It only works if the pressure reaches the one of the OPV (a pump level
// in the pre-infusion too low never makes it open); later a pressure transducer (PIN_PRESSURE) will judge it instead. First guesses,
// to tune on the machine with the curves of the journal.
#define PREINFUSION_AUTO_SETTLE_MS            2000UL
#define PREINFUSION_AUTO_DROP_PERCENT         80      // 60 until 2026-12-09 (the end of the pre-infusion was often not detected)
#define PREINFUSION_AUTO_CONFIRM_MS           300UL   // 500 until 2026-12-09
#define PREINFUSION_AUTO_MIN_PEAK_ML_PER_S    1.0f    // a lower highest flow is not judged (the pump hardly runs)

// Standby: after STANDBY_MINUTES without any action (encoder turn or push, extraction) the heater is switched
// off and the welcome picture replaces the screen (nothing changes on the screen if WELCOME_MS is 0). Any action wakes
// the machine up (that first action is ignored) and the screen comes back. Nothing is saved:
// after a reboot the machine is awake. 0 = no standby.
#define STANDBY_MINUTES      30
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

// ---------- Heater ----------
// The power comes from a model of the boiler (boiler/BoilerControl.h): its gains and the values of the boiler (power, losses, inlet water)
// are in boiler/BoilerModel.h, generated by tools/mpc/export_firmware.py.
#define HEATER_WINDOW_MS     1000      // the relay is on for a part of each window
#define HEATER_MAX_LATE_MS   2000UL    // a loop blocked longer than this: the model starts again from the probe
// No heat with the probe more than this over the setpoint, whatever the model asks (asked by the user 2026-12-14; before, only a probe over
// VALID_TEMPERATURE_MAX stopped it). No message; the heat comes back under it. It protects neither from a relay that sticks nor from a
// probe that came loose and reads too low.
#define HEATER_OVERHEAT_C    10.0f
// The steaming mode: full power as soon as the temperature is STEAM_FULL_POWER_BELOW under the setpoint (the steam drawn makes it drop
// ~12 C in a few seconds, measured 2026-11-26); the model goes on and takes over above it
#define STEAM_FULL_POWER_BELOW  1.0f

// The heat meant for the water stops this long before the water (coffee/WaterEnd.h, tools/mpc/README.md): simulated, the overshoot after a
// coffee goes from 1.6 to 0.4 C, and an end predicted 3 s too early or too late hardly changes it
#define WATER_END_S          6.0f
#define WARM_END_S           3.0f      // the same for the warm up of the cup: longer only makes the drop larger (simulated)
#define WATER_END_BACK_S     2.0f      // once stopped, it comes back only if this much more than that is left
#define WATER_END_RATE_TAU_S 2.0f      // smoothing of the flow into the cup
#define WATER_END_MIN_RATE   0.3f      // ml/s: under it the end is not predicted

// ---------- Flow sensors ----------
// Calibration, in pulses per millilitre. In: water entering the boiler. Out: return of the OPV valve.
// In: weighed on 2026-12-02 (cold water, no boiler, 10 runs, 1029 ml), docs/calibration/weighed_2026-12-02.csv. It was 12.56 before
// (25 runs measured at the output of the machine, docs/calibration/in_flow_sensor.csv).
// Out: the Digmesa Nano Brass 1.2 mm without divider (since 2026-12-02), just before the OPV valve, weighed the same day.
// See docs/DOCUMENTATION.md, "Calibration of the flow sensors".
#define FLOW_K_FACTOR_IN             11.81f
#define FLOW_K_FACTOR_OUT            30.68f
// Defined: the Out sensor is connected and works. Commented out (2026-11-26: the sensor melted, steam came back through the OPV return):
// the input is not read at all, and the water the OPV sends back to the tank is ESTIMATED from the drop of the flow In (see "Without
// the Out sensor" in docs/DOCUMENTATION.md); the cooldown of the boiler does not need it.
#define FLOW_OUT_SENSOR
// The estimate (coffee/OutEstimate.h): Out = GAIN x (FREE_FLOW - flow In), while the pump runs at full power in RUNNING or MANUAL (no
// flow limit), from OUT_ESTIMATE_SETTLE_MS after the start of the phase. Fitted on extraction #2 of the journal (2026-11-26): over the
// part where it applies, 35.2 ml estimated, 35.0 measured. Not used with the Out sensor.
#define OUT_ESTIMATE_FREE_FLOW       5.48f     // ml/s: the flow In of the pump that nothing holds back (5.15 with the old In factor 12.56)
#define OUT_ESTIMATE_GAIN            1.10f
#define OUT_ESTIMATE_WINDOW_MS       2000UL    // the flow In is taken over this window
#define OUT_ESTIMATE_SETTLE_MS       3000UL    // the pump that starts gives a low flow that is not the pressure: not before
#define OUT_ESTIMATE_MIN_FLOW        1.0f      // ml/s: under it the pump does not really run (its stop, no water)
#define FLOW_UPDATE_MS               250UL     // period of the volume / flow rate computation
// The curve of the flow In and Out of each AUTO extraction, kept in the journal (see settings/Journal.h, coffee/FlowRecorder.h): one sample
// every CURVE_SAMPLE_MS (twice the period of the sensors: the pulses of In are 0.08 ml each, so a sample is good to 0.2 ml/s), up to
// CURVE_SAMPLES of them (90 s: an extraction lasts 40 to 50 s with its pre-infusion; a longer one is recorded up to 90 s).
#define CURVE_SAMPLE_MS              500UL
#define CURVE_SAMPLES                180
// 0 = the curve stops with the extraction, once its values are final (a few seconds after the stop of the pump).
// 1 = made for the model of the boiler: it goes on up to CURVE_SAMPLES (90 s), to record how the temperature comes back; a flush
// made meanwhile is in it. That curve is written when it is full, or at the next start; a machine switched off before loses it
// (not the line).
#ifndef JOURNAL_CURVE_TAIL            // (the host tests set it)
#define JOURNAL_CURVE_TAIL           0
#endif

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

// Without the scale, once the pressure shows that the group and the puck are full, the water is counted from that point (2026-12-13).
// What enters before changes from one extraction to the next (In - Out - weight from 37 to 55 ml on journal #180, #189..#192); counted
// from 1 bar it is 3 to 7 ml above the weight on the same five. So the loss above is only used while (or if) the pressure never got
// there; from there on it is a small one of its own, per profile, corrected by the scale and by CAL like the other.
#define PUCK_FULL_BAR                1.0f      // the pressure that says the puck is full...
#define PUCK_FULL_HOLD_MS            500UL     // ...held this long (a spike of the pump that starts is not it)
#define PUCK_FULL_MIN_ML             20.0f     // ...and not before this much water (In - Out): no puck is full earlier
#define PUCK_SHOW_MIN_ML             65.0f     // until the puck is full or this much water, the cup stays at 0 (no number that falls back)
#define DEFAULT_BAR_LOSS_ML          4.4f      // the loss counted from there, until it has been corrected (mean of the five above)
#define BAR_LOSS_MAX_ML              25.0f

// The first drop (coffee/FirstDrop.h, 2026-12-19): from 1 bar, a learned delay; the water of that interval corrects the count from 1 bar.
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
#define FLOW_LIMIT_WINDOW_MS              1000UL // the flow In is measured this often, and the level of the pump corrected
#define FLOW_LIMIT_START_LEVEL            60     // level of the pump (%) at the start of RUNNING, before the first measure (to tune)
#define FLOW_LIMIT_MIN_LEVEL              42     // the lowest level the limit uses (%): measured 2026-12-08, nothing up to 40 %, 0.14 ml/s at 42, 0.93 at 44
#define FLOW_LIMIT_GAIN                   5.0f   // correction of the level per window: % per ml/s of difference with the limit
// The "Constant Flow" profile (asked by the user 2026-12-08, FIRST GUESSES, to try on the machine): its extraction starts with the pump at
// 100 %, the flow In - Out is measured once the puck has settled, and that flow is then a ceiling (FlowLimit on In - Out, the gain above)
#define CONSTANT_FLOW_SETTLE_MS           3000UL // full pump before the measure: the puck is pressed and the flow steadies
#define CONSTANT_FLOW_MEASURE_MS          2000UL // the flow In - Out is averaged over this time (8 updates of the flow sensors)
// Once measured, the pump goes straight to this level, then the limit takes over (journal #148 / #149 of 2026-12-08: from 100 % the limit
// needed 5 to 7 s to get down to about 85 %, above which the level hardly changes the flow: In - Out rose 35 % over the measured flow)
#define CONSTANT_FLOW_START_LEVEL         85     // % (to tune)

// ---------- The pump: SSR (pin PIN_PUMP_RELAY) after the dimmer (DimmerLink, I2C on D1 / D0), see drivers/PumpDimmer.h ----------
#define PUMP_LEVEL_FULL                   100    // the level of the pump when it runs without a limit (%)
// The levels of the pump in the phases of an extraction are not here: they are in the profiles (docs/profiles/*.json).
#define PUMP_START_LEVEL                  45     // % of the dimmer under which the pump does not pump (measured 2026-12-08 without pressure: it starts at 42 %, docs/calibration/)

// ---------- Regulation of the pressure (pump/PressureControl.h): PRESSURE pumps and pressure limits of the profiles ----------
// FIRST GUESSES, no transducer yet (2026-12-06): the calibration wizard is meant to measure them. The drive is 0..100 % of
// PUMP_START_LEVEL..100 % of the dimmer.
#define PRESSURE_FF_PERCENT_PER_BAR       6.0f   // drive for each bar of the setpoint (9 bar: 54 %), before any correction
#define PRESSURE_KP                       20.0f  // % of drive per bar of error (12 until 2026-12-12: the ramp lagged 1.5 bar, journal #184)
#define PRESSURE_KI                       10.0f  // % of drive per bar of error and per second
#define PRESSURE_KD                       1.0f   // % of drive per bar/s of the measured rate (damping)
#define PRESSURE_KI_START_MIN             20.0f  // the integral at the start of a phase is not below minus this (% of drive)
#define PRESSURE_KI_RAMP_BAR_PER_S        0.3f   // the integral waits while the setpoint moves faster than this (a ramp: journal #181)
#define PRESSURE_CONTROL_PERIOD_MS        50UL   // the level of the pump is computed this often...
#define PUMP_LEVEL_HOLD_MS                200UL  // ...and given to the dimmer at most this often (each write is read back 150 ms later)
// The pressure and flow targets of a phase are not judged in its first moment: the pressure of the boiler at rest (closed valve, hot
// water) or the start of the pump would end it at once
#define PROFILE_TARGET_SETTLE_MS          1000UL
#define DIMMER_STEP_MS                    3UL    // between two transactions of an operation (the module needs 2 ms before a read)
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
// (PRESSURE_FAULT_HIGH_RATIO) while the pump runs counts too (PressureSensor::saturated(), 2026-12-11). That many windows in a
// row at or over PRESSURE_MAX_BAR (60 ms: not a single spike) stop the pump EVERYWHERE (extraction, MANUAL, flush, warm up, cooldown)
// with the error of the no-water safety (the drop blinks), but only a reboot clears it; it is written in the journal (OVERPRESSURE).
// The 20 ms windows are compared, not the filtered pressure (the filter overshoots the end of a ramp a little).
#define PRESSURE_MAX_BAR              12.0f     // the top of the range of the transducer (asked by the user 2026-12-11; 11 before)
#define PRESSURE_MAX_WINDOWS          3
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
// phase the water that came after the stop (STOP_SETTLE_MS later) is compared with what was expected, and the delay moves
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

// ---------- The scale (a Timemore Dot read by the phone app, which sends "w <grams>" on the serial line: coffee/Scale.h) ----------
// An AUTO extraction started while the weight arrives is stopped on the WEIGHT in the cup (coffee/ScaleVolume.h, 1 g = 1 ml of the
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
// How far each weighed extraction moves the delay toward the one that would have been right (STOP_DELAY_GAIN_TENTHS for the flow sensors),
// in tenths; a setting of the phone ("scalegain"), 0 = the delay is not learned any more
#define SCALE_STOP_GAIN_TENTHS       5
#define SCALE_SETTLE_MS              5000UL    // the weight after the stop is measured this long (the last drops, the lag of the scale)
// 8 g at first (as GaggiMate): too low. Water tests of 2026-12-05 (journal #107 to #111, no coffee, about 5 g/s): 6 g over the target
// every time, with the delay learned up to 2 s that this cap did not let act.
#define SCALE_ANTICIPATION_MAX_G     20.0f
#define SCALE_LEARN_MIN_G_PER_S      0.5f      // nothing is learned from a weaker flow into the cup
// Tare (asked by the user 2026-12-08): the machine asks for it with the console line "TARE" (the ESP32 bridge or the phone app tares the
// scale). At the start button, when the scale is there and does not read about 0, the pump waits for the tared weight: a tare that came
// after the start would look like the cup taken away (SCALE_DROP_G). Also a short push of the encoder at rest.
#define TARE_ZERO_G                  0.5f      // closer to 0 than this: already tared, the extraction starts at once
#define TARE_WAIT_MAX_MS             2000UL    // no tared weight by then: the extraction starts anyway (its zero is the weight at the start)
// The screen shows the weight of the scale instead of the volume while weights arrive (a scale display). A gap this long ends it;
// a turn of the target shows the target this long.
#define WEIGHT_DISPLAY_TIMEOUT_MS    2000UL
#define SCALE_BATTERY_SHOW_MS        1000UL    // the battery of the scale, shown in place of the weight when it connects or goes
#define WEIGHT_TARGET_SHOW_MS        2000UL
// The loss of the flow sensors is calibrated by the weight after every extraction stopped on the scale (no CAL to enter): it moves
// this part of the way toward the measured one (In - Out - weight), only when they differ by SCALE_CALIBRATION_MIN_ML at least
// (no write of the EEPROM for nothing). Gentler than CALIBRATION_GAIN: it happens on every cup, and the puck changes the loss.
#define SCALE_CALIBRATION_GAIN       0.30f
#define SCALE_CALIBRATION_MIN_ML     0.5f
#define EXTRACTION_RESULT_DISPLAY_MS 30000UL   // the volume and duration of an extraction (end of the flush if any) stay on the screen
                                               // this long, then the screen shows the target volume and 0 s again

// Pre-infusion: the puck is wetted at low pressure, then left to rest, before the full extraction.
//   PREINFUSION       pump ON  + valve open   (until the pre-infusion VOLUME has entered the boiler)
//   PREINFUSION_WAIT  pump OFF + valve open   (wait TIME, set on the screen)
//   RUNNING           pump ON  + valve open   (until the target volume is reached)
// The pre-infusion volume (0 to PREINFUSION_MAX_ML, or PREINFUSION_AUTO) and the wait time (0 to PREINFUSION_WAIT_MAX_SECONDS)
// are settings saved in EEPROM:
//   pre-infusion volume = 0: no pre-infusion at all (the wait is skipped too), shown "Off"
//   pre-infusion volume = PREINFUSION_AUTO: "Auto", until the puck resists (see PREINFUSION_AUTO_DROP_PERCENT); at the timeout the extraction goes on without the wait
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
// A pause for lack of water that nobody ends (the start button) ends the extraction in ERROR_NO_WATER after this long: the pump stays
// off, the valve closes, and the standby can come again (a paused extraction counts as activity and keeps the boiler hot).
#define NO_WATER_PAUSE_MAX_MS        300000UL   // 5 min
// After a no-flow error the drop icon blinks (DROP_BLINK_MS) until a push of the start button resets the error;
// a short or double push does nothing meanwhile.
//
// Flush and warm up are not part of an extraction: they are asked with the select button when nothing runs.
//   FLUSHING          pump ON  + valve open   (flush time, set on the screen; no volume, no safety on the water)
//   WARMING           pump ON  + valve open   (until the warm up volume, In - Out, has entered; the no-water safety applies)

#define MAX_PRESS_TIME_AGE_MS        5000UL    // older push timestamps are ignored (timer starts "now")

// ---------- Watchdog ----------
// If loop() does not run for WATCHDOG_MS, the board resets itself: the pump, the valve and the heater relays are released
// (pins back to inputs) until the setup runs again. Comment the line out to disable it.
// The watchdog of the R4 counts PCLKB (24 MHz) / prescaler up to a reload value, and the library rounds the time UP to the next of these
// steps: 4000 ms gave 8192 x 16384 = 5592 ms, the longest one. So it is written as it is. The next shorter step is 2796 ms. Over 5592
// the watchdog would not start at all: PlatformRenesas.cpp refuses to build.
#define WATCHDOG_MS        5592UL

// The cause of a start (settings/BootLog.h) is written to the data flash this long after it, not at once: a supply that fails again and
// again would erase the block of the profile values at every start.
#define BOOT_LOG_WRITE_DELAY_MS   30000UL

// ---------- Screen ----------
// The welcome picture (a cup of coffee) stays on the screen this long at start-up (ms); 0 = none, and its data
// (about 1.2 KB of flash, its use in the standby included) is then not in the flash.
#define WELCOME_MS               2000UL

// ---------- Rolling digits ----------
// During an extraction the digits of the volume and of the duration that change roll: the old one leaves upward while the new one comes
// up from below, in ROLL_VOLUME_MS (the volume goes up by about 5 ml/s) and ROLL_DURATION_MS (the seconds); ease-out. A frame is drawn
// at most every ROLL_FRAME_MS (the main loop goes on meanwhile). 0 as a duration: the digits are replaced at once (the tests of the logic
// of the screen, which look at what is drawn after each update(), are built with 0: test/run.sh).
// The volume does not roll (asked by the user, 2026-11-24): its digits are replaced at once; only the seconds roll.
#ifndef ROLL_VOLUME_MS
#define ROLL_VOLUME_MS           0UL
#endif
#ifndef ROLL_DURATION_MS
#define ROLL_DURATION_MS         260UL
#endif
// Progress arc (AUTO extraction, a ring along the edge of the screen, see Layout.h): its number of steps (1.5 degree each, at most 255), and at most
// ARC_SEGMENTS_PER_UPDATE of them drawn by one update() (the loop goes on between two)
#define ARC_SEGMENTS             240
#define ARC_SEGMENTS_PER_UPDATE  12
// The arc does not stop during the wait of the pre-infusion (no water flows then): it goes on as if the water kept coming at this rate (ml/s, about
// the flow of the pump), so the whole circle is made of the target, the loss and the seconds of the wait at that rate
#define ARC_WAIT_ML_PER_S        4.0f
#define ROLL_FRAME_MS            30UL

// ---------- Change of parameter and of mode ----------
// Another parameter is selected (settings mode): the row (temperature, volume or duration) whose look changes (size of
// the digits, tag, unit) fades out in FADE_OUT_MS (the text goes from 100 % to 0 % of its brightness), then the
// new look fades in in FADE_IN_MS (FADE_IN_START_PERCENT to 100 %, ease-out), each at its own size and place: no zoom, the old and the new looks are never drawn
// together. The same two durations for all the fades. The rows that do not change are not touched. When the selection goes to another row
// (temperature, volume or duration, not a sub-parameter of the same row), the row of the parameter that was selected goes back to its normal size
// at once, without a fade. A frame is drawn at most every FADE_FRAME_MS. 0 and 0: the rows change at once (the tests of the logic of the screen
// are built so: test/run.sh).
#ifndef FADE_OUT_MS
#define FADE_OUT_MS              60UL
#endif
#ifndef FADE_IN_MS
#define FADE_IN_MS               550UL
#endif
// The fade out goes down to 0 % of the brightness; the fade in starts from FADE_IN_START_PERCENT of it (the new look appears at once, already
// visible, then comes up to 100 %).
#ifndef FADE_IN_START_PERCENT
#define FADE_IN_START_PERCENT    20UL
#endif
#define FADE_FRAME_MS            30UL

// ---------- Backlight fades (big changes of the screen) ----------
// Entering and leaving the steaming mode and the standby: the backlight (PWM, perceptual curve, see setBacklight()) fades out in BACKLIGHT_FADE_OUT_MS,
// the new screen is drawn in the dark, then the backlight fades in in BACKLIGHT_FADE_IN_MS. Run by ScreenController::update(), no delay().
// 0 and 0: the new screen is drawn at once (the tests of the logic of the screen are built so: test/run.sh).
#ifndef BACKLIGHT_FADE_OUT_MS
#define BACKLIGHT_FADE_OUT_MS    150UL
#endif
#ifndef BACKLIGHT_FADE_IN_MS
#define BACKLIGHT_FADE_IN_MS     250UL
#endif
// The profile screen (a turn of the encoder at rest, asked by the user 2026-12-06): the same fade of the backlight, faster. Without the
// backlight fades (the tests of the logic) none either.
#ifndef PROFILE_FADE_OUT_MS
#define PROFILE_FADE_OUT_MS      (BACKLIGHT_FADE_OUT_MS > 0 ? 80UL : 0UL)
#endif
#ifndef PROFILE_FADE_IN_MS
#define PROFILE_FADE_IN_MS       (BACKLIGHT_FADE_IN_MS > 0 ? 150UL : 0UL)
#endif

// ---------- Screen refresh ----------
#define TEMPERATURE_DISPLAY_MS   500UL     // max refresh rate of the live temperature
// The blinking of the row being set in the settings mode (asked by the user 2026-12-07: half of the time shown, half hidden, with fades):
// shown, fade out, hidden, fade in, 1.2 s in all. The ring of the settings mode follows the same cycle (asked 2026-12-08). No fade where the fades of the rows are switched off (tests of the logic).
#define SETTINGS_BLINK_ON_MS     450UL     // the row is shown at full brightness this long...
#define SETTINGS_BLINK_OFF_MS    450UL     // ...and hidden this long
#ifndef SETTINGS_BLINK_FADE_MS
#define SETTINGS_BLINK_FADE_MS   (FADE_OUT_MS + FADE_IN_MS > 0 ? 150UL : 0UL)   // each of the fade out and the fade in
#endif
// The horizontal roll of the number on the profile screen (asked the same day)
#ifndef PROFILE_ROLL_MS
#define PROFILE_ROLL_MS          (FADE_OUT_MS + FADE_IN_MS > 0 ? 180UL : 0UL)
#endif
#define PROFILE_ROLL_FRAME_MS     15UL
// While the profiles scroll only the numbers move (the name stays): it gives way to the one of the chosen profile this long after the last turn
#ifndef PROFILE_NAME_DELAY_MS
#define PROFILE_NAME_DELAY_MS    (FADE_OUT_MS + FADE_IN_MS > 0 ? 100UL : 0UL)
#endif
#define PRESSURE_DISPLAY_MS      200UL     // max refresh rate of the pressure (its tenths move fast while the pump regulates)
#define FLUSH_BLINK_MS           600UL     // the "FLUSH" tag is alternately shown and hidden this long during FLUSHING
#define DROP_BLINK_MS            600UL     // the drop icon is alternately shown and hidden this long after a no-flow error
