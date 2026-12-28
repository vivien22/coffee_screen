/*
  UiConfig.h: the interface: the gestures (encoder, buttons, switch), how long things stay on the screen and the timings of the
  animations. The positions on the screen are in display/Layout.h. Included by Config.h.
*/

#pragma once

// ---------- CJMCU-111 rotary encoder ----------
#define ENCODER_STEP      1     // value change per detent
#define GESTURE_TURN_MAX  20    // detents of one console line "g turn <n>", made one per pass
#define LONG_PUSH_MS      800   // a push held this long (ms) is a long push (reported before the release):
                                // warm up (select), settings mode (encoder)
#define DOUBLE_PUSH_MS    350   // max delay (ms) from the release of a push to the next one for a double push
// Filters of the push of the encoder (drivers/CJMCU111.cpp, asked by the user 2026-12-08: a turn stopped half way through a detent
// looked like a push):
// - a push whose press starts less than ENCODER_PUSH_AFTER_TURN_MS after the last counted detent (a turn step) is rejected;
// - a push is cancelled when Gb moves (any edge) between the press and the release, or within ENCODER_PUSH_GB_QUIET_MS after the
//   release: the push is only reported once Gb has stayed still that long after the release (a push is reported that much later).
// The hold (its arc, and the long push) follows both, looked at before the press (asked by the user 2026-12-23): a press that starts
// less than ENCODER_PUSH_AFTER_TURN_MS after a detent, or less than ENCODER_PUSH_GB_QUIET_MS after a move of Gb, is no hold until its
// release.
#define ENCODER_PUSH_AFTER_TURN_MS 300
#define ENCODER_PUSH_GB_QUIET_MS   100
// Settings mode (asked by the user 2026-12-08): the progress arc fills while the encoder is held (to enter or to leave the mode). It
// appears empty after ENCODER_HOLD_ARC_AFTER_MS of hold, so that a brush does not flash it, and is full at LONG_PUSH_MS; nothing running only.
#define ENCODER_HOLD_ARC_AFTER_MS  150
// In the navigation of the settings mode, the parameters of a quick turn are selected at once but only the one finally reached is
// drawn: its row starts to fade in once the turning has paused this long (ms). 0 or no fades: every parameter is drawn at once.
#define NAVIGATION_SETTLE_MS       70
#define SETTINGS_MODE_TIMEOUT_MS 5000UL    // the settings mode is left after this long without any action
// In that navigation the select button held this long puts the settings of the chosen profile back to their defaults (asked by the user
// 2026-12-27). The ring fills meanwhile; once it has begun to, letting go does nothing at all: no edit starts.
#define SETTINGS_RESET_HOLD_MS      3000UL
#define SETTINGS_RESET_ARC_AFTER_MS 400UL   // longer than the one of the encoder: a push that is only a little slow must still start its edit

// ---------- Start / stop button ----------
// A push button between PIN_START_BUTTON and GND (the internal pull-up is used: no resistor) that only starts and stops the
// extraction. Nothing running: whatever was being set is kept (saved), the volume is selected again and an extraction starts.
// During an extraction: it ends it (it also stops the flush or the warm up). A push held longer does nothing more.
// After a no-water error a push clears the error (nothing is started); in standby the first push only wakes the machine.
// The debounce is the one of the select button too (both are a PushButton)
#define PUSH_BUTTON_DEBOUNCE_MS   30UL   // the level has to stay this long (ms) to count

// The switch of the steaming mode (see "Steaming mode" in Tuning.h)
#define STEAM_SWITCH_DEBOUNCE_MS      30UL   // the level has to stay this long (ms) to count
#define STEAM_SETPOINT_SHOW_MS        2000UL
// The profile screen (a turn of the encoder to the right at rest) stays this long after the last turn, then the usual screen comes back
#define PROFILE_NAME_SHOW_MS          2500UL   // the profile screen stays this long after the last turn

// The screen shows the weight of the scale instead of the volume while weights arrive (a scale display). A gap this long ends it;
// a turn of the target shows the target this long.
#define WEIGHT_DISPLAY_TIMEOUT_MS    2000UL
#define SCALE_BATTERY_SHOW_MS        1000UL    // the battery of the scale, shown in place of the weight when it connects or goes
#define WEIGHT_TARGET_SHOW_MS        2000UL
#define EXTRACTION_RESULT_DISPLAY_MS 30000UL   // the volume and duration of an extraction (end of the flush if any) stay on the screen
                                               // this long, then the screen shows the target volume and 0 s again

// The past coffees (asked by the user 2026-12-23): a turn of the encoder to the left at rest shows the last coffee again, as its result, then
// the ones before it. It stays as long as a result after the last action.
#define PAST_COFFEE_SHOW_MS          EXTRACTION_RESULT_DISPLAY_MS
#define PAST_COFFEE_SETTLE_MS        70UL      // a coffee is read and drawn once the turns have paused this long, as NAVIGATION_SETTLE_MS
#define PAST_COFFEE_TURN_END_MS      500UL     // a turn to the right that went past the most recent one is over after this pause: until then
                                               // its last clicks do not open the profile screen

#define MAX_PRESS_TIME_AGE_MS        5000UL    // older push timestamps are ignored (timer starts "now")

// ---------- Screen ----------
// The welcome picture (a cup of coffee) stays on the screen this long at start-up (ms).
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
// The dot at the tip of the progress arc (asked by the user 2026-12-24), in the cream of the digits: its diameter in px, at most the 8 px
// of the ring; 0 = no dot, the arc alone. Also on the arc of the held encoder and on the gauge of the settings mode, not on its parts.
#ifndef ARC_DOT_SIZE
#define ARC_DOT_SIZE             7
#endif
// The dot at the tip of the graph of a result while its tail grows (asked by the user 2026-12-24), in the same cream: its diameter in px;
// 0 = no dot. It goes when the curve is finished.
#ifndef GRAPH_DOT_SIZE
#define GRAPH_DOT_SIZE           5
#endif
// The graph of an extraction that runs (asked by the user 2026-12-26): its whole width stands for the first of these times (s), then for the
// next one when the curve reaches the right edge, because nobody knows how long the extraction will last. A step draws the whole graph
// again. The last one is the longest curve there is (CURVE_SAMPLES).
#define LIVE_GRAPH_SECONDS       {30, 45, 60, 90}
// The same ring in the settings mode (decided by the user 2026-12-23): one part per parameter in the navigation, a gauge of the value between
// its limits (ParameterEditor) in the edit, given as a part of SETTINGS_GAUGE_FULL
#define SETTINGS_GAUGE_FULL              1000
// The gauge grows from 0 when an edit starts and glides to each new value, in this time whatever the distance (and never more than
// ARC_SEGMENTS_PER_UPDATE slices in one pass). A proposal, to be tuned by the user on the machine.
#define SETTINGS_RING_GLIDE_MS           250UL
// The part of the ring that is left in the navigation of the settings mode, and what is lit when the mode is left, fade out in this time, a frame every FADE_FRAME_MS: fast first, slow
// at the end, whose last steps are too small to be seen (it is faint at 180 ms). A proposal, to be tuned by the user on the machine.
#define SETTINGS_RING_FADE_MS            (FADE_OUT_MS + FADE_IN_MS > 0 ? 300UL : 0UL)
// The progress arc of a weighed extraction follows the water until this weight is in the cup, in tenths of g: clearly above the noise of the
// scale. Then the weight fills what is left of the circle (asked by the user 2026-12-27).
#define ARC_FIRST_DROPS_TENTHS   7
// After a stop on the target the arc closes while the last drops are counted; the full circle stays this long, for the eye to see it. A phase
// of a utility closes its circle this long before its end
#define ARC_CLOSED_MS            300UL
#define ROLL_FRAME_MS            30UL

// ---------- Change of parameter and of mode ----------
// Another parameter is selected (not in the navigation of the settings mode, see below): the row (temperature, volume or duration) whose look changes (size of
// the digits, tag, unit) fades out in FADE_OUT_MS (the text goes from 100 % to 0 % of its brightness), then the
// new look fades in in FADE_IN_MS (FADE_IN_START_PERCENT to 100 %, ease-out), each at its own size and place: no zoom, the old and the new looks are never drawn
// together. The same two durations for all the fades. The rows that do not change are not touched. When the selection goes to another row
// (temperature, volume or duration, not a sub-parameter of the same row), the row of the parameter that was selected goes back to its normal size
// at once, without a fade. In the navigation of the settings mode there is no fade out: the row that is left goes back to its normal size at once and,
// only then, the row of the parameter reached fades in, in FADE_IN_MS (decided by the user 2026-12-23 and 24); the part of the ring that is left has its own fade
// (SETTINGS_RING_FADE_MS). A frame is drawn at most every FADE_FRAME_MS. 0 and 0: the
// rows change at once (the tests of the logic of the screen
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
#define FADE_IN_START_PERCENT    40UL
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
// The profile screen (a turn of the encoder to the right at rest, asked by the user 2026-12-06): the same fade of the backlight, faster. Without the
// backlight fades (the tests of the logic) none either.
#ifndef PROFILE_FADE_OUT_MS
#define PROFILE_FADE_OUT_MS      (BACKLIGHT_FADE_OUT_MS > 0 ? 80UL : 0UL)
#endif
#ifndef PROFILE_FADE_IN_MS
#define PROFILE_FADE_IN_MS       (BACKLIGHT_FADE_IN_MS > 0 ? 150UL : 0UL)
#endif

// ---------- Screen refresh ----------
#define TEMPERATURE_DISPLAY_MS   500UL     // max refresh rate of the live temperature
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
#define SETPOINT_DISPLAY_MS      2000UL    // a turn that changes the pressure of an extraction: its setpoint replaces the measure this
                                           // long (asked by the user 2026-12-26)
#define FLUSH_BLINK_MS           600UL     // the "FLUSH" tag is alternately shown and hidden this long during FLUSHING
#define DROP_BLINK_MS            600UL     // the drop icon is alternately shown and hidden this long after a no-flow error
