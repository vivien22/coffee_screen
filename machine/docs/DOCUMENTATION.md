<div align="center">

# ☕ coffee_screen: documentation

*The full description of the behaviour, the wiring, the configuration and the code. The presentation of the project is in the
[README](../README.md).*

**A controller for an espresso machine on an Arduino Nano R4, built and used on an Ascaso Steel Uno Pro.** (The Nano R3 version is on the `r3` branch, no longer developed.)

A round colour screen, one rotary encoder, a boiler controlled from a model, a pump, a 3-way valve and two flow
sensors that measure the volume in the cup. Everything is done with a single knob: turn to change a value,
push to brew.

<img src="images/auto-ready.png" alt="Screen at rest" width="220">
<img src="images/auto-running.png" alt="Extraction in progress" width="220">
<img src="images/auto-flushing.png" alt="Flush" width="220">

![Arduino Nano](https://img.shields.io/badge/board-Arduino%20Nano%20R4-00979D)
![PlatformIO](https://img.shields.io/badge/build-PlatformIO-F5822A)
![Tests](https://img.shields.io/github/actions/workflow/status/vivien22/coffee_screen/machine.yml?label=tests)

[Screens](#-the-screens) · [Using it](#-using-the-machine) · [Extraction](#-extraction-phases) ·
[Calibration](#-cup-volume-and-calibration) · [Safeties](#-safeties) · [Hardware](#-hardware-and-wiring) ·
[Configuration](#-configuration) · [Build](#-build-and-upload) · [Tests](#-tests) ·
[Architecture](#-code-architecture)

</div>

| | |
|---|---|
| **Machine** | Ascaso Steel Uno Pro (the one this project is built and used on) |
| **Screen** | GC9A01 round display, 240 x 240 |
| **Input** | CJMCU-111 rotary encoder with push button |
| **Temperature** | MAX31865 amplifier + PT100 probe, power from a model of the boiler that knows the water flow |
| **Brewing** | pump (dimmer in I2C on D0 / D1 and its SSR), 3-way valve relay, flow sensors "In" (A1) and "Out" (A2, OPV return) |
| **Settings** | saved automatically in the EEPROM |

> [!WARNING]
> This code is not a substitute for an independent thermal fuse / thermostat on the boiler.
> You work on a mains-powered machine with hot water and pressure: do it at your own risk.

---

## 🖥 The screens

<table>
<tr>
<td align="center"><img src="images/welcome.png" width="200"></td>
<td>

### Welcome picture

A steaming cup of coffee on a dark background. It is shown in two cases:

- **at start-up**, for 2 seconds (`WELCOME_MS`) while the probe and the flow sensors start; then the real screen
  appears, complete, at once;
- **in standby**: after 30 minutes without activity (`STANDBY_MINUTES`) the heater is switched off and the picture
  replaces the screen until the next action on the encoder (see [Standby](#standby)).

</td>
</tr>
</table>

The screen shows three values: the **temperature** (°C), the **volume** (ml) and the **duration** (s).
The small dot next to the thermometer
is lit while the heater is on. The parameter being edited is shown with **large digits**
(each number grows and shrinks around its middle, which does not move).

### AUTO: an extraction

<table>
<tr>
<td align="center"><img src="images/auto-ready.png" width="200"><br><b>Ready</b><br>target volume, 0 s</td>
<td align="center"><img src="images/auto-preinfusion.png" width="200"><br><b>Pre-infusion</b><br>ml left to send, to the tenth</td>
<td align="center"><img src="images/auto-wait.png" width="200"><br><b>Wait</b><br>seconds left of the soak</td>
</tr>
<tr>
<td align="center"><img src="images/auto-running.png" width="200"><br><b>Extraction</b><br>volume in the cup, time, and the graph of the pressure drawn in live from the start to the stop</td>
<td align="center"><img src="images/auto-result.png" width="200"><br><b>Result</b><br>stays 30 s after the extraction, with the graph of its pressure and [how it ran](#the-scale-of-a-coffee) on the ring, then the target and the temperature come back</td>
<td align="center"><img src="images/extraction-live.png" width="200"><br><b>A profile that asks for a pressure</b><br>its setpoint in grey under the line</td>
</tr>
<tr>
<td align="center"><img src="images/auto-flushing.png" width="200"><br><b>Flushing over a result</b><br>the tag blinks, countdown</td>
<td align="center"><img src="images/no-transducer.png" width="200"><br><b>Without the pressure transducer</b><br>the temperature stays, no graph</td>
<td align="center"><img src="images/flush-from-rest.png" width="200"><br><b>Flushing from rest</b><br>the volume is the water of the flush</td>
</tr>
</table>

### Settings: the settings mode cycle

Since 2026-12-08 the settings mode has two levels: **navigation** (a turn picks the parameter, shown large) and **edit** (push of the select button: the ring becomes the gauge of the value, a turn changes the value, a push validates and goes back to the navigation). See [Using the machine](#-using-the-machine).

<table>
<tr>
<td align="center"><img src="images/set-volume.png" width="200"><br><b>Volume</b><br>target in the cup</td>
<td align="center"><img src="images/set-calibration.png" width="200"><br><b>CAL</b><br>real weight of the cup</td>
<td align="center"><img src="images/set-preinfusion.png" width="200"><br><b>PRE</b><br>pre-infusion volume</td>
</tr>
<tr>
<td align="center"><img src="images/set-flow-limit.png" width="200"><br><b>LIMIT</b><br>flow limit of the extraction</td>
<td align="center"><img src="images/set-wait.png" width="200"><br><b>WAIT</b><br>soak time</td>
<td align="center"><img src="images/set-flush.png" width="200"><br><b>FLUSH</b><br>rinse time</td>
</tr>
<tr>
<td align="center"><img src="images/set-temperature.png" width="200"><br><b>Temperature</b><br>water setpoint</td>
<td align="center"><img src="images/set-preinfusion-off.png" width="200"><br><b>PRE Off</b><br>no pre-infusion</td>
<td align="center"><img src="images/set-preinfusion-auto.png" width="200"><br><b>PRE Auto</b><br>until the puck resists</td>
</tr>
<tr>
<td align="center"><img src="images/set-warm.png" width="200"><br><b>WARM</b><br>water of the cup warming</td>
<td align="center"><img src="images/set-pressure.png" width="200"><br><b>LIMIT, in bar</b><br>the pressure "Flat" holds</td>
<td></td>
</tr>
</table>

**PRE**: the encoder at its lowest gives **Off** (no pre-infusion, and no wait), the next notch **Auto**, then a volume from 1 to
50 ml (In - Out). **Auto** (asked 2026-12-05) runs the pump until the puck resists: while the puck fills, the water goes freely
into it; once it is full the pressure rises. The pre-infusion ends when the **pressure** stays at **2 bar** or more for 0.3 s (decided
2026-12-24; the 2 bar are a first guess, to tune on the machine). Without a pressure that can be trusted (no transducer, or a fault), and
only then, the **flow** tells it: the pressure opens the OPV, so the flow In drops and the flow Out appears (In + Out stays about the
same), and the pre-infusion ends when the water that stays (In - Out) is under 80 % of the highest flow of the phase for 0.3 s; that only
works if the pressure of the OPV is reached (a low `prepump` may never open it). The first 2 s are not judged in either case
(`PREINFUSION_AUTO_*` in `Tuning.h`, `control/PuckResistance.h`). During it the screen shows the millilitres sent, counting up, with
PRE. If the puck does not resist, the timeout of the pre-infusion `pretimeout` (set from the phone, 30 s by default, the same as in volume) does **not** lose the extraction: it goes on at once
with the extraction itself, **without the wait**, up to the target volume (the estimate or the weight), as if the puck had resisted. Such an extraction teaches nothing about the loss: CAL is
not offered and the scale does not correct the loss (the same after a pause for lack of water). If the **target volume is reached during
the pre-infusion** (Auto or a volume) or its wait, by the same rule as in the main phase, the extraction ends there: the journal says
`TARGET`, ended in `PRE` or `WAIT`. It teaches nothing either (stop delay, loss, no CAL), and the water that comes after the stop is not
counted: the volume shown is the one at the stop, a little under the target. Mind `DURATION_MAX` (120 s from the push): a long Auto pre-infusion leaves less time for
the extraction. The journal shows the setting as Off / Auto in the viewer (stored 0 / 51).

**LIMIT** (the profiles that take it: "Ascaso", "Bloom" and "Flat"; in the cycle after PRE and WARM) limits the flow of the pump during the main extraction, in ml/s with one decimal: `0.0` means no
limit (the default), then 0.5 to 8.0. It does not apply to the pre-infusion nor to MANUAL. The pressure is not used: the flow of the
pump is measured by the In sensor every second, and the power of the pump (the level of its dimmer, see "The pump dimmer") is
corrected to bring it to the limit: it starts at 60 %, goes down when the flow is above the limit, up when it is below, never under 42 %
nor above 100 % (`FLOW_LIMIT_START_LEVEL`, `FLOW_LIMIT_MIN_LEVEL`, `FLOW_LIMIT_GAIN`: first values, to tune on the machine). The stop
delay is learned under a limit as without: one delay per profile, that follows the settings in use. The flow meters learn nothing from a stop
under 2 ml/s (`STOP_LEARN_MIN_ML_PER_S`), so nothing from a limit below that; the scale has its own threshold, 0.5 g/s.

### MANUAL mode and errors

<table>
<tr>
<td align="center"><img src="images/manual-running.png" width="200"><br><b>MANUAL, running</b><br>In − Out and time, the pressure in live</td>
</tr>
<tr>
<td align="center"><img src="images/error-temperature.png" width="200"><br><b>Probe fault</b><br>ERR, heater off</td>
<td align="center"><img src="images/error-no-water.png" width="200"><br><b>No water</b><br>the drop blinks (hidden phase), the extraction waits</td>
<td></td>
</tr>
</table>

> These pictures are not mock-ups: they are drawn by the real display code, on a computer
> (see [Tests](#-tests), `./tools/display/render_screens.sh`).

### Fonts and transitions

All the text of the screen is drawn in **Poppins Bold, anti-aliased**: every glyph is a mask of 16 levels of opacity (4 bits per
pixel), blended with the background, so the edges are smooth on the round screen. The masks are generated by
`tools/display/generate_fonts.py` into `src/user/display/Fonts.h` (the font file, SIL Open Font License, is not in the repository).

The screen moves a little when something changes, and never blinks:

- **Seconds**: during an extraction the digits of the duration roll (the old digit leaves upward, the new one comes up from below,
  `ROLL_DURATION_MS` = 260 ms). The volume does not roll: its digits are replaced at once.
- **Change of parameter** (a turn in the navigation of the settings mode): `NAVIGATION_SETTLE_MS` = 70 ms after the last turn, the row that is
  left goes back to its small size **at once**, in one drawing and without a fade out (decided by the user 2026-12-23); **only then**, from the next
  pass of the loop, the row of the parameter reached **fades in** (`FADE_IN_MS` = 550 ms from `FADE_IN_START_PERCENT` = 40 % of the brightness,
  ease-out; this order asked by the user 2026-12-24). Two parameters of the same row: the new look replaces the old one, and fades in. A turn
  during the fade in: once it has settled, the row that was coming goes to its small size, and the sequence starts again for the one reached.
- **Phase tags and return to ready** (extraction): a tag that appears or disappears (PRE, WAIT, FLUSH, TIME, and PUMP of the [cleaning program](#the-cleaning-program)) fades the row it belongs to: out in
  `FADE_OUT_MS`, then in in `FADE_IN_MS` = 550 ms, from `FADE_IN_START_PERCENT` = 40 % of the brightness to 100 % (ease-out;
  no zoom, old and new never drawn together; started only when the look of the row changes). So does the return to ready after the result (`showReady()`: "27 s" -> "0 s", the volume of the extraction ->
  the target), whose rows fade when their tag or their number changes. The blinking of the FLUSH tag during the flush is unchanged (it
  waits while the tag fades in). A countdown goes on during the fade in: the look that comes in shows the number as it is.
- **Big changes of the screen** (entering and leaving the steaming mode, entering and leaving the standby): the **backlight** fades out
  in `BACKLIGHT_FADE_OUT_MS` = 150 ms, the new screen is drawn while it is off (nothing of it is drawn while the old one is lit), then
  the backlight fades in in `BACKLIGHT_FADE_IN_MS` = 250 ms. The backlight (D9) is driven by PWM (`analogWrite`, never `digitalWrite`) with
  a perceptual curve: the duty cycle is the square of the level (`setBacklight()`). The loop runs meanwhile (`ScreenController::update()`
  steps the fade); a change that comes during a fade only changes the screen that is drawn in the dark, and a fade out that starts
  while the backlight is rising goes down from where it is. At start-up the welcome picture is drawn in the dark and the backlight rises in `BACKLIGHT_FADE_IN_MS` (a plain `delay()` in `setup()`: the loop does not exist yet), then the real screen fades in the same way.

A fade is drawn at most every `FADE_FRAME_MS` = 30 ms and the main loop goes on meanwhile (the encoder, the heater and the
safeties are never waiting for the screen). Setting the durations to 0 gives instant changes. Drawing the new screen in the dark is not
interrupted (a few hundred ms at most, one pass of the loop).

### The name of the profile

The short name of the profile in use is at the top of the main screen, small (12 px, `FontTopName`) and dim (9/16 of the way from the
background to the color of the text), centred above the temperature row (2026-12-23; it replaced the number of the profile in the drop).
It is there in every state of the main screen: at rest, during a flush or a warm up, with the result and its graph, in the settings
mode and with "ERR"; during an extraction too without the pressure transducer. With it, the row of the pressure and the temperature
over the graph in live takes its place while the extraction runs. Not over the graph of a [past coffee](#the-past-coffees), whose
number and own profile take its place, nor on the profile screen, which has its own, nor in the steaming mode, its cooldown and the standby. It is drawn with the screen,
after an extraction and after a past coffee: nothing else draws or erases on its rows (27 to 39), so it never blinks.

### Icons and progress arc

The thermometer, the drop and the clock are **16-level** masks (4 bits per pixel, `tools/display/icons_raw.h`, stored compressed in
`IconsData.h`): their edges are as smooth as the text. So are the steam and the welcome picture.

In AUTO mode a thin **arc of progress** runs along the edge of the round screen during the extraction: it starts at 12 o'clock and goes
clockwise. **One circle for the whole coffee**, with or without the scale, whatever the profile (decided by the user 2026-12-27):

- **The water first.** It follows the water that went through the machine (In - Out) against the target volume plus the loss, so it moves
  from the first millilitre, even while the cup is still at 0. Without the scale it does so up to the target.
- **Then the weight, with the scale.** From the first drops of the main extraction (`ARC_FIRST_DROPS_TENTHS`, 0.7 g in the cup) the weight fills what
  is left of the circle, up to the target. The scale silent for a moment, the arc goes on with the cup the
  machine estimates, then with the weight again; lost for good, the flow sensors take over to the end, from the place of the arc.
- **The wait of the pre-infusion:** the arc stands still, nothing goes through. (The volume is counted every 250 ms: its last
  count may move the arc once more as the wait begins.)
- **The end.** Stopped on its target, the arc stays and closes steadily, by the time, while the last drops are counted (2 s, 5 s with
  the scale): the dot is at the top when the curve of the pressure ends, the full circle stays `ARC_CLOSED_MS` = 0.3 s, then it is
  erased. By the time and not by the weight, which may end at 39.3 g for 40. Stopped otherwise (the button, a duration), it stays where it is and goes with the end
  of the curve. The cup taken off, a flush, the settings mode, a new coffee: it goes at once.

**"Clean"** makes one circle per phase, pump or pause (asked by the user 2026-12-28): the time of the phase, closed `ARC_CLOSED_MS` = 0.3 s before its end so that the full circle is
seen. At the next phase it unwinds from its tip back to 12 o'clock, 12 segments at a time, over the faint circle, which stays (`ProgressRing::showStep()`), while the tag fades.
The time in digits stays the one of the whole program.
["Descale"](#the-descaling-program) makes a circle per phase too, over its water or its time, and none while it waits for the start button.

The flush, the cup warming and "Time" use the same arc, over their time or their water; it is erased as soon as they end. There is none in "Manual"
(no target), nor in the steaming mode or its cooldown.

The arc is made of `ARC_SEGMENTS` = 240 steps of 1.5 degree (`ARC_OUTER_RADIUS` and `ARC_WIDTH` in `Layout.h`; `ScreenFeed` gives the water, the weight or the time of the end, `ProgressRing::fill()` places the arc). It is 8 px thick, in the color of the icons (`ARC_BRIGHTNESS_PERCENT` = 100 %), and the content of the screen stays 8 px from it, without exception (`CONTENT_RADIUS`, 104 px from the middle; all of it but the welcome picture was reduced to 88 % to leave it room). The pixels of the edge are
blended with the background. It **never goes back** in a coffee: the loss is an estimate that changes on the way (at 1 bar, at the first drop), so each new
part of the water (then of the weight, then of the time) takes its share of what is left of the circle, and another estimate or another measure changes the speed of the arc, not its place. `update()` draws at most `ARC_SEGMENTS_PER_UPDATE` = 12 segments at a time, so a big jump never
holds the main loop. The zones of the numbers are never erased over the ring (`eraseZone()` in `DisplayArc.cpp`). While the arc grows,
the **whole circle is shown faint under it** (`ARC_TRACK_PERCENT` = 14 % of the color of the icons, `ARC_FAINT`), drawn with its
first segment and erased with it.

A small **cream dot** sits at the tip of the arc (`ARC_DOT_SIZE` = 7 px, 0 = none; asked by the user 2026-12-24): in the color of the digits, on the
middle of the ring, with a contour of 1 px in the color of the faint circle that keeps it apart from the lit arc. It is there for all that has a
progress arc (the extraction, the last drops after its stop, the flush, the warm up, "Time", the hold of the encoder), from the first step to the full circle, and is erased with the arc.
The gauge of the settings mode has the same one ([below](#the-ring-of-the-settings-mode)); the parts of its navigation have none. When the arc moves, the segments under the old and the new
place of the dot are drawn again in the same windows (about 135 pixels in 15 windows a step, 27 in 7 without it); nothing is drawn while it does not move.

#### The scale of a coffee

<img src="images/auto-result.png" width="200"> <img src="images/result-slow.png" width="200"> <img src="images/result-fast.png" width="200"> <img src="images/result-low-pressure.png" width="200">

With the result of a coffee and with a [past one](#the-past-coffees), the lower half of the ring is a scale of three parts, **slow, normal and fast** from the left to the right
(chosen by the owner 2026-12-29). The part of this coffee is lit, the two others are dim, the cream dot is at its flow, and one word in the color of the icons is beside the lit part:

| Word | The coffee |
|---|---|
| **Slow** | under 1.0 g/s, from 1 bar to the stop |
| **Normal** | from 1.0 to 1.9 g/s |
| **Fast** | over 1.9 g/s, whatever the pressure did |
| **Low pressure** | slow or normal, and the pressure asked was missed by more than 3 bar with the pump at 100 %: the ring still shows the flow |

It is the **verdict** of the [journal page](#the-journal-of-the-last-extractions) (there "no resistance" for "Low pressure"), one rule on two sides: `VerdictRule.h` and
`verdict()` of `web/journal_viewer.html` are changed together, and `test_verdict` compares them. A coffee has none, and the ring stays empty, when it was stopped by hand or by an error, gave
less than 10 g, or had no pressure transducer; nor have "Manual", "Time", the cleaning, a flush and a warm up.

- **It comes** once the last drops are counted and the full circle has been erased: the three parts one pass after the other, the lit one last (a few ms each: at once for the eye), while the
  word fades in as a row does. Nothing blinks.
- **It goes** with the result or the past coffee, whatever ends them. A start does not wait for it: the pump is on in the pass of the push, the word goes in the same pass and the parts in the next three.
  At the end of the 30 s the word fades out with the numbers. After a flush over the result it comes back with it. "ERR" takes it away with the graph.
- **From one past coffee to the next** the parts change in place, the word fades with the numbers.
- While the encoder is held the arc of the hold has the ring; released too early, the scale is back.

The dot stays whole inside its part: at 1.0 g/s it sits beside the limit, not on it. The ends of the scale are 0.1 and 2.8 g/s (`SCALE_RATE_MIN`, `SCALE_RATE_MAX`), so that the two limits fall on the
thirds; a flow beyond them has the dot at the end. The words have three places (`SCALE_*` in `Layout.h`): between the drop and the clock on the left, at the bottom, on the right of the time;
"Low pressure" fits on one line at the first two, [on the left](images/result-slow-low-pressure.png) too.

#### The tag TIME

<img src="images/result-time.png" width="200"> <img src="images/result-time-low-pressure.png" width="200"> <img src="images/past-coffee-time.png" width="200">

A coffee that the duration of its last phase ended before its target (`TIMER` in the journal: the 80 s of "Adaptive") has the tag **TIME** over its seconds, in the orange and at the
place of WAIT and FLUSH (chosen by the owner 2026-12-29). Never "Manual", "Time" nor the cleaning, whose duration is their usual end, nor a coffee ended by its target or by the button.

- **It comes** at the stop of the pump, with the fade of any tag, stays while the last drops are counted, and goes with the result, whatever ends it. "ERR" takes it away, as the scale and the graph.
- **A flush over the result** has the place: FLUSH blinks there, then the result comes back with TIME. A warm up ends the result, so TIME too.
- **A past coffee** that ended so has it as well.
- Beside "Fast", which has the same place, TIME wins: the word is left out, the ring still shows fast. No profile of the firmware can give both.

#### The ring of the settings mode

In the settings mode the same ring says where the user is (2026-12-23), and it alone tells the navigation from the edit: the rows look the same in both. Nothing blinks.

- **Navigation**: one part per parameter that the mode offers at that moment (7 with "Ascaso", 8 when CAL is offered, 6 without a
  pre-infusion, 3 with "Manual"), clockwise from 12 o'clock in the order of the encoder. The part of the parameter reached is in the color
  of the icons, the others are as faint as the circle under the arc, with 3 px (one of the 240 steps) of background between two. When the
  count does not divide the 240 steps, the parts differ by one step at most.
- **Edit**: the whole circle faint, and the arc from 12 o'clock up to the value between its limits (those of the encoder,
  `ParameterEditor::limits()`); it follows each click. The pre-infusion counts in notches: Off is empty, Auto is the first one, then the
  millilitres. The flow limit is empty at 0.0 (none) and full at 8.0 ml/s, CAL has the scale of the volume (0 to 99). The temperature
  goes from 85 to 100 °C. The cream dot of the progress arc sits at the tip of the gauge and follows its glide, up and down; at the lowest
  value the gauge is empty and has no dot, at the highest one the dot is at 12 o'clock.

- **The hold of the select button** (3 s, navigation only): the same faint circle and lit arc as the gauge, filled by the time held.

The parts appear **at once**: at the entry, over the ring filled by the hold of the encoder, at each click of the navigation (two parts
change) and when an edit ends. The part that is left **fades out**, from lit to faint in `SETTINGS_RING_FADE_MS` (300 ms, fast
first, slow at the end; the last steps, too small to be seen, are left out: it is over at 180 ms). Its first step is drawn first, and the part reached is lit in
the next pass, a few ms later: two parts are never at full brightness, not even in the middle of a drawing (asked by the user 2026-12-24). Another click during the fade: that part is faint at once, and the one just left starts its own. Leaving the mode, the
faint circle and the dot go at once, and what is lit (the part, or the gauge) **fades out** to the background with the same curve and duration, over at 180 ms too; the rows
change meanwhile, never in the pass of a step of that fade; the graph of a past coffee recalled meanwhile waits for its end. The start button erases the ring at once: the progress arc needs it. With the
steam switch the ring goes dark with the whole screen. While the mode is on the gauge does not fade, it moves: when an edit starts it **grows from 12
o'clock** to the value, then it **glides** from where it is to each new value, always in `SETTINGS_RING_GLIDE_MS` (250 ms) whatever the
distance, at most `ARC_SEGMENTS_PER_UPDATE` steps per pass. A new value during a glide starts the time again from where the gauge is.

A ring that is erased or changes as a whole is long to draw (about 30 ms): that pass draws nothing else, and the rows or the graph come
in the next one (`ProgressRing::changesAtOnce()`, the progress arc included). `ProgressRing` keeps what each of the 240 steps shows and
draws only those that change.

---

## 🎛 Using the machine

| Action | Effect |
|---|---|
| **Turn** the encoder | Changes the selected value (not while an extraction runs, except the temperature) |
| **Turn** the encoder while "Flat" holds its pressure | Changes that pressure by 0.5 bar per notch, 1 to 9 bar, for this extraction only: see [below](#the-pressure-changed-during-an-extraction) |
| **Turn to the right** at rest or over a result | Opens the [profile screen](#profiles-with-a-pressure-2026-12-06) |
| **Turn to the left** at rest or over a result | Shows the [past coffees](#the-past-coffees), from the last one back |
| **Push** of the select button | Flush of the grouphead, as soon as the button goes down; stops a flush or a warm up |
| **Long push** (800 ms) or **double push** (second push within 350 ms of the release) of the select button | Warms the cup: the flush becomes a warm up, see [below](#flush-and-cup-warming). With ["Clean"](#the-cleaning-program) or ["Descale"](#the-descaling-program) the select button starts nothing |
| **Long push** of the encoder (800 ms) | Opens the settings mode (when nothing runs, and not with ["Clean"](#the-cleaning-program) or ["Descale"](#the-descaling-program), which have no settings) in **navigation**, on the volume: its parameter is shown in large digits. While the encoder is held, the progress arc appears after 150 ms, empty, and is full at the 800 ms (gone at the release or when the push fires); it is the arc of the extraction, so only when nothing runs. The filled ring then turns into the [ring of the settings mode](#the-ring-of-the-settings-mode), which says that the mode is on (the navigation otherwise looks like the ready screen) |
| **Turn** in the settings mode (navigation) | Goes to the next / previous parameter, wrapping around (one notch back from the volume is the temperature); same list and availability as below (CAL only after an extraction, "Time" and "Manual" have their own lists). A quick turn selects at once but only the parameter finally reached is drawn: `NAVIGATION_SETTLE_MS` (70 ms) after the last notch the row that is left goes small, then the row reached fades in |
| **Push** of the select button in the settings mode (navigation) | Starts the **edit** of the parameter shown, at the release: the ring becomes the gauge of its value, its row stays as it is, large and steady (it does not blink), and a turn changes the value; no flush, no warm up |
| **Select button held 3 s** in the settings mode (navigation) | Puts **all the settings of the chosen profile back to their defaults**: temperature, volume, pre-infusion (volume, wait, pump, timeout), flow limit, pressure, loss, and the duration of "Time". After 400 ms the ring fills, with its dot, and is full at 3 s. Let go before: nothing changes, no edit starts, the ring of the navigation comes back. After it the mode stays open on the same parameter (on the first one if the profile no longer has it: the wait goes with the pre-infusion), CAL is withdrawn, and the release does nothing. Not touched: the other profiles, warm, flush, the settings of the machine, what is learned (stop delay, loss from 1 bar, first drop), the journal. The start button, the steam switch or the end of the mode cancels the hold. While the last drops of a coffee are counted it does nothing and shows nothing |
| **Push** of the select button in the edit | Validates the parameter (saved and applied as always; CAL is applied and goes back to the volume) and goes back to the navigation, on the same parameter |
| **Push** of the encoder in the settings mode (short or long), **double push** of the select button (second push within 350 ms of the release; the first one starts or validates an edit as usual), 5 s without any action (a hold counts as an action), the start button or the steam switch | Back to the normal mode, volume selected; what was being edited is kept (CAL validated) |

The **select button** is a momentary button between **A5 and GND** (internal pull-up, no resistor). The short push of the encoder
leaves the settings mode, or the profile screen with the profile shown (since 2026-12-08, at its release; it does nothing elsewhere). It is filtered, as it is easy to make by accident: a push is
**rejected** when its press starts less than `ENCODER_PUSH_AFTER_TURN_MS` (300 ms) after the last counted detent (a turn stopped half way
through a detent looks like a push), and **cancelled** when Gb moves (any edge) between the press and the release or within
`ENCODER_PUSH_GB_QUIET_MS` (100 ms) after the release; so a push is reported 100 ms after its release (Ga up 20 ms, `kReleaseStableMs`, then Gb
still). The **hold** (its arc and the long push) follows the same two filters, looked at before the press: a press that starts less than
300 ms after a detent, or less than 100 ms after a move of Gb, gives no arc and no long push until it is released, however long it is
held. Right after a turn, wait a moment before holding the encoder; if no arc appears, let go and hold again. The long push also
**does nothing on the profile screen** (2026-12-08: a turn stopped half way through a detent for 800 ms looks exactly like it, and opened
the settings mode while a profile was being chosen). The console letter `e` prints the counters since the last `e` and resets them, e.g.
`ENCODER pushes 3 | rejected after turn 12 | rejected gb 5 | holds refused 2` (pushes accepted, rejected after a turn, cancelled by Gb,
presses of 30 ms or more that could not become a hold because the knob was turning just before; a press shorter than the
glitch filter, 30 ms, is not counted as cancelled: the start of every left turn moves Gb at once). The start button also leaves the settings mode (what was being set is kept).

### The gestures from afar (the console line `g`)

Every gesture can be made from the serial console (asked by the user 2026-12-27), by the USB or through the bridge, without a password: **any
device of the Wi-Fi can start the pump**. From a browser or the phone app: the console of the bridge page, http://coffee-screen.local/status, whose list
"Commands" has them all (a click puts the line in the field, `Send` sends it). From a PC:

```
curl -X POST -H "X-Coffee: 1" "http://coffee-screen.local/command?c=g%20start"
OK extraction
```

| Line | Gesture | What it does |
|---|---|---|
| `g start` | start / stop button | starts an extraction, or resumes one that is paused ("Clean" too); clears a no-water error (and starts nothing, as the button). Refused when something runs: sent twice, it never stops, and it never pauses "Clean" as the button does |
| `g stop` | the same button | ends what runs: extraction, paused extraction or cleaning program (the button would resume it), flush, warm up, cooldown, calibration. It can start nothing: sent twice or just after the end, it does nothing |
| `g flush` | select button, short push | starts a flush. Refused when something runs (`g stop` stops it) and with "Clean" or "Descale". In the settings mode: starts the edit of the parameter, or validates it |
| `g warm` | select button, long push | starts a warm up; a flush that runs becomes one. Refused when anything else runs, in the settings mode, and with "Clean" or "Descale" |
| `g defaults` | select button held 3 s in the settings mode | the settings of the chosen profile take their defaults, at once: `OK defaults: settings volume 40`. Only in the navigation of the settings mode (after `g long`); elsewhere nothing: `ERR nothing changed: ...` |
| `g turn <n>` | encoder, 1 to 20 detents | to the right, `-` to the left; one detent per pass, so that each sees what the one before did, as by hand. The first one to the right at rest opens the profile screen without changing the profile |
| `g push` | encoder, short push | tare, choice of the profile, end of the settings mode or of the past coffees |
| `g long` | encoder, long push | into the settings mode and out of it; nothing on the profile screen |
| `g steam 1`, `g steam 0` | steam switch | a move of the switch: the steaming mode is asked, or left through the cooldown |

The gesture is made as if by hand, in the pass that reads the line (the pump starts in it), by the same code: the same rules, the same screen. **One line answers it**,
read on the machine after it: `OK <what the machine does now>` or `ERR <why not>`.

- What the machine does: `rest, profile Flat` (`rest, profile Clean, no basket`: the last cleaning ended on it), `Clean, 88 s left` (the cleaning program runs), `paused, Clean, 68 s left` (`paused, choosing profile Flat` on the profile screen), `choosing profile Flat`, `past coffee #12`, `settings temp 93` (the parameter reached), `edit temp 93` (its value being
  changed; the names are those of the line `s`, and `cal`), `extraction` (`extraction, pressure 6.5 bar` while it can be turned), `paused, no water` (a coffee), `flush`, `warm up`,
  `last drops counted`, `steaming, steamtemp 135`, `cooldown`, `calibration`, `no water error, volume 40`, `pressure lock, volume 40`, `standby`.
- `g stop`: `OK stopped: <...>`, or `OK nothing to stop: <...>`; `OK paused, Descale, <...>` for a phase of "Descale", which it only pauses.
- Refusals: `ERR busy: <what runs>`, `ERR last drops counted` (start and warm up), `ERR tank empty`, `ERR steaming`, `ERR settings mode` (warm up), `ERR no warm up with a cleaning program`,
  `ERR no flush with a cleaning program`, `ERR no warm up with a cleaning program`, `ERR no steam with a cleaning program`, `ERR descaling: switch off and on to leave` ("Descale", from its start to the end of the rinse of the grouphead; also the lines `s`, `c` and `o`), `ERR no water error: g start clears it`, `ERR no water error cleared, nothing started`, `ERR pressure lock: restart the machine`,
  `ERR pressure lost: check the transducer` (start of a profile that needs the pressure), `ERR probe fault: restart the machine` (start, but for a cleaning program),
  `ERR standby: woken, nothing else done`, `ERR nothing changed: <...>` (a turn at the limit of a value, a push with nothing to do),
  `ERR syntax: ...`, and `ERR not started` for anything else.
- Machine switched off (ESP32 board only): every gesture answers `ERR the machine is switched off`, as do the lines `c <step>`; `g stop` answers
  `OK nothing to stop: switched off`, and `o 1` `VALVE refused (busy)`. With the buttons lost too, `the buttons do not answer` takes the place of both texts.
- `g push` at rest with the scale: the line `TARE`, then `OK tare asked`. A `g start` may be preceded by `TARE` too.
- **Standby:** the first gesture only wakes the machine, as by hand, and says so (all the detents of a turn count as one gesture); send it again. `g stop`
  does not wake it. `g steam` does what it asks at once, as the switch.
- **Steam:** only a move counts, of the switch or of the console, and the last one wins; the position of the switch is not looked at. After `g steam 1` with the
  switch open, the mode is left by `g steam 0`, or by hand by closing the switch and opening it again. After `g steam 0` with the switch closed, open it and close it to steam again.
  Asked while something runs, the mode starts at its end: `OK steaming asked, it waits for the end of: extraction`.
- **Only an exact line acts**: lower case after the `g`, one space, nothing before nor after it. Noise on the same line refuses it, and a line left
  without its newline for 5 s is forgotten. The lines that follow a turn wait for its end (20 passes at most). A line sent while the welcome picture is shown is read when it ends.
- A past coffee is read once the turns have paused (70 ms): the answer comes then. The double push of the select button has no line: it gives nothing that `g warm` (over
  a flush) and `g push` (out of the settings mode) do not.

### Two modes

The profile chosen at rest says how an extraction runs.

**AUTO**: the machine brews a target volume by itself. Parameters, in the order of the settings mode:

1. **Volume**: target volume in the cup (ml)
2. **CAL**: weight of the cup (g), only after an extraction, see [calibration](#-cup-volume-and-calibration)
3. **Pre-infusion**: volume sent at the start to wet the puck (ml, 0 = no pre-infusion)
4. **Warm**: water of the cup warming (ml, 30 to 100, 60 by default); in the cycle it comes right after the pre-infusion,
   before the flow limit
5. **Limit**: flow limit of the main extraction (ml/s, 0.0 = none), only for a profile that takes it, see LIMIT above
6. **Wait**: soak time after the pre-infusion (s, 0 = no wait)
7. **Flush**: duration of the grouphead rinse (s, 1 to 10, 5 by default)
8. **Temperature**: water setpoint (°C, `BREWING_TEMPERATURE_MIN` = 85 to `BREWING_TEMPERATURE_MAX` = 100; the steaming temperature is another setting)

**MANUAL**: the pump runs until you push the start button again, or for `DURATION_MAX` (120 s) at most. Only the warm up, the
flush and the temperature are set. The volume shown is simply In − Out, with no loss subtracted.

### The start / stop button

A second push button, between **A0 and GND** (no resistor: the internal pull-up is used), only starts and stops the extraction:

- **Nothing is running**: whatever was being set is **kept** (saved, and the temperature is applied), the **volume** is selected
  again and an extraction starts, whichever parameter the screen was on. If it was CAL in the settings mode, the weight being entered is validated first
  (the loss is corrected).
- **Just after a stop** (2 s, 5 s weighed: the last drops are counted) it does nothing: push again a moment later.
- **During an extraction**: it ends it. It also stops a flush or a warm up. A push held longer does nothing more.
- **During the [cleaning](#the-cleaning-program) or [descaling program](#the-descaling-program)**: it pauses it, and the next push resumes it.
- **An AUTO / profile extraction paused for lack of water** (the drop blinks): it goes on where it stopped, in the same phase.
- **After a no-water error** (MANUAL, cup warming, cooldown) it clears the error and starts nothing (the only way to clear it); **in standby** the first push only wakes the
  machine, like any action.
- The push counts when the level has stayed 30 ms (`PUSH_BUTTON_DEBOUNCE_MS`), once, however long it is held; a button held at
  power-up does nothing.

### Steaming mode

The **steam switch** (two positions, between A6 and GND) selects it: closed = steam, open = brewing.

- **Closing it** enters the steaming mode. During an extraction (its flush included) nothing happens at once: the mode starts when it is
  over, the water that comes after the stop counted and its line made for the journal, if the switch is still closed.
- **Opening it** leaves the mode, through the cooldown (below). Closing it again during the cooldown stops it and enters the mode.
- **Only a move counts**: closed at power-up, or still closed after the timeout (below), it does nothing until it is opened and closed
  again. Opening it then only counts as an action.
- **In standby** a move wakes the machine; closing it also enters the mode.
- **With an empty tank** (0 % on the water level sensor) closing it does nothing, and leaving the mode runs no cooldown.
- **With "Clean" or "Descale" chosen** closing it does nothing; once a coffee profile is chosen, open it and close it again.
- The level has to stay 30 ms to count (`STEAM_SWITCH_DEBOUNCE_MS`).

In the steaming mode the machine only regulates the boiler at the **steaming temperature**
(**SteamingTemp**, 135 °C by default, `DEFAULT_STEAMING_TEMPERATURE`); the temperature of the brewing (**BrewingTemp**) is the one of the
other modes, and both are kept in the EEPROM. The heater is at **full power** as soon as the temperature is more than 1 °C under
SteamingTemp (`STEAM_FULL_POWER_BELOW`): the steam drawn makes it drop about 12 °C in a few seconds.
The model of the boiler goes on and takes over above that. It was identified near 90 °C only: simulated at 140 °C (probe) it stays stable
and goes up to 16 °C over the setpoint with this rule, as the PID did in the same simulation (about 5 °C measured with the PID).

- **No extraction**: the extraction is not updated (no volume is read), the pump and the valve stay off, the start / stop button does
  nothing, and the select button neither.
- **The screen** shows the temperature alone, in large digits in the middle, with the thermometer icon on its left as in the other modes, three volutes of steam above and, when the transducer is fitted, the pressure under, both centered on the screen (no other icon, no volume, no duration); the **heater dot** appears next to the thermometer and blinks with the heater as in the other modes; `ERR` if the probe fails.
- **The encoder** sets SteamingTemp: the first turn fades the measured temperature out and the setpoint in, as a parameter change does in the other modes; the setpoint stays visible for 2 s after the last turn (`STEAM_SETPOINT_SHOW_MS`), then the measured temperature fades back in with the same transition. It is saved at each change and applied to the heater at once.
- **The offset** (`TEMPERATURE_OFFSET`) applies as in the other modes: the probe is regulated at SteamingTemp + offset and the screen shows probe − offset.
- **Leaving it**: the brewing setpoint is applied again, the real screen is drawn again in full with the volume selected. The mode is
  not saved: after a reboot the machine is in brewing mode. The standby works as in the other modes.
- **The cooldown of the boiler**: in the steaming mode the boiler is at 135-145 °C, and the heater cannot take heat away, so the first
  extraction would be far too hot. Leaving the mode (switch opened) cools it down at once: the valve opens and the pump pushes cold
  water from the tank through the boiler and out of the grouphead into the drip tray (like the flush), until the probe is at most
  2 °C above the brewing setpoint (`COOLDOWN_DONE_MARGIN`). The water that leaves is replaced by the pump, so this also refills what the
  steam took. The probe is outside the boiler and answers late, so the pump works in pulses: a first long one of 10 s
  (`COOLDOWN_FIRST_PULSE_MS`), then 5 s on, 8 s off (`COOLDOWN_PULSE_MS`, `COOLDOWN_REST_MS`), and the cooldown can end in the middle of a pulse or a rest.
  The lag of the probe was measured on the `pid-tuning` data (14 runs of 100 ml; the branch is deleted, its two series are kept in `tools/mpc/records/`): it starts to fall 6-9 s (mean
  7.5 s) after the pump starts, and falls on for 8-11 s after it stops (about 4.4 °C more after 100 ml, the heater being on). So the end is
  judged on the probe minus what the water of the last 16 s (`COOLDOWN_LAG_MS`) has still to take off (`COOLDOWN_LAG_DEG_PER_ML`, 0.07 °C per ml:
  a guess above the measured 0.044, the heater being off here and the boiler hotter): it stops before the probe has shown the whole fall.
  **The heater is off for the whole cooldown**, its last
  step included (asked 2026-12-05); the model of the boiler goes on meanwhile with the water that
  goes through, so the heat needed afterwards is known when it is over or stopped. It also stops after 300 ml (`COOLDOWN_MAX_ML`: **close the
  steam wand before leaving the mode**, or the water comes out of it), after 140 s, or without a valid probe. **Without water** (less
  than 1 ml in the first 3.5 s of any pulse: the tank may run dry on the way) it stops and the drop blinks, as after an extraction, until a
  push of the start / stop button. A push of the start / stop button stops it (and starts nothing), and so does entering the steaming mode
  again. The data flash is not written while it runs. If the boiler is cool already (a short steaming) there is no pulse, only the last step. The values
  started as first guesses and work on the machine (2026-12-04); in case of undershoot: a larger margin or a longer rest.
  **The last step**: when the probe is where it must be, the pump runs for 20 s more (`COOLDOWN_RINSE_MS`) with the valve CLOSED, so the
  water can only go out through the OPV valve and the Out flow sensor on its return, which it cools (steam came back there once and melted the
  previous sensor, the Digmesa is rated 100 °C). It needs no probe, stops the same way without water (the drop blinks) and by a push of the
  start / stop button; the cooldown screen stays until it is over. It also comes after a short steaming (the boiler already cool).
  **The screen** stays the one of the steaming mode, with the measured temperature and no label: only the falling temperature and the heater dot, off, tell it; the turns of the encoder
  and the select button do nothing meanwhile. The real screen comes back when it is over (or stopped). At the start, the water that meets
  the hot boiler spits steam at the grouphead for a few seconds: take the portafilter off, or at least without fresh coffee in it.
- **Forgotten**: after 5 minutes without any action (`STEAM_TIMEOUT_MINUTES`; the start / stop button counts as an action) the
  machine leaves the steaming mode by itself, through the cooldown as when the switch is opened (the drip tray gets the water), even with the switch still closed.

![steaming](images/steaming-pressure.png) ![cooldown](images/cooldown-pressure.png)

### After an extraction

The final volume and duration stay on the screen for 30 s, then the target values come back (they do not blink). A turn of the
encoder to the right meanwhile opens the profile screen, to the left it shows the [coffee before](#the-past-coffees); CAL (weight of the cup) is set in the settings mode, see
[calibration](#-cup-volume-and-calibration).

The final volume is shown **to the tenth**, "36.5 ml" as "36.4 g" for a weighed extraction: the number the journal keeps
(`cup`), without another rounding. It has the same look while the water runs (pre-infusion, extraction, wait, warm up), so nothing moves at the stop; it is then
counted, and so drawn, every `VOLUME_PERIOD_MS` (250 ms), and the last value is shown in the pass of the stop. What is set is in whole ml:
the target at rest ("40 ml" becomes "0.0 ml" at the push), the settings. The water left to send in the pre-infusion (tag PRE) is rounded up to
the tenth: 0.0 is not shown while some is still to come. The right edge of PRE is
the one of the "l" of "ml": the tag moves with the unit when the number gets a digit longer or shorter (10.0 -> 9.9), and is not drawn again otherwise. "36.5 ml" is the widest
value of the row: its number starts 2 px further left and its unit is 3 px closer than those of a whole volume, so "99.9 ml" ends at
96 px from the middle (`VOLUME_TENTHS_X`, `VOLUME_TENTHS_UNIT_DX`). From 100 ml on the whole number is in small digits.

During these 30 s the temperature row gives its place to a small **graph of the pressure** of the extraction (184 x 36 px, 3 px per
bar, 12 bar at the top, a dotted line at 9 bar), as wide as the round screen allows: it is cut by the circle of 104 px of radius
of the content (`CONTENT_RADIUS`), 8 px from the ring, so its upper corners are missing (x 28 to 211, y 55 to 90). Its width is the whole recorded extraction, tail included (one sample every
`CURVE_SAMPLE_MS`, 90 s at most). It is shown at the stop, with the room of the tail empty on the right. The tail then grows with each sample while
the last drops are counted (2 s, 5 s with the scale), and what is already drawn does not move (asked by the user 2026-12-24); the progress arc closes around it, in the same time. While it grows, a
**cream dot** sits on its last sample (`GRAPH_DOT_SIZE` = 5 px, 0 = none, [picture](images/auto-result-tail.png)), cut by the same circle of 104 px; near 0 bar it goes up to 3 px under the graph.
It goes when the curve is finished: a finished result and a past coffee have none. Only a count
that ends early (the cup taken off the scale) has the graph drawn again, over the whole width. It does not fade: it is drawn, and erased, at once; the temperature row that
comes back fades in as the other rows do.

Under the line, a **grey area** is the **setpoint of the pressure**: what the profile asked for, sample by sample, to see how the machine
followed it (asked by the user 2026-12-23). It is there only while a phase regulates the pressure: during the ramp and the hold at 9 bar
of "Adaptive" (its last phase regulates the flow), from the end of the filling to the stop with "Flat", never with "Ascaso", "Bloom",
"Manual" and "Time". It is recorded with the curve, nothing is read for it.

The temperature row is kept instead of the graph:

- without a pressure to show (no transducer, a fault of it during the whole extraction, a curve of less than two samples);
- on a fault of the temperature probe: "ERR" is more important;
- in the steaming mode.

**The settings mode ends the result** (asked by the user 2026-12-24): at its entry the graph goes and the temperature, the target and 0 s come
back, as at the end of the 30 s, so the mode looks the same as from the rest screen. Nothing of the result comes back at the exit. Only the
screen changes: the last drops are still counted if they were, the journal, the curve and what is learned are the same, and CAL is offered.
A turn to the left then recalls this coffee with its graph.

A flush over the result: the graph goes at once and the temperature row fades in, for the time of the flush. Then the row fades out and the result
comes back with its graph (not once the settings mode has ended it).

### The past coffees

At rest, a **turn of the encoder to the left** shows the last coffee that reached its target again as its result looked: its weight (g) or
volume (ml), its duration, the graph of its pressure and, in grey, its setpoint (asked by the user 2026-12-23), with [its scale](#the-scale-of-a-coffee) on the ring.

<img src="images/past-coffee.png" width="200">

Two small dim lines over the graph say which coffee it is: its **number in the journal** ("#245", the one of the journal page; it goes
from 0 to 255, then starts again) and, under it, the **name of the profile** it ran, as the profile screen shows it. A profile this firmware does not have
leaves the number alone. The lines (`FontTopName`, 12 px, 9/16 of the way from the background to the color of the text) are drawn and
erased with the graph, at once, without a fade; the result of a coffee just made does not have them. They replace the name of
the profile in use at the top of the screen, which comes back when they go. The corners of the number are at
99 px from the middle, 13 px inside the ring. On a fault of the temperature probe "ERR" takes the place of the graph and of the lines.

- Each further click to the left shows the coffee before; the oldest one stays. A click to the right goes back towards the most
  recent, and one more from there goes back to the rest screen. The profile screen does not open in the same gesture: the turns to the
  right do nothing until they have paused for `PAST_COFFEE_TURN_END_MS` (500 ms).
- Over the result of a coffee just made, that result is the first place of the list: a click to the left shows the coffee before it.
  The result itself does not come back as such: to the right, it is shown as a past coffee. A result that is not in the list (stopped by
  hand, for example) has no place in it: the click to the left shows the most recent of the list, and to the right comes the rest screen.
- It stays 30 s after the last action (`PAST_COFFEE_SHOW_MS`). A **short push of the encoder** closes it at once, without a tare.
- Any other gesture closes it and does what it does at rest: the start button starts a coffee in the pass of the push, the select button
  the flush, a long push of the encoder opens the settings mode, the steam switch the steaming mode. Settings changed from the phone
  close it too.
- The list: the extractions of the [journal](#the-journal-of-the-last-extractions) that **went to their end**: the target reached (reason `TARGET`), or the
  last phase of the profile over (`TIMER`: the 80 s of the last one of "Adaptive"), whose
  pressure curve is still in the data flash, of 10 s or more (`PAST_COFFEE_MIN_SECONDS`), whatever the profile. Without any, a turn to
  the left does nothing.
- The others (stopped by the button, no water, maximum time, dimmer, overpressure) are skipped as if they were not there, so the
  numbers may jump: #248, then #245. It is the rule of the box "only complete coffees" of the journal page, but always on: the machine has
  no setting for it and does not follow the box. Such a coffee still shows its own result and graph for 30 s at its end, and stays in the
  journal (asked by the user 2026-12-24).

Its volume is to the tenth, as its result: "36.4 g" for a weighed coffee, "36.5 ml" for one counted by the flow sensors.
Two things differ from the result: the unit is the one the extraction started with (a scale lost on the way still gives g), and the weight
and the battery of a scale that is connected are hidden meanwhile.

The coffee is read once the turns have paused for `PAST_COFFEE_SETTLE_MS` (70 ms), so a quick turn reads only the one it stops on. The
list, then the coffee (its pressures and its setpoints), are each read in a pass of their own (`PastCoffees`, entry `recall` of the line `TASKS`), then
drawn in another one, with the pump off; no block of the data flash is written in any of these passes.

### Flush and cup warming

Neither is part of an extraction; both are asked with the select button when nothing runs (not in the steaming mode, nor
after a no-water error), and a push of either button stops them.

- **Flush** (push): pump on, valve open for the flush time; the duration field counts down with the tag FLUSH and the volume field shows
  the water of the flush, from 0.0 ml, whatever the profile ("Manual" and "Time" too; ["Clean"](#the-cleaning-program) has no flush). At its end the target comes back at once: that water counts for nothing. While weights arrive, the field
  is the display of the scale as ever, but with "Clean". Over the result of an extraction, its volume stays on the screen instead, and its duration comes back afterwards.
- **Warm** (long or double push; the pump of the flush started by the push keeps running, the water of that flush is part of the warm up volume:
  the number goes on without a jump, and so does the progress arc, from where it was; the duration also counts from the
  start of that flush;
  the tag WARM blinks after the duration): pump on, valve open until the warm up volume (In − Out, no loss removed) has entered, the pump
  stopping a little early as in an extraction. The screen follows the volume and the time as in AUTO; at the end the
  target volume and 0 s come back at once. The no-water safety applies. Not in the journal, nothing is learned from it, and CAL is withdrawn. It is refused
  during the 2 s in which the water of the last stop is still counted.

### The cleaning program

"Clean" is the last profile of the list, after the coffees: a backflush with a **blind basket** (the one without holes). Five times, the
pump holds 9 bar against the blind basket for 10 s, then the valve lets that water out through the drain for 10 s: 90 s in all.

1. Put the detergent in the blind basket, lock the portafilter, turn the encoder to the right to the end of the list ("Clean") and push it.
2. Push the start button. The machine stops by itself after the fifth cycle.
3. Take the portafilter off, rinse the basket, lock it again without detergent.
4. Push the start button **again**: the same program, with clear water. Clean is still chosen, there is nothing else to do.

- **On the screen:** a layout of its own, **without the temperature** nor the dot of the heater, in two rows of large digits (decided by the user 2026-12-28): **the steps** beside
  the drop, over **the time left** beside the clock; the arc makes a circle for each phase, the pauses too, the name Clean. "3/5" with the orange tag **PUMP** between the two rows while the pump
  pushes for the third time, then "3/5" with **WAIT** in the pause after it. Both numbers come from
  the phases of the profile: the steps are those with the pump on. At rest "0/5" without a tag. The row of the steps fades with its tag, as for the other tags. No graph, and
  nothing of it is kept at the end, reached or not: the screen goes back at once to "0/5" and 90 s, ready to start.
- **With the scale** nothing changes: neither its weight nor its battery is shown while Clean is chosen.
- **The temperature is on the steaming screen** and during its cooldown, the same as with any profile. A [past coffee](#the-past-coffees) recalled over Clean has the layout of its own
  result: the backlight goes dark between the two layouts, as for the screen of the profiles (`PROFILE_FADE_OUT_MS`, `PROFILE_FADE_IN_MS`).
- **To pause it:** the start button: pump off at once, then the valve, which releases the pressure. The steps, the time left and the arc stand still, with the orange tag **PAUSE**.
  The next push resumes it: same phase, same time left; in a PUMP phase the pressure is built again in that time. A PUMP phase that was paused never says "No basket", the next one does.
- **To end it:** pause it, then a push of the **select button** (no water comes with it, nor with a second push), or `g stop` at any time, or **another profile**: in the pause a turn of the encoder to the right
  opens the profile screen, and the program is ended for good if that screen closes on another profile (a push, or 2.5 s without a turn). Closed on Clean, it is still paused where it was.
  The start button on that screen resumes Clean, or starts the profile shown; the select button ends the program and sends no water. A turn to the left does nothing in the pause. While the
  program runs, the select button and the encoder do nothing.
- **A pause nobody ends** ends the program after 5 min (`NO_WATER_PAUSE_MAX_MS`), without an error; then the standby comes as usual. In the pause an overpressure and the
  ON/OFF switch end it too; a restart asked by the network waits for its end.
- **A fault of the temperature probe** is not said on this screen, cleaning needs no heat. "ERR" is there as soon as a coffee profile, a past coffee or the steaming screen is shown.
- **"No basket"**, in orange in place of the name: the pressure was under 5 bar (`UTILITY_PRESSURE_BAR`) at the end of the 10 s of a pressurise phase. The blind basket was
  forgotten, or it leaks: the program ends there. The words go at the next start, or when another profile is chosen.
- **Without the pressure transducer** (unplugged or faulty, also in the middle of the program) it works all the same (decided by the owner 2027-01-02): see [below](#without-the-pressure-transducer).
- **No water in the tank:** no flow is normal against a blind basket while the pressure is up. No flow under 5 bar is the no-water error, the
  drop blinks: a push of the start button clears it, another one starts the program from its beginning. It is stopped, not paused as a coffee is: the steps are back at "0/5".
- **It is not a coffee:** nothing in the journal, no curve, no tare, no stop on the weight nor on the volume, no last drops, nothing learned, no CAL. The scale may
  stay on. Only an overpressure is written, as for a flush.
- **It is chosen for the moment:** after a standby or a restart the coffee profile used before is back, so that nobody starts a cleaning
  in place of a coffee in the morning. Nothing of the choice is written in the data flash.
- **Settings:** it has none, so the settings mode does not open: a long push of the encoder does nothing, without the arc of the hold. The boiler keeps the temperature of the coffee profile used before.
- **Select button:** nothing, however it is pushed (short, long or double): no flush and no cup warming with Clean, the blind basket may be in place (decided by the user 2026-12-29). Its only work is to
  end a paused program. `g flush` answers `ERR no flush with a cleaning program`, `g warm` `ERR no warm up with a cleaning program`. Choose a coffee profile to flush.
- **Steam switch:** nothing either, with Clean or Descale chosen (decided by the owner 2027-01-02): the cooldown that follows the steam runs the pump at full power, against the blind basket if it is in place.
  `g steam 1` answers `ERR no steam with a cleaning program`. Choose a coffee profile, then move the switch again.
  The line `s` has no profile Clean, but says `UTILITY Clean` while it is chosen.

#### Without the pressure transducer

"Clean" and "Descale" then work on the flow sensors. When the water has no way out (the blind basket, or the steam wand closed), the pump only sends it back through the OPV: In - Out falls to about 0.

- **Blocked** is: In - Out under 0.5 ml/s over 2 s (`BLOCKED_NET_ML`, `BLOCKED_MS`), once the pump has taken 2 ml from the tank. It takes the place of "5 bar or more" everywhere: the basket is there, the wand
  is closed. Measured 2027-01-02, cold: -0.35 to 0 ml/s blocked, 1.5 to 2 while the grouphead fills.
- **The pump stays at 60 %** (`UTILITY_BLIND_LEVEL`): 8.6 to 8.8 bar against a blind basket, under the opening of the OPV. **The overpressure safety sees nothing.**
- **A phase that pumps may last three times its duration** (`UTILITY_BLIND_STRETCH`), as the pump is slower. "Clean": about 20 s for the first PUMP and not 10, as 40 ml fill the grouphead first; the phase
  ends once the basket holds, after its 10 s at least. Meanwhile the time left stands still and the circle is closed. "No basket" comes after 30 s. "Descale": "Low flow" under about 1 ml/s and no longer 3.
- **Lost in the middle**, the program goes on in this way; back, a phase that regulates the pressure does so again, and a phase at a fixed level keeps 60 % to its end.
- **An empty tank** looks like a closed way, In and Out both at 0. Empty when the pump starts, it is the no-water error or the blinking drop, as usual. Emptied while the pump runs: "Clean" takes it for the basket and
  finds it at its next PUMP (the pump runs dry until then, about 10 s); "Descale" says "Open wand", and the drop after the next push. The other way round, with an OPV that lets nothing back, a wand still closed at the push after "Open wand" gives the
  drop: the pressure is held, no water goes in. In the rinse of the grouphead ("Descale") the drop blinks after 5 s at most, as with the transducer.

### The descaling program

"Descale" comes after "Clean" at the end of the list: it descales the boiler. The water goes out by the **steam wand, opened by hand**, the valve of the grouphead
closed; the last 150 ml rinse the grouphead, the wand closed. **The boiler is not heated** from the start to the end. Follow the notices of the machine and of the descaler: nothing here says that the maker of the machine approves
this way of descaling. **Not tried on the machine yet** ([the trials to do](TRIALS.md#the-descaling-program-none-done)).

1. Fill the tank with the descaler (**at least 1.4 l**: the program takes 1.3 l), turn the encoder to the right to the end of the list ("Descale") and push it.
2. Put a container of 2 l or more under the steam wand, **open the wand**, and push the start button.
3. The machine pumps 650 ml, lets them soak for 10 min, pumps 650 ml more and lets them soak for 10 min.
4. **"Fill tank"**: it waits for you, without a time limit. Empty the tank, rinse it, fill it with clear water (the rinse takes 1.8 l: a full tank), empty the container.
5. Push the start button (not in the first 1.5 s of "Fill tank": that push is ignored): the machine rinses with 900 ml, lets the pump
   rest for 1 min (WAIT: it is not over, **leave the wand open**), rinses with 900 ml more by itself, then waits again.
6. **"Close wand"**: it waits for you, without a time limit. **Close the wand**, put clear water in the tank again (the rinse has emptied it), leave the grouphead free (no blind basket)
   with a container under it.
7. Push the start button (not in the first 1.5 s either): the valve opens, 150 ml rinse the grouphead, then the program stops by itself. The machine cannot tell a wand left open here: part
   of the water would go out by it.

The volumes are for the boiler of the machine, about 325 ml (figure of the sellers, not measured): twice the boiler for each volume of descaler, 5.5 times for the rinse. If the water mixes
well in it, 98 % of what is in the boiler is descaler after the second volume, and about 0.4 % of it is left after the rinse.

> [!WARNING]
> Once started, **the machine is locked in "Descale" until the grouphead is rinsed**: descaler is in the boiler, then in the grouphead. The only other way out is to switch the machine off and on, which
> **leaves descaler in the boiler**: run the whole program again, or at least rinse well, before a coffee or steam.

- **On the screen:** the layout of "Clean". While it pumps, **the ml left** with the tag **PUMP** and the time that has passed in the phase; during a soak or the rest of the pump, the steps ("1/5",
  "2/5", then "3/5") with **WAIT** and the time left of it. The arc makes a circle for each phase, after the water or the time. How long the whole program lasts is not shown.
- **Pauses.** The pump stops and the program waits; a push of the start button makes it go on where it was, and the water already pumped counts.
  - **"Open wand"**: the pressure has reached 5 bar (`UTILITY_PRESSURE_BAR`), the wand is closed. Open it, then push. Still closed, the program pauses again at once.
  - **"Low flow"**: the time of a phase that pumps (200 s for 650 ml, 300 s for 900 ml, 90 s for the 150 ml of the grouphead) is over before its water. A push gives a whole time again for what is left.
  - **Empty tank**: the drop blinks, the name stays. Fill the tank, then push.
  - **A blind basket left in the grouphead**: the pump holds 4 bar at most there, no water goes through, and it pauses as for an empty tank or a low flow. Take it out, then push.
  - **By hand**: the start button, at any time, as with "Clean".
- **A pause waits as long as needed**, as "Fill tank" and "Close wand": the 5 min of "Clean" do not apply, and the standby does not come.
- **While it is locked, only the start button does something**: pause, resume, start of the rinse. No other profile, flush, warm up, steam, setting, calibration nor valve by hand; the steam
  switch moved meanwhile is ignored (move it again after the end). The screen does not say why. The console does: `ERR descaling: switch off and on to leave`; `g stop` pauses a phase that runs.
- **"Error"**: a fault (pump dimmer silent, buttons lost). In any phase, a soak too, the program is **paused where it was**: the pump stops, the water already pumped
  counts. Nothing starts again by itself: once the fault is gone, push the start button; until then the push does nothing. "Error" stays until that push; in "Fill tank" and "Close wand" it stays only as
  long as the fault, then they are back. Which fault: `g stop` or `g start` on the console ("pump dimmer fault"). A lost transducer is not one: [without it](#without-the-pressure-transducer).
- **An overpressure** (12 bar) ends the program: nothing starts until the machine is switched off and on, as ever.
- **Never update the Nano R4 during a descale**: it restarts, which releases the lock.
- **Do not start it just after steaming**: let the boiler cool first.
- **Released** at the end of the rinse of the grouphead: everything is as before, the heater too. The lock is in the RAM only: any restart releases it (the switch, a new firmware sent to the Nano R4, the
  watchdog). On the ESP32 board a restart asked by the network waits for the end of the lock.
- **As "Clean"** for the rest: it works [without the pressure transducer](#without-the-pressure-transducer), it is not a coffee (nothing kept or learned, the scale unused), it has no settings, no flush and
  no warm up. Before its first start, leave it as any profile.

### The journal of the last extractions

The machine keeps in its EEPROM a **journal of the last 49 AUTO extractions** (a ring: the oldest one is overwritten). The MANUAL
extractions are not kept; an AUTO extraction is, whichever phase it ended in (pre-infusion included). It is there to understand an
extraction that went wrong (a cup of 12 ml instead of 40): how it ended, and what the sensors counted. Nothing in the machine shows
or uses it. One entry is made per extraction when its values are final (a few seconds after the stop, the water that still
comes is then counted) and written to the EEPROM when nothing runs any more (never while the pump may have to stop; the
temperature at the end is the one of that moment), so a power cut in the middle loses that extraction only.

| Field | Meaning |
|---|---|
| #number | the sequence number of the extraction (it wraps at 256): it gives the order |
| reason | why it ended: `TARGET` (the volume was reached), `USER` (the start / stop button), `NO_WATER` (no-flow safety), `MAX_TIME` (`DURATION_MAX`), `TIMER` (the last phase of the profile is over: a complete coffee), `DIMMER` (the pump dimmer stopped answering), `OVERPRESSURE` (the pressure safety) |
| phase | in which phase it ended: `PRE` (pre-infusion), `WAIT` or `RUN` (main extraction) |
| tgt, pre, wait | the settings it used: the target volume, the pre-infusion volume and the wait time |
| duration | seconds from the start |
| in, out, net | the water counted by the In and the Out sensor (ml), and In − Out |
| loss, cup | the loss used, and the final volume in the cup, to the nearest tenth: In − Out − loss in ml, or the weight in g of an extraction weighed by the scale. A line read before 2026-12-23 has no decimal |
| cal | the cup weight entered in the CAL parameter and validated (g = ml); written afterwards into the entry of that extraction, only if the weight was changed, otherwise nothing (0 in the EEPROM, not printed) |
| delay | the delay of the stop before the target used (seconds of flow; 2.55 stands for 2.55 s or more, which only the delay of the scale reaches) |
| temperatures | the temperature shown at the start of the extraction and when the entry was written (a few seconds after the end), °C |
| pass | the longest pass of the loop while the pump ran (the pump regulation is due every 50 ms), in steps of 2 ms, 6 bits (up to 126 ms); at the very end of the line: `\| pass 16 ms` (since 2026-12-09; the entries before it, and the extractions without it, say nothing). Kept in the free bits of the entry: same layout, no `journal_clear` |

**Reading it.** The machine answers the letter `j` on its USB serial line (115200 baud) with the journal, one line per extraction. It
says nothing by itself, and reading writes nothing: nothing has to be flashed. With any serial monitor, type `j` (and Enter):

```
pio device monitor                     # (or any serial monitor, 115200 baud), then type j
```

The letter `v` prints the **version** of the firmware, `VERSION <short git hash>[+dirty] <date and time of that commit>` (for example
`VERSION 0ffdb6d+dirty 2026-12-09 18:42`): `tools/version.py` writes it at the build of `nano_r4` into `src/version_generated.h` (not
committed), `src/Version.h` gives `unknown` without it. The firmware image also holds it as the text `COFFEE_VERSION=<version>`, so
that the ESP32 bridge knows the version of an image before it writes it. A second line gives the time since the R4 started,
`UPTIME 0 d 3 h 12 min 5 s (11525 s)` (from `millis()`: it starts again from zero after 49 days).

The line `g` makes [the gestures of the user](#the-gestures-from-afar-the-console-line-g): it runs the pump.

The letter `p` prints one line of the **performance trace** (`src/hw/platform/Perf.{h,cpp}`) and starts it again: the longest pass of the
loop (`CoffeeMachine::update()`, the console included since 2026-12-09; the pass that prints this line counts in the next `p`), the longest drawing (`ScreenController::update()`) and the number and the longest
time of the data flash block operations, all since the previous `p`, for example
`PERF loop avg 0.42 sd 0.31 max 12.3 ms | screen avg 0.10 sd 0.50 max 9.8 ms | flash 3 ops max 45.1 ms | pump 120 passes loop avg 0.40 sd 0.30 max 8.2 ms | pump hist ms <1:100 1-2:15 2-5:4 5-10:1 10-20:0 >=20:0` (the histogram counts the passes with the pump on by duration, to see how often a long one happens, which the mean and the standard deviation do not tell; avg: the mean, sd: the standard deviation, both in ms with two decimals; a measure only adds to a count, a sum and a sum of squares, so it costs nothing to speak of. The last part: the passes that ran while the pump was on, the ones the pressure control depends on; the data flash is never written then, so a flash operation or a long drawing outside an extraction does not show in it). It shows what blocks the loop (the animations and the heater
need a pass every few milliseconds). It writes nothing. The pass that switches the pump on is not counted as a pump pass (it starts
with the pump off). The next line gives the longest time of each task of the loop, all passes and, in brackets, with the pump on:
`TASKS max ms (pump on) | console 3.4 (0.0) | inputs 0.1 (0.0) | pressure 0.0 (0.0) | extraction 0.1 (0.0) | dimmer 0.3 (0.3) | recall 0.0 (0.0) | flash 51.0 (0.0) | probe 0.1 (0.1) | heater 0.1 (0.1) | show 0.2 (0.2) | screen 143.0 (18.0) | graph 0.0 (0.0) | ring 2.1 (2.1)`
(`TaskScope` in `Perf.h` around each step of `CoffeeMachine::update()`; it shows which task makes a long pass). `graph` is the drawing of
the pressure alone (in live, of the result or of a past coffee), a part of `screen` (without the erasing of the ring, nor the other rows); `ring` is the ring around the screen alone, in the same way (progress arc, settings mode). To read it after a coffee: `p`
once before the coffee (it starts the maxima again), the coffee, then `p` ONCE when the last drops are counted (2 s after the stop, 5 s
with the scale): `graph` is the longest of its drawings, the whole graph at the stop (the steps of its tail are short); its second number is the longest one with the pump on, a part of the graph in live. `recall` is the longest reading of the data flash for the [past coffees](#the-past-coffees)
(its second number stays 0.0: never with the pump on), and their drawings count in `graph`: `p`, one turn to the left, `p` gives those of a recall. Through the bridge: `POST /command?c=p` may end at the line `PERF`; the line `TASKS`
is then in `/console?since=0`, the last one. The line after it says what the stack and the heap have used of the RAM since the start
(`src/hw/platform/MemoryUse.h`; `p` does not start it again, only a reboot does):
`STACK used 2480 B (reserved 1024) | heap 700 B (max 2100, reserved 8192) | free between 6868 B` (the figures are an example). **`free between`
is the one to watch**: the bytes that neither the stack, which grows down, nor the heap, which grows up, has ever touched. At 0 they
have met and the memory is corrupted. Under 2000 B (`MEMORY_LOW_BYTES`, `Tuning.h`) the line ends with ` | LOW`, at 0 with ` | LOW, THEY HAVE MET`:
a word to be seen, nothing else reacts to it. A stack over its `reserved` is not an error by itself: that number of the linker script limits
nothing. `heap` is what is allocated now, `max` the highest it has been. It is a record of what HAS happened, not of the worst that can: to read it
after the gestures that go deep (a coffee up to its graph, a past coffee, a settings change, a journal). The answer to `p` itself uses over 1 KB of
stack. What ran before `setup()` is not seen. The host tests and the simulator measure nothing and have no such line. A further line says what the temperature probe gave since the previous `p`:
`PROBE ok | config 0xC1 test 0x00 | 40 readings, 0 faults (bits 0x00), 0 out of range | 93.1 to 93.4 C | last rtd 0x2E4C` (config: the
register of the MAX31865 read back, 0xC1 = bias, continuous conversion, 50 Hz filter; test: the result of its fault detection of the
inputs, run at that moment, the next reading of the probe coming 250 ms after it; the raw temperatures, without the offset; the fault bits of the MAX31865: 0x80 RTD high, 0x40 RTD low, 0x20 / 0x10 REFIN-, 0x08 RTDIN-, 0x04 over / under voltage; a
last rtd of 0x0000 or 0xFFFF means the chip does not answer). On the ESP32, once the screen has its own task: `PROBE ok | not tested, the screen is being drawn: ask again` when the screen has the bus. The line ends with ` | config lost: 0 | longest gap 268 ms | heater cuts since the start: 0`: how many readings since the start were dropped because the chip had lost its configuration, the longest time between two
good readings since the previous `p` (250 ms and a pass; up to 250 ms more after a `p`, which puts the next reading off), and how many times the heater was cut because it was over 1 s. When readings were out of range (`VALID_TEMPERATURE_MIN` / `MAX`,
`src/common/config/Config.h`), one line follows for each of the 8 first ones since the start (the first of them made the probe invalid; they are kept
until the reboot, `p` does not erase them): `PROBE out 1/7 | 12 s | rtd 0x0000 | 0.0 ohm | -245.0 C` (first of 7 seen since the start,
12 s after it, the raw register, the resistance and the temperature of the conversion, approximate that far out). The last line gives why the board restarted, for the last 8 starts, the last
one first, e.g. `BOOT watchdog, power-on, power-on` (`power-on`, `low voltage`, `watchdog`, `software`, `other (reset button,
upload)`; kept at the start of the EEPROM, written 30 s after the start, not at once: a supply that fails again and again does not wear its block at each try, `src/core/storage/BootLog.h`). A restart by the watchdog also says
where the loop was and which command of the console came last, e.g. `watchdog (in screen, last command j)`; inside the console it names the call: `usb room`, `usb write`, `usb flush` or
`journal read`. The console never waits long
for the other end: it writes no more than the USB buffer takes, and the wait for room in it is a budget of the PASS of the main loop
(`src/hw/platform/ConsoleOut.h`, `consolePassStart()` at the top of `CoffeeMachine::update()`), shared by every answer and line the pass
prints (one pass answers every letter that came: waits counted per answer added up). A pass waits **1 s in all** at rest
(`CONSOLE_PASS_IDLE_MS`; the heater relay keeps its state meanwhile) and **100 ms in all** while the pump may run
(`CONSOLE_PASS_BUSY_MS`; the pump is not regulated and the overpressure not checked meanwhile), whatever the reader does (stalled, or
taking a byte now and then); once the budget is spent, the rest of what the pass prints is dropped at once. Which of the two applies is
the state when each answer starts (`consoleStart(idle)`): the first line of a step of the pressure calibration and the `TARE` of a
start, printed in the pass that switches the pump on, get the short one. A reader that keeps up loses nothing (the longest answers,
`s` and `p`, are under 1 KB and go out without any wait; `j` goes out a little per pass and never waits); a reader slower than
about 1 KB a second loses the end of what a pass prints, and may get the start of a line without its end. The console does not feed
the watchdog: no pass comes near `WATCHDOG_MS`, so a loop that hangs in the USB is still reset.

The answer to `j` (about 20 to 40 KB) is NOT written in one go, which kept the loop about 700 ms and would have stalled the pressure
regulation and the weights of the scale during an extraction: `SerialConsole::continueJournal()` writes a little in each pass, only what
the USB buffer takes at once and 2 ms at most, with at most one search of a curve in the data flash per pass. The text is the same. The
longest console pass while the journal goes out is about 29 ms (measured 2026-12-09): the checksum of one curve read from the data
flash, about 21 ms (the data flash reads about 23 µs a byte), and the walk of the chain about 5 ms. While the journal is sent the passes
alternate: the journal goes on in one, the screen draws in the next (`CoffeeMachine::oddPass_`), so that the two longest tasks
(~29 ms and up to ~26 ms) never add up in one pass beyond the 50 ms of the pump regulation; each waits less than a millisecond. Another line of the machine meanwhile (the
answer to `p`, a TARE) first ends the journal line being written, then the journal goes on. A host that reads nothing for 2 s drops the
rest of the journal.

**The samples of an extraction** (`src/core/control/LiveSamples.h`, their text `src/console/ConsoleEvents.h`, 2026-12-26). Without being asked, the machine prints its measures every
100 ms (`LIVE_SAMPLE_MS`) while an extraction that goes to the journal runs, for the bridge to keep; the R4 keeps nothing of them. They cover the
span of the [flow curves](#the-journal-of-the-last-extractions): from the push to the end of the drops, 90 s at most, nothing during a pause. One line each, whole numbers:

```
S <ms> <in> <out> <bar> <g> <pump> <setpoint> <celsius> <heat>
S 12300 5210 1874 902 184 85 90 931 40
```

`ms`: since the start, without the pauses (`S 0 ` = a new extraction); `in`, `out`: the water since the start, hundredths of ml (the sensors are
read every 250 ms, `FLOW_UPDATE_MS`: these two move by steps); `bar`: hundredths of bar; `g`: the weight in the cup since the start, tenths of g, may be
negative; `pump` and `heat`: %; `setpoint`: of the pressure, tenths of bar; `celsius`: tenths of a degree. `-` for a value that does not exist (no recent weight,
no transducer, no phase that regulates the pressure, no valid temperature).

A sample NEVER waits for the reader: the line goes out whole if the USB buffer has room for it, else it is lost and the `ms` of the next one jump.
None is sent while the journal is (the first one, `S 0`, can be lost like any other). Once the line of the journal and its curve are written, just before `NEWSHOT`:
`S END <n>` (`n`: the number of the coffee in the journal) if it went to its end (`TARGET` or `TIMER`), `S DROP` for any other. When the next
extraction starts before that, the line comes at the start, before its `S 0`. These two may wait, on the budget of the pass, and go out whole or not at all.

**The trace of the boiler regulator** (2026-12-30). The line `t 1` turns it on, `t 0` off, `t` alone says which (`TRACE on` / `TRACE off`, `ERR ...` for anything
else). It is off after a restart, writes nothing and only reads: accepted at any time. While it is on, the machine prints a line for each step of
the [LQG](#the-regulation-of-the-boiler) (every 250 ms), also at rest, in standby and during a cooldown, for its observer to be run again on a PC (`tools/mpc/fetch_trace.py`):

```
T <ms> <steps> <probe> <setpoint> <applied> <asked> <flow> <flags> <d> <m>
T 812300 1 9693 9800 412 385 1840 6 -231 87
```

`ms`: the clock of the machine; `steps`: 1, more after a late pass; `probe` and `setpoint`: hundredths of a degree, at the probe; `applied`: the part of the time the relay
was on since the last step, `asked`: the power the model asks, per mille; `flow`: thousandths of ml/s; `flags`: a sum of 1 the model restarted, 2 heat allowed,
4 the water is heated for, 8 cooldown, 16 probe silent, 32 full power of the steaming mode; `d`, `m`: what the observer has learned, tenths of W and of W per ml/s.
As a sample, a line never waits and none is sent while the journal is: it is lost and `ms` jumps. A restart of the model that was lost is said by the next line. Without a
valid probe there is no line. The bridge takes these lines out of the console and keeps them (`GET /temp`, `bridge/README.md`). The regulation is the same, bit for bit, on or off
(`test_machine_boiler_trace`).

![the journal page](images/journal-page-example.png)

*A coffee with "Adaptive", made by the firmware on the simulator, not a real one. Dashed: the setpoint of the pressure.*

**The simplest way: double-click `web/read_journal.bat`** (at the root of the repository, or open `web/journal_viewer.html` in Chrome or Edge). The page reads the USB serial
port itself (Web Serial API), sends `j`, and draws the journal: the water of each extraction,
the **flow curves** (below), a table, and the text the machine sent. The first time it asks which port is the machine (then it remembers: the next time the journal is read
as soon as the page opens). It closes the port after the answer, so nothing stays blocked; close the serial monitors before.
Opened with `#demo` at the end of its address, the page shows made up extractions without a machine. The box **only complete coffees** keeps, in the charts, the curves, the
table and the note under it, the extractions that went to their end (`TARGET` or `TIMER`) and hides the others (button, no water, maximum time,
dimmer, overpressure), as the [recall on the machine](#the-past-coffees); and the browser
remembers the choice. It is checked until unchecked, and the chart of the water shows the
most recent extraction on the left (2026-12-08).

**Verdict** (2026-12-26). Next to each complete coffee whose curve is still in the journal, and over its chart, with the figure it comes from:
"no resistance" (from 1 bar on, the steady pressure setpoint is missed by more than 3 bar on average, with the pump at 100 % for 3 s at least), "slow"
(the cup over the time since 1 bar is under 1.0 g/s), "fast" (over 1.9 g/s), else "normal". The limits come from the 14 coffees of
2026-12-23 to 26 and are the same for every profile and target: they compare a coffee with those, they do not say if it is good. Without
the scale the figure is in ml/s and rests on the estimated cup. No verdict under 10 g (a rinse) or without the pressure. Channeling is
not judged: no known case to check it against. It is computed on the 500 ms curve (`verdict()`), by the same rule as
[on the screen of the machine](#the-scale-of-a-coffee).

**Water from 1 bar.** For each extraction recorded with the pressure, the page shows In − Out counted only from the moment the pressure
passes 1 bar, and, when the scale weighed the cup, how much that is above the weight. The machine uses the same count without the scale
(2026-12-13): once the pressure has held 1 bar for 0.5 s (after 20 ml at least), the cup is the water counted from there less a small loss,
one per profile (4.4 ml at first, then corrected by the scale or by CAL). Without the pressure sensor, or while the pressure stays under
1 bar, the cup is In − Out − loss as before, with the loss of the settings. The journal keeps in `loss` all the water that is not in the
cup.

While the extraction runs and the pressure, though read, has not held 1 bar, the cup stays at 0 (up to 65 ml of water, with a loss of
20 ml or more): no number that would go back at 1 bar. **From the stop of the pump** the result is In − Out − loss even if 1 bar was
never held (a puck that does not resist), then the last drops are added as for any coffee, and the journal keeps that number
(2026-12-24; it was 0 before). Such a result is an estimate: CAL is not offered, and neither the loss nor the stop delay is corrected.

**The first drop** (`volume/FirstDrop.h`, 2026-12-19, from the study of `tools/first_drop/compte_rendu.md`). The first drop falls a
fairly constant **delay** after 1 bar (1.7 s of standard deviation on 11 weighed coffees), not after a constant volume. The water pumped
between 1 bar and that moment changes with the grind and the dose, and a constant loss cannot follow it: once the learned delay is
reached, the cup gains the difference between the **typical** water of that interval and the water of this coffee (at most 10 ml either
way). A puck that took more water before the drop leaves less in the cup. On the 7 coffees with a sound Out sensor, the error of the
cup went from 2.4 to 1.8 g (standard deviation, each coffee judged with the values learned on the others).
- **Which profiles**: read from the phases as they run, nothing in the JSON (`ShotProfile::countsFirstDrop()`): a volume target (not
  Manual, not Time) and the pump running in every phase. A soak with the pump off (the wait of the menu, Bloom) lets the drop come when
  the puck has drained: a delay after 1 bar says nothing of it. So Adaptive, and Ascaso without wait. The pressure
  transducer is needed too.
- **Learning**, per profile: the scale gives the true drop (cup weight over 0.3 g for 3 s). The first time, its delay after 1 bar and
  the water of that interval are taken as they are; afterwards 0.3 of the difference. A weight entered in CAL corrects only the typical
  water. **Nothing changes before the scale has weighed one coffee of the profile.** Kept in the data flash by slot (two bytes: tenths
  of a second, halves of ml; `FIRST_DROP_ADDRESSES` in `storage/SettingsStore.h`). In the Settings tab of the phone, for a profile that uses
  it: `dropdelay` (s) and `dropvolume` (ml); 0 = not learned, and typing 0 forgets the value (console: `s dropdelay 0`).
- The correction comes at the moment of the drop: the number of the cup can move by a few ml there.

#### The journal on a phone

The Android app "Ascaso connect" shows the same page on a phone, over the Wi-Fi through the bridge: [app/README.md](../../app/README.md).

#### Profile editor

![the profile editor](images/profile-editor.png)

*`adaptive.json` open, its third phase unfolded.*

The tab **Profiles** of the same page (in a browser, from the disk or served by the bridge) makes the JSON file of a profile, phase by phase, with a chart of its
setpoints. It works without the machine and **sends it nothing**: the profiles are compiled into the firmware. It offers what the
firmware does and refuses what `tools/profile_to_header.py` refuses, beside the field at fault; what the converter takes but the
machine would not do as expected is a warning. Open all the files of `docs/profiles` at once to have the next free slot proposed. The
phases are a list under the chart, one of them open at a time (a click on it, or on the chart). The steps from the file to the machine
are in the Help of the tab. The tab is not in the Android app, by the user's decision.

Served by the ESP32 that will replace the Nano R4 (port in progress, never run on a board), the same tab lists the profiles kept in the machine, sends and removes them
("Send to the machine", "Remove from the machine"). What a file made for a GaggiMate lacks is proposed, and written when the user agrees.

Check: `node web/test_profile_editor.js` (at the root, run by `tools/check.sh`).

#### Settings from the phone

The tab **Settings** of the app, and of `web/journal_viewer.html` in Chrome or Edge on a PC, uses the command `s`. It is a line: `s` and a newline lists the settings, one `SET <name> <value> <min> <max> <default>
<lowest>` line each between `SETTINGS` and `END`; `s <name> <value>` changes one and answers `OK <name> <value>` once it is applied
and written, or `ERR <reason>`. A change is refused (`ERR busy`) during an extraction, a flush, a warm up, the steaming mode and
its cooldown; a value outside its limits is refused (`ERR out of range`). `ERR not saved`: the value is applied but a block of the
data flash could not be written, send the line again. The app is not needed: any serial monitor does.

**Each profile keeps its own** brewing temperature, volume, pre-infusion, wait, flow limit, pump level and timeout of the
pre-infusion, and loss (2026-12-08). The list has a line `PROFILE <slot> <1 = chosen on the machine> <name>` per profile, `EDIT <slot>`,
the settings of that profile (only those it uses: `time` for "Time"), with a line `UTILITY Clean` before it while the [cleaning program](#the-cleaning-program) is what the start button starts (it has no settings: those listed are of the coffee profile used before), then `MACHINE` and the settings common to all. `s @<slot>` lists
another profile than the chosen one and `s @<slot> <name> <value>` changes it. The page has a "Profile" choice for that: it
chooses what the page shows, not the profile of the machine. `s @<slot> defaults 1` puts all the settings of that profile, and only those, back to their
defaults and answers `OK defaults 1`: the same as the select button held 3 s in the settings mode, for any profile, on any screen, with the refusals of a
change. What the machine learned (stop delays, loss from 1 bar, first drop) and the settings common to all stay. It is the button **Reset** beside that
choice, which asks for a confirmation, then reads the settings again; with an older firmware the page says that the machine does not know the command. The defaults of
a profile are the values of its JSON. They are stored in the zone of the settings of the EEPROM (8 bytes per slot, with a checksum; the loss with what the machine learned); a profile
without a valid record takes the values of its JSON (the layouts of before the records are no longer read, 2026-12-22).

| Name | Setting | Limits | Default |
|---|---|---|---|
| `temp` | brewing temperature, °C | 85 to 100 | 93 |
| `steamtemp` | steaming temperature, °C | 0 to 150 | 135 |
| `volume` | volume in the cup, ml | 0 to 99 | the profile (40) |
| `preml`, `prewait` | pre-infusion volume (ml; 0 = Off, 51 = Auto), wait after it (s) | 0 to 51, 0 to 30 | the profile (10, 5) |
| `prepump` | level of the pump dimmer in the pre-infusion, % | 0 (the profile) or 44 to 100 | 0 |
| `pretimeout` | timeout of the pre-infusion (volume and Auto), s | 5 to 120 | the profile (30) |
| `flowlimit` | flow limit of the extraction, ml/s | 0 (none) or 0.5 to 8.0 | 0 |
| `pressure` | pressure held by the main extraction, bar ("Flat" only) | 1 to 9 | the profile (6) |
| `flush`, `warm` | flush (s), cup warming water (ml) | 1 to 10, 30 to 100 | 5, 60 |
| `offset` | the probe reads this much above the water at the grouphead, °C | 0 to 15 | 5 |
| `loss` | water that does not end in the cup, ml | 0 to 200 | 50 |
| `standby`, `steamtimeout` | standby, and end of the steaming mode, after this many minutes without action (0 = never) | 0 to 240, 0 to 60 | 30, 5 |
| `screenoff` | the screen goes off this many minutes after the standby began (0 = never) | 0 to 240 | 10 |
| `tankfull`, `tankempty` | [water level of the tank](#the-water-level-of-the-tank-2026-12-23): the distance from the sensor to the water at 100 % and at 0 %, mm. Listed (so shown by the page) only when the sensor was detected, as the next one | 20 to 150, 160 to 450 | 50, 250 |
| `waterlook` | the drop of the screen: 0 = it fills with the level, 1 = the percentage in it | 0 or 1 | 0 |
| `boiler` | 1 = the boiler heats, 0 = it never heats, even after a restart (to leave the machine on during the development); the button "Boiler On/Off" at the top of the home page of the app and of the bridge page switches it (not listed in the Settings tab) | 0 or 1 | 1 |

`prepump`, `pretimeout`, `pressure`, `offset`, `standby`, `screenoff` and `steamtimeout` are only set this way: `TEMPERATURE_OFFSET`,
`STANDBY_MINUTES`, `STANDBY_SCREEN_OFF_MINUTES`, `STEAM_TIMEOUT_MINUTES` of `Config.h` are their defaults (that of `pretimeout` is the duration of the pre-infusion in the profile). They are stored in the zone of the settings of the EEPROM, which
`journal_clear` leaves alone. A low `prepump` may not move any water: the no-water safety then pauses the extraction (the drop blinks, the start button resumes it).

#### The answer of `j`: the entries and the curves

The answer of the machine is `JOURNAL`, one line per extraction, the last one first, then `END`:

```
#12 TARGET  ended in RUN  tgt 60 pre 40 wait 5 | 27 s | in 102.3 out 54.1 net 48.2 loss 36.3 cup 11.9 cal 10 | delay 0.37 | 88 -> 91 C
```

(`cal` only appears when a weight was entered.)

**The flow curves.** For the last AUTO extractions (as many as fit, see below) the machine also keeps how the water flowed: every half second (`CURVE_SAMPLE_MS`,
twice the period of the flow sensors) it records the water that went through the In sensor and through the Out sensor during that half
second, in tenths of ml, from the push until its line is made (the pre-infusion, the wait, the extraction and the water that comes
after the stop; at most `CURVE_SAMPLES` = 180 samples = 90 s: a longer extraction is recorded up to 90 s). They are in the answer of `j`, after the entries, one line per curve
(the number is the one of its entry; the values are tenths of ml per sample):

**The pump and the flow to the cup** (2026-12-08). The curve also holds the level of the pump at the end of each sample (%, 0 =
stopped), printed last as `| pump 100,100,42...`; the page draws it in a small chart of its own. The page also draws the **flow to the
cup**, In less Out (never under 0): computed, not measured, so at the start it includes the water that fills the puck. The curves made
before that date have no pump.

**The setpoint of the pressure** (2026-12-12). The curve also holds the setpoint of the pressure at the end of each sample (tenths of bar, 0
where no phase regulates the pressure: only a PRESSURE pump counts, not the pressure limit of a flow phase), printed after the pump as
`| setpoint 0,0,90...`; the page draws it as a dashed line on the pressure. It is there to judge the regulation (PRESSURE_KP / KI): a
curve of 90 s then took 1086 bytes in the EEPROM. The curves made before that date have no setpoint.

**The temperature and the heater** (2026-12-14). The curve also holds, every half second, the temperature shown (probe - offset, steps of
0.5 °C) and the power asked of the heater (%, the time on in the window of 1 s, not the state of the relay): `| temp 930,935... | heat 0,100...`
(tenths of °C, 0 = no reading). The page draws both under the pump. They are there to judge the temperature regulation: a curve of 90 s with
everything now takes 1446 bytes (4 curves of that length fit; 14 of 30 s). The curves made before have neither, and stay readable.

**With the scale**, the curve of a weighed extraction also holds the weight in the cup (since the start), and the page draws it in
place of the volume Out (which stays near 0 without coffee: nothing goes back through the OPV without pressure). It has the weight
for the first 60 s; a longer extraction has less of it (it shares the slot with In and Out). The extractions made before 2026-12-05
have no weight.

```
CURVE #12 500 ms 84 | in 0,5,14,20,... | out 0,0,0,2,...
```

The viewer draws one extraction at a time (choose it in the list): the **flow In** and the **flow Out** (ml/s) in one chart, the **volume
that came out** (ml) under it, on the same time axis, with a dashed line where the extraction ended (the stop of the pump), a box with the
values when the mouse is on a chart, and a switch to smooth the flows over 1.5 s (a sample is good to 0.2 ml/s: the pulses of the In
sensor are 0.08 ml each). `tools/journal/journal_view.py` ignores these lines.

The curves are in the EEPROM right after the entries of the journal (the data flash of the R4 holds 8 KB), as a **chain of records of
variable length** (since 2026-12-06, asked by the user: everything of every curve kept, as many curves as possible). Each curve is a
record written **just after the previous one**: a short extraction takes little room. A record is a header of 6 bytes (the number of
the entry, the number of samples, the flags weighed / pressure, the address of the previous record, a CRC-8 of all of it and of the
data) and the data: In and Out of each sample, then the pressure of each sample, then the change of the weight of each sample. When the
next record does not fit before the end of the area it starts again at its beginning, over the oldest curves. The address of the newest
record (the head of the chain) is at 22..23; it is written last, once the record is whole. The curves are read backwards from it, each
record pointing to the one before; a record that was overwritten, cut by a power failure or comes from an older layout ends the chain
(its checksum, its place or its number do not match): a curve is either whole or absent, never misread. If the newest one is damaged
the history of the curves is lost (accepted by the user), not the entries.

How many curves fit in the 7025 bytes (one sample per 500 ms, 6 bytes a sample, plus 1 with the pressure and 1 with the scale):

| Extraction | Bytes | Curves kept |
|---|---|---|
| 30 s | 366 | 19 |
| 30 s, with the pressure or the scale | 426 | 16 |
| 30 s, with the pressure and the scale | 486 | 14 |
| 45 s, with the pressure or the scale | 636 | 11 |
| 90 s (the longest), pressure and scale | 1446 | 4 |

A curve is written once the extraction is over (the pump is never delayed by the flash), by the passes of the main loop that follow the
journal entry, **one block operation of the data flash per pass**: the parts of the record in the 1 KB blocks after the one of its
header first (one or two, when it spans several), then the block of its header, then the head (in another block). The samples are kept
in RAM during the extraction (1440 bytes, `FlowRecorder`).

**A graphical view.** `tools/journal/journal_view.py` turns that text into one HTML page (no dependency, no network, light and dark themes): the water
of each extraction (the volume in the cup, the loss and the Out water, with a tick for the target, and how each one ended: target reached,
button, no water, maximum duration), the duration, the temperatures, and a table. Hover a bar for the details.

```
python tools/journal/journal_view.py dump.txt      # the text printed by the machine, saved from a serial monitor
python tools/journal/journal_view.py --port COM12  # or ask the machine itself (pip install pyserial; close the other serial monitors)
python tools/journal/journal_view.py --demo        # an example with made up extractions
```

It writes `journal.html` (`-o` to change the name); open it in a browser.

![journal view](images/journal-view-example.png)

*The picture is the example (made up extractions), not a real machine.*

An entry is 20 bytes, one byte per value (the In and Out volumes and the cup in tenths of ml, or of g, on two bytes, the loss in whole ml, up to 255). The map of the EEPROM (8192 bytes; the layout is in
`src/core/storage/FlashMap.h`):

| Addresses | Content |
|---|---|
| 0 .. 16 | the log of the restarts |
| 22 .. 23 | the address of the newest curve (the head of the chain) |
| 24 | the next slot of the journal |
| 25 .. 1004 | the 49 entries of the journal (20 bytes each) |
| 1024 .. 1151 | what the machine LEARNED: the stop delay of the scale, then for each profile its stop delay, its loss, its loss from 1 bar and its first drop (12 bytes per slot) |
| 1152 .. 8063 | the curves: records of variable length one after the other (6 bytes of header, then 6 to 8 bytes per sample) |
| 8064 .. 8191 | the SETTINGS: those of the machine, those of the phone, the zero of the pressure and the pressure of the OPV, the values of each profile (8 bytes per slot) |

The rest is free. A write erases and programs a whole block of 1 KB, and a power cut during it can lose the block: so what is written
after every extraction (the journal in the block 0, what was learned in the block 1) is not in the block of the settings (the block 7),
which is written only when a setting is changed. The curves go round the blocks 1 to 7: each is written once in several extractions.
The loss of a profile is one of its settings, but the machine corrects it after a weighed cup: it is kept with what was learned.
An extraction writes its line (one block operation), what it taught (one, whatever the number of values), the loss if it was
corrected (one) and its curve (two to four).

**Every byte of it, as a picture: [`flash_map.html`](flash_map.html)** (to open in a browser). It is generated by `./tools/mapping/flash_map.sh` from
what the firmware really writes (`test/test_flash_map.cpp`), and only rewritten when the map changed; the tests fail when it is out of date.

**A new layout loses nothing:** there is no migration in the firmware (a zone of another layout takes its defaults), the values are
carried through the console. `python tools/mapping/flash_backup.py save <folder>` before flashing (the settings and the learned values of
every profile, the pressure of the OPV, and the journal as text), `python tools/mapping/flash_backup.py restore <folder>` after: it sets every
value again, reads them back and says what differs. An answer cut on the way stops both, with an error. Not carried: the profile chosen (turn the encoder) and a zero of the pressure
other than the nominal one (`c zero` again). `s opv <bar>` sets the pressure of the OPV that `b` shows (it is not in the list of `s`).
`restore` shows what will change and asks before it writes (`--yes`: no question). It refuses a backup that is not whole (`--partial` takes what is good in it), a machine in use,
and leaves the values of a slot that has another profile on the machine.

**From the R4 to the ESP32** (not tried on a board yet): `save <folder>` as above, through the bridge, then `restore <folder> --esp32` by the Wi-Fi, or `--port COM<n>` with the ESP32
plugged in the computer by its USB. The USB needs pyserial (the python of PlatformIO has it). Take the zero of the pressure there (`c zero`): its converter
is another one. The journal of the R4 and its curves are not carried over (decided by the owner 2026-12-29): they stay as text in the folder.

**The backup of the ESP32** (not tried on a board yet). An update keeps the settings, the profiles and the journal by itself. The backup is for the rest: a board that dies, a file
system that cannot be read, a layout of the flash that changes. So: now and then, and before an update that changes the layout (the update by the USB refuses that one until it is told `force`).

    python machine/tools/mapping/flash_backup.py save --esp32               a new folder logs/backup_esp32_<date>, outside of git
    python machine/tools/mapping/flash_backup.py list [folder]              the backups there are, or what one holds and whether it is whole
    python machine/tools/mapping/flash_backup.py restore <folder> --esp32   the profiles, then the values; read back and compared

- *Kept and put back:* the settings, the learned values, the pressure of the OPV, the profiles kept in files with their slots, the removal of the profiles of the firmware. The
  machine does not say which ones were removed: they are those of the commit of its version that it does not have, so not known for a version `+dirty` or of another repository.
- *Kept to be read only:* the journal and its curves (`j.txt`), the whole curve of each coffee (`curves/<number>.bin`, `tools/journal/curve_file.py` makes a table of it), the log of the restarts, the version, the profiles of the firmware. `summary.txt` says it all in clear.
- *Not put back:* the zero of the pressure (it is in the summary; no console line sets it: `c zero`), the profile chosen.
- *What the backup does not name stays,* but a profile that is in the slot of one of the backup: it is removed, and said before the question.
- *A restore cut in the middle* says what is done and what is not. The same line again ends it: what is right already is not sent.
- *By the USB* (`--port COM<n>`, when the Wi-Fi is lost): the values only, the console does not give the profiles.

**A change of the layout of the ENTRIES** (2026-12-23: 49 entries of 20 bytes, the cup in tenths, in place of 50 of 19 bytes): the firmware
would misread the old ones, and its next extraction would write in the middle of them. The data flash is read, saved, converted on the PC
and written back BEFORE the new firmware runs. The console of the machine gives no raw access, so a small sketch takes the place of the
firmware meanwhile (`tools/mapping/flash_image.cpp`: heater, pump and valve off, it writes only the block it is told to). All of it goes through
the bridge, the machine switched on and at rest, from the folder `machine/`:

1. `python tools/mapping/flash_backup.py save <folder>`: the settings, the learned values and the journal as text, in case of need.
2. `pio run -e flash_image`, then
   `curl --digest -u admin:<OTA password> -F firmware=@.pio/build/flash_image/firmware.bin http://coffee-screen.local/update`. When `/state` says that the R4
   runs `flash_image`, the screen shows nothing useful and the buttons do nothing: that is expected.
3. `python tools/mapping/flash_image.py save old.bin`: the 8192 bytes, each block checked by its CRC. **Keep that file.**
4. `python tools/mapping/journal_migrate.py old.bin new.bin`: says which entries it kept; refuses what is not the old layout.
5. `python tools/mapping/flash_image.py write new.bin`: keeps what is there in `new.before-<date>.bin`, writes the blocks that differ (one),
   reads everything back and compares. If it does not
   end with "the data flash is the image", run it again; do not go on.
6. Flash the new firmware (`sh tools/check.sh deploy r4` from the root, or `curl` as above with `.pio/build/nano_r4/firmware.bin`), then read `j`.

The way back: steps 2 and 5 with `old.bin`, then the firmware of before. Never `check.sh deploy` before the step 5: it would flash the new
firmware on the old journal. If that happens, make no coffee: the start writes nothing in the journal, go on from the step 2.

The fallback erases instead: `pio run -e journal_clear -t upload` (then flash the machine again; it erases the journal and the curves block
by block; the settings and what the machine learned stay). The curves do not need it (the checksum and the sequence number reject the old ones). A saved journal (the text of `j`) can be written back into the
empty journal, in the new layout: `python tools/journal/journal_restore_gen.py <file>` writes `tools/journal/journal_restore_data.h`, then
`pio run -e journal_restore -t upload` writes the entries (with their numbers) and the curves, and the machine is flashed again. It
refuses a journal that is not empty. This text route does NOT keep everything: of a curve only In and Out come back (not the pressure,
weight, pump, setpoint, temperature and heater, so these coffees cannot be recalled on the screen), and an entry
loses its profile (the script warns of both), its `weighed` and `pressure` marks and its longest loop pass. To keep everything, save and write the bytes of the data
flash instead (`tools/mapping/flash_image.py`, as above; only into a firmware with the same layout). The journal of 2026-11-28 (`docs/calibration/journal_2026-11-28.txt`) was restored by the text route, the
losses that had wrapped given with `--loss 4-11=64`. The EEPROM is written only at the
end of an extraction (the entry and its next slot in ONE block operation, one more when CAL is validated, two to four for the curve), far
from the limit of 100 000 erase cycles of the data flash (block 0, which holds the head, is written at every extraction anyway: the
entry is there).

### What is saved, and when

Settings are saved **automatically**, never by hand, and only when something changed. The EEPROM of the Nano R4 is the 8 KB data flash in
blocks of 1 KB: whatever the number of bytes that change, a write erases and programs a whole block (some milliseconds, during which the
loop of the machine waits), so the machine writes as little as possible and at quiet moments (`src/core/storage/Flash.{h,cpp}` writes
several ranges of bytes with ONE block operation, none when nothing changed, and is also where every read goes through; the command `p` of the serial console counts them, see the
performance trace):

- at a push of the select button that validates the edit in the settings mode, at a change of mode and at each turn of the encoder in the steaming mode
  (SteamingTemp): the change is applied at once (the heater gets the new setpoint) and **written `SETTINGS_SAVE_DELAY_MS` = 1.5 s after the
  last change**, in one block operation (the 22 bytes of the settings): a series of detents in the steaming mode writes once, when the
  turning stops. A power cut within that second and a half loses the last change;
- at the start of an extraction: whatever was set is written at once, before the pump starts (nothing if nothing changed);
- at the end of each extraction: its line and its flow curve in the [journal](#the-journal-of-the-last-extractions), and the learned stop delay.

**Never during an extraction.** The data flash is not written while the pump runs or a timed phase counts (pre-infusion, wait, main
phase, MANUAL, a flush, a warm up): the stop of the pump must not wait for a block. What is due waits for the end, and
the settings also wait while a fade or a roll of the screen is in progress. At most ONE block operation is done per pass of the loop.

The EEPROM layout is in `src/core/storage/SettingsStore.cpp`.

### Temperature offset

On this coffee machine (Ascaso Steel Uno Pro) the temperature of the boiler probe is higher than the temperature
of the water at the grouphead. The temperature you set and the one shown are the **water**
temperature at the grouphead: the heater regulates the probe at *setpoint + `TEMPERATURE_OFFSET`*
(5 °C by default) and the screen shows *probe − `TEMPERATURE_OFFSET`*. Set `TEMPERATURE_OFFSET` to 0 if your
probe reads the same as the water at the grouphead.

### Standby

After `STANDBY_MINUTES` (30) without activity the heater is switched off and the **welcome picture** (see
[The screens](#-the-screens)) replaces the screen. Any
action (the encoder, a button, the steam switch) wakes the machine up, the real screen comes back, and that first action is ignored. Switching the boiler on from
the phone or the page (setting `boiler`) wakes it up too, so that it heats. Nothing is saved: after a reboot the machine is awake.

`STANDBY_SCREEN_OFF_MINUTES` (10) after the standby began, the **screen is switched off** (backlight off), for a machine left powered.
It comes back with the same actions. 0 = the picture stays lit. Changed from the app or the web page: setting `screenoff`.

---

## 🔁 Extraction phases

```mermaid
stateDiagram-v2
    direction LR
    [*] --> PREINFUSION: push
    PREINFUSION --> PREINFUSION_WAIT: volume sent (Auto: the puck resists)
    PREINFUSION_WAIT --> RUNNING: wait over
    PREINFUSION --> RUNNING: wait = 0
    PREINFUSION --> FINISHED: target volume or push
    PREINFUSION_WAIT --> FINISHED: target volume or push
    RUNNING --> FINISHED: target volume or push
    FINISHED --> FLUSHING: push of the select button
    FLUSHING --> FINISHED: flush over
    FLUSHING --> WARMING: long or double push of the select button
    WARMING --> FINISHED: warm up volume or push
    IDLE --> MANUAL: push, "Manual" or "Time" profile
    MANUAL --> FINISHED: push
    RUNNING --> RUNNING: no flow = paused (pump off, valve as it was), start button = goes on
    MANUAL --> ERROR_NO_WATER: no flow
    RUNNING --> ERROR: too long
```

| Phase | Pump | Valve | Ends when |
|---|---|---|---|
| PREINFUSION | on | open | the pre-infusion volume entered the boiler, or `pretimeout` (30 s); Auto: the puck resists (at `pretimeout` the extraction goes on to RUNNING, without the wait). The cup volume reaches the target, or a push: the extraction ends |
| PREINFUSION_WAIT | off | open | the wait time is over; the target or a push ends the extraction, as above |
| RUNNING | on | open | the cup volume reaches the target, or a push |
| WARMING | on | open | the warm up volume entered the boiler, or a push |
| FLUSHING | on | open | the flush time is over, or a push |
| MANUAL | on | open | a push |

The last phase of a profile may have a duration ("Adaptive"). When it is reached before the target the extraction ends there (`TIMER` in the journal). Its last
drops are counted as after a stop on the target, 2 s, 5 s with the scale (asked by the owner 2026-12-29): the result, the line of the journal and the curve get them, the arc
stays where it is meanwhile, then [the scale of the coffee](#the-scale-of-a-coffee) comes. Nothing is learned from it (neither the stop delay nor the loss) and CAL is not offered, on
purpose: an extraction that stops on the time probably had a problem. The curve on the screen, and the one the Nano R4 keeps, stop at 90 s: of a longer coffee they do not have
the fall of the pressure. The screen says how it ended by [the tag TIME](#the-tag-time). "Manual", "Time" and "Clean" have no drops counted, nor has an end within the pre-infusion.

A phase whose setting is 0 is skipped. The valve is opened **before** the pump starts and closed **after**
it stops: the pump never pushes against a closed valve (but in ["Descale"](#the-descaling-program), where the water goes out by the steam wand until its last phase).

---

### The regulation of the boiler

Since 2026-12-14 the power of the heater comes from a model of the boiler, in place of a PID with a feedforward.
It is an LQG regulator. The results, the records and the limits are in `tools/mpc/README.md`:

- **Measured on the machine** (2026-12-14, hood open, setpoint 90 °C shown): heat-ups, blank shots, the highest temperature of a warm up, and one
  coffee (#209). After that coffee the highest temperature was 90.5 °C, against 93.5 °C with the PID (#198): one coffee against one, so a
  strong sign, not a proof. It was made before the last change of the regulator (`7f26d2d`), which was measured on two blank shots and a heat-up.
- **Simulated only**: the comparisons on many coffees and boilers, and the steaming temperature. The behaviour with the hood closed is still to be checked.

How it works:

- **The model** (`boiler/BoilerControl`) has four temperatures (element, block, probe, probe after its filter of 2 s) and follows the real
  boiler every 250 ms with the power the relay really let through and the water that enters (In − Out, smoothed over 0.5 s, 4.0 s late: the 4.1 s
  identified, rounded to 16 steps of 250 ms). The
  probe corrects it, and an unknown power (at most 400 W) takes what it does not explain, as the integral of a PID.
- **While water runs** what the model does not explain is put on the heat the water takes, not on the unknown power: it leaves with the water
  instead of heating after it (the overshoot of a blank shot and of a warm up). From 10 ml of water until 90 s after it, this is learned at 0.4 times the
  speed. Not in a cooldown. The values are in `boiler/BoilerModel.h`.
- **The power asked** is what holds the setpoint (losses and water) plus a gain on the difference between the model and the setpoint. The
  relay is on for that part of each second. Far below the setpoint it is full power by itself.
- **The end of the water**: the heat takes more than ten seconds to reach the water, so nothing more is heated for it 6 s before it stops
  (`control/WaterEnd.h`). The end is predicted from what is left to the target volume and the flow into the cup (the one of the weight with the
  scale), or from the time left in the "Time" profile. If more than 8 s are left after all, the heat comes back. The warm up of the cup is cut
  3 s before its volume. Not in the pre-infusion, a pause, a flush, with less than 0.3 ml/s, nor when only the user knows the end ("Manual"). Without coffee it makes the drop larger.
- **The model never stops** while the probe is valid: in standby, with the boiler switched off and in the cooldown it goes on with the relay
  off, and is right when the heat comes back. It starts again from the probe at power-up and after a loop blocked for more than 2 s.
- **The relay is off** whatever the model asks: without a valid probe, with a probe not read for 1 s (the model then goes on without it), in standby, with the boiler switched off, in the cooldown, and with
  the probe more than 10 °C over the setpoint (`HEATER_OVERHEAT_C`, no message, the heat comes back under it). This protects neither from a
  relay that sticks nor from a loose probe that reads too low: that takes a thermal fuse.
- **To change it**: the gains are never edited by hand. `tools/mpc/export_firmware.py` writes `boiler/BoilerModel.h` and the traces the
  host test `test_boiler_control` compares the firmware with. A new identification: `plants.py`, then that script.

## ⚖️ Cup volume and calibration

The flow sensors measure the water that enters the boiler (**In**) and the water that returns through the
OPV valve (**Out**). Not everything that stays in the system ends in the cup: the puck retains some, and some
goes to the drip tray when the valve opens at the end (backflush). The sum is the **loss**:

```
volume in the cup = (In − Out) − loss          (never below 0)
```

The extraction stops when this reaches the target volume. The loss starts at 50 ml (`DEFAULT_LOSS_ML`) and is a **setting** that
the machine corrects by itself:

1. brew in AUTO, and weigh the cup (1 g = 1 ml),
2. in the settings mode (hold the encoder), turn to **CAL**, push the select button to edit it and turn to enter the real weight,
3. a push of the select button validates, and goes back to the volume.

```
new loss = loss + 0.75 × (measured loss − loss)       kept between 0 and 200 ml, saved in the EEPROM
```

CAL appears 2 s after the end of the extraction (the water of the stop is counted first) and is set in the settings mode only.
A flush started during those 2 s (5 s on the scale) cuts the count short: CAL is not offered for that extraction and the weight of the
scale corrects nothing, its volume being the one at the stop of the pump.
A **turn of the encoder over the result** (30 s) ends its display: to the right it opens the profile screen, to the left it shows the
[past coffees](#the-past-coffees) (CAL is still offered in the settings mode after them). It does nothing during those first 2 s. Choosing another profile withdraws CAL: the weight of that cup must not correct the loss of another profile.
The next extraction, a warm up and settings changed from the phone withdraw it too. A CAL withdrawn while it is being set is NOT validated: the edit ends and the volume is selected again,
the weight entered is dropped. The machine itself also ignores a weight when CAL is no longer offered, while water runs or during a step
of the pressure calibration (console `c`).

CAL is offered only after an AUTO extraction that ended normally in its main phase and gave at least 10 ml: not after a stop by hand in
the pre-infusion or its wait, whose last drops are not counted (the scale does not correct the loss either). If you do not
change the value, nothing changes. The constants are `DEFAULT_LOSS_ML`, `LOSS_MAX_ML`, `CALIBRATION_GAIN`
and `CALIBRATION_MIN_ML`.

### The stop before the target

When the pump stops the water goes on for a moment (the pulses not counted yet, the water in the pipes, the pump slowing
down): measured on 100 ml, **2 to 3 ml more** came after the target. So the machine does not wait for the target:

- the volume is checked on **every pass** of the loop, with the pulses counted so far (not every 250 ms);
- the pump stops when `volume now + delay × flow ≥ target`: the **delay** (seconds of flow, 0.4 s at first) is the time the
  water still takes to stop, and the flow is that of In − Out at that moment (so 2 ml early at 5 ml/s);
- **the delay is learned.** After each extraction that ends in the main phase, on its target or by the button, the machine keeps measuring for 2 s
  (`STOP_SETTLE_MS`) and compares the water that really came after the stop with what it expected; the delay moves 30 % of the
  way toward the one that would have been right. It is saved in the EEPROM, so the next extractions (and the next days)
  start from it. Nothing is learned from a weak flow (under 2 ml/s), from the pre-infusion, from an end on the duration of the last phase, from a coffee whose pressure never held 1 bar
  (see "Water from 1 bar"), or when a flush starts inside the
  2 s;
- once the 2 s have passed the final volume is brought up to date: the number on the screen is the volume that really
  came, **with** the water of the stop, and so is the one used by CAL.

In practice the final volume converges on the target (±0.3 ml in the tests) after a few extractions. The loss that CAL
learns is now the real one (puck and backflush) and no longer hides the water of the stop: **do a CAL (weigh a cup) after
the update.**

### With the Bluetooth scale (Timemore Dot)

The bridge (`bridge/`) alone holds the Timemore Dot: it looks for it, connects to it and sends the machine every weight of
the scale on the serial line: `w 36.4` (grams), about 10 a second. The machine never answers these lines. The Android app
(`app/`) never connects to the scale (decided 2026-12-28): it shows the weight of
the bridge's scale in large digits at the top in the middle while the scale is connected (with "the machine is not connected"
if the R4 is not there), and under it a **Tare** button that tares through the bridge (during a weighed extraction a tare makes
the machine go on with the flow sensors: tare before). The screen of the phone stays on meanwhile.

An AUTO extraction started while weights arrive (one less than `SCALE_TIMEOUT_MS` ago) is **stopped on the weight in the cup**
(`volume/ScaleVolume.h`): the weight at the start is the zero (the cup can be on the scale, tared or not; the bridge never tares by
itself; the tare the machine asks at the start button moves the zero to the tared weight, see "The tare from the machine" below),
the target volume of the screen is then grams. The flow sensors keep counting beside it: the pre-infusion (in ml or Auto), the
heater and the arc use In - Out as before.

- **The stop before the target** works as above, on the weight: `weight + rest >= target`, with
  `rest = delay x flow x (2 / flow)^0.4`, the flow into the cup being the slope of the weight over the last second. What still falls after the stop
  grows less than the flow, so the delay is the one of a coffee at 2 g/s (`SCALE_STOP_FLOW_REF_G_PER_S`, `SCALE_STOP_FLOW_EXPONENT`): with 1.2 s, 1.3 g at
  0.7 g/s, 2.4 g at 2 g/s, 3.8 g at 4.3 g/s. The weight comes late (the filter of the scale, Bluetooth, the bridge: a few
  hundred ms) and the puck drips after the stop: the delay takes both and is **learned** the same way, with its own value
  (`SCALE_STOP_DELAY_*`, first 1.0 s, saved in the EEPROM), measured `SCALE_SETTLE_MS` (5 s) after the stop.
- **The progress arc** of a weighed extraction: the water first, then the weight from the first drops, in one circle
  ([Icons and progress arc](#icons-and-progress-arc)).
- **The learning speed** of the stop delays is a setting of the app: `scalegain` for the scale (0.5), `flowgain` for the flow meters (0.3); 0 = no more learning.
- **The learned delays can be read and changed** in the Settings tab of the app: `flowstop` (flow meters, 0 to 1.5 s) and `scalestop` (scale, 0 to 4 s), in seconds with two decimals (console: `s flowstop 0.45`). The loss counted from 1 bar (`barloss`, 0 to 25 ml, per profile, the one of "Water from 1 bar") is in the same list; it is shown in the page of the journal as "Loss with puck pressure detection". A value typed there is applied and written at once, then learning goes on from it; refused while anything runs, like the other settings.
- **The cup moved on the scale during the extraction** (asked by the user 2026-12-19): the weight is disturbed when no weight
  comes for `SCALE_TIMEOUT_MS`, when it falls `SCALE_DROP_G` below the start or `SCALE_LIFT_G` below its recent highest, or when
  it rises `SCALE_JUMP_G` (4 g) more than the water sent (a hand on the cup). While disturbed, the cup is the last good weight
  plus what the flow meters counted since, and the stop is decided on that; the screen goes on showing the raw weight, and the
  tare is never changed. The weight is followed again once steady (no step above `SCALE_STABLE_G` for `SCALE_STABLE_MS`) and
  between the last good weight less 2 g and the estimate plus 4 g. A weight that stays wrong keeps the estimate to the end; that
  result calibrates nothing (no CAL, no learned delay).
- **The scale lost during the extraction** (the cup off it, or no weight, for `SCALE_DISTURB_MAX_MS` = 10 s): the extraction
  goes on with the flow sensors (In - Out - loss), never the other way. A disturbance while the drops are measured ends that
  measure (nothing learned), the result stays the last good weight.
- **The battery of the scale first:** when the scale connects, the volume field shows its battery ("80 %") for
  `SCALE_BATTERY_SHOW_MS` = 1 s, then the weight; when it disconnects, the last battery received is shown again for as long (not over an extraction nor the settings). The bridge sends the console line
  `a <percent>` (0 to 100, never answered) before the first weight, which waits for it 1.5 s at most. Without that line the
  weight shows at once.
- **The screen is the display of the scale:** while weights arrive (a gap of `WEIGHT_DISPLAY_TIMEOUT_MS` = 2 s ends it) the
  volume field shows the weight of the scale as it is, to the tenth, negative too ("36.4 g", "-152.3 g"; small digits from
  100 g, no decimal from 1000 g): at rest, during the extraction and after it. Tare the scale (button of the journal page) to read the
  coffee alone. If the scale goes while the result of a weighed coffee is shown, the weight of that coffee takes its place, to the tenth
  too. The target is shown while it is set: in the settings mode, and `WEIGHT_TARGET_SHOW_MS` = 2 s after a turn of
  the encoder. The countdown of the pre-infusion in ml (tag PRE), the steps of the [cleaning program](#the-cleaning-program), the settings and the steaming screen keep their place. The
  extraction is still stopped on the weight counted from its start; the journal and the loss use that.
- **The anticipation** is at most `SCALE_ANTICIPATION_MAX_G` = 20 g (8 g at first: water tests ran 6 g over every time).
  ![The screen as the display of the scale](images/scale-negative.png)
- **CAL by itself:** after an extraction stopped on the weight, the loss of the flow sensors is corrected with the weight
  (`measured loss = (In - Out) - weight`, `SCALE_CALIBRATION_GAIN` 0.3, only when it differs by 0.5 ml or more), saved, and the
  weight goes into the `cal` field of the journal. CAL is not offered for that extraction (a turn to the right over the result opens the
  profile screen as usual). The loss still matters for the extractions without the scale.
- The warm up of the cup counts the water, never the weight. A manual extraction keeps the weight.
- **The tare from the machine** (asked by the user 2026-12-08): the machine prints the console line `TARE`, and whoever holds the
  scale (the ESP32 bridge `bridge/`) tares it. Two moments:
  - **at the start button**, when the scale is there and does not read about 0 (`TARE_ZERO_G` 0.5 g): the tare is asked and
    **the pump starts at once, in the very pass of the push** (asked by the user 2026-12-21: the push must be felt at once;
    nothing falls into the cup for the first seconds of a coffee, so the tare runs in parallel). The line `TARE` goes out before
    the writes of the start. The zero of the weighed cup is the weight at the start, and it is **taken again on the tared weight**
    when it arrives within `TARE_WINDOW_MS` (2 s) of the start (`ScaleVolume::expectTare()`, `rezero()`): a weight within
    `TARE_ARRIVED_G` (1 g) of 0, at least `TARE_ZERO_G` and half the weight at the start away from what the scale would read
    without a tare. From that weight on everything restarts: the cup at 0, the samples of the lift and the jump, the flow of the
    weight, a disturbance that a weight on its way down had started; the fall of the tare is neither a cup taken away nor a step
    of the journal curve, and the target, the arc, the loss corrected by the weight and the first drop read the cup from the new
    zero. Once per extraction, only when a tare was asked, never after the pump has stopped. No tare within the window: nothing
    changes, the zero stays the weight at the start. A tare that comes later is a weight that falls: the cup is estimated
    (disturbed), then the flow sensors go on. Already at 0: no tare is asked. A second push shortly after the start stops the
    extraction, as any push during one does.
    **Limit:** what falls into the cup before the tared weight arrives is not counted (the scale takes it into its zero): the cup
    ends over the target by that much. With a puck nothing falls that early; water without a puck, tared 1.5 s after the start,
    loses about 3 g (2 s of flow at the very most).
  - **a short push of the encoder** outside the settings mode and the profile screen, at rest only (not while anything runs,
    nor while the drops after a weighed extraction are measured), with the scale there. Without a scale it still does nothing.
- **The screen shows "g" instead of "ml"** wherever the volume is a weight: the target at rest while the weights arrive, the cup
  during a weighed extraction and its result (also during the flush after it). The pre-infusion, the warm up and CAL stay in ml;
  an extraction that lost the scale goes back to ml with the flow sensors. The "g" (glyph '7' of `FontUnit`) is drawn 2 px higher
  than "ml" (`VOLUME_GRAM_BASELINE`) and the volume zone goes down to y 147 for its tail.

  ![Extraction weighed by the scale](images/auto-running-weighed.png)

---

## 📏 Calibration of the flow sensors

### Both sensors against a scale (2026-12-02)

**Method.** The old In sensor (A1) and a Digmesa Nano Brass Ø1.2 mm without pulse divider (9NB-0120-01A, on A2) were
wired **in series**: reservoir → In → pump → Digmesa → a cup. Cold water, no boiler, no valve, pump at 100 % (about
5.1 ml/s). One push of the start button per run (`tools/flow/flow_calibration.cpp`, `pio run -e flow_calibration -t upload`),
the water of each run weighed: 5 runs of 50 ml and 5 of 140 ml (counted by In with its old factor), after a priming run.
Grams are turned into ml with a density of 0.998 g/ml. Raw data: [`calibration/weighed_2026-12-02.csv`](calibration/weighed_2026-12-02.csv).

| Runs | Water weighed (ml) | K of In | K of the Digmesa |
|---|---:|---:|---:|
| 5 of 50 ml | 274.0 | 11.87 | 30.69 |
| 5 of 140 ml | 755.3 | 11.79 | 30.67 |
| **All 10** | **1029.3** | **11.81** | **30.68** |

**Result.**

- `FLOW_K_FACTOR_IN` = **11.81** pulses per ml (standard deviation of one run 0.06, that is 0.5 %).
- Digmesa Nano Brass: **30.68** pulses per ml (standard deviation of one run 0.15, that is 0.5 %; the datasheet says 31.1).
  Since 2026-12-02 it is the **Out** sensor (A2), just before the OPV valve. It gives no pulse when the water flows
  backwards. It is rated for water up to 100 °C.
- The factor 12.56 used before (next section) was 6 % higher. That series measured the water at the output of the
  machine, through the boiler: water counted but not collected would explain it, but this was not verified.

> [!IMPORTANT]
> The machine now counts 6 % more millilitres for the same pulses: the loss learned before is no longer right,
> **weigh a few cups (CAL)**. A flow limit set before now
> lets about 6 % less water through at the same setting.

### The In sensor against the scale at every flow (2026-12-22): its correction

The factor 11.81 was weighed at 5.1 ml/s only. On 2026-12-22 both sensors were compared with the scale over the flows and the
pressures of a coffee, with the console steps `c flow [level] scale` (valve closed, the return hose of the OPV in a container on the
scale: In, Out and the scale see the same water) and `c flow [level] open` (valve open, no portafilter, the container under the
grouphead). Cold water, 25 s counted per point after 5 s of settling; the scale was checked loaded (same weight for the same object).

Valve closed (ml/s read with the factors, g/s weighed):

| Pump | Pressure | In | Out | Scale |
|---|---|---|---|---|
| 85 % | 11.4 bar | 2.16 | 2.31 | 2.32 |
| 80 % | 10.9 bar | 2.07 | 2.22 | 2.23 |
| 75 % | 9.9 bar | 1.90 | 2.06 | 2.07 |
| 70 % | 8.6 bar | 1.69 | 1.86 | 1.86 |
| 65 % | 6.9 bar | 1.41 | 1.63 | 1.58 |
| 60 % | 5.5 bar | 1.20 | 1.38 | 1.38 |
| 57 % | 4.4 bar | 1.00 | 1.19 | 1.20 |
| 54 % | 3.4 bar | 0.81 | 1.03 | 1.01 |
| 52 % | 2.5 bar | 0.63 | 0.92 | 0.84 |

Valve open, no pressure (In -> scale): 1.17 -> 1.33, 1.30 -> 1.48, 1.60 -> 1.70, 1.61 -> 1.70, 1.83 -> 1.90, 1.89 -> 1.96,
2.10 -> 2.15, 2.88 -> 2.82, 3.52 -> 3.46, 4.61 -> 4.54, 4.67 -> 4.45, 5.28 -> 5.05.

- **Out agrees with the scale** (0.02 ml/s, two points at 0.05 and 0.08): it is not corrected.
- **In reads too little under 2.5 ml/s** (0.16 to 0.21 ml/s missing under 2 ml/s), **2 to 4 % too much from 3 to 5.3 ml/s**, and
  about 0.1 ml/s less again against 10 bar than against none (no effect up to 5 or 6 bar).
- The correction (`src/hw/drivers/FlowInCorrection.h`, least squares on the 21 points):
  `real = 0.906 x read + 0.266 ml/s + 0.0159 ml/s per bar over 5 bar`, applied only while the sensor gives pulses. It leaves
  0.01 ml/s (valve closed) and 0.04 ml/s (valve open) of error on these points, 0.18 and 0.13 before. Nothing was measured under
  0.6 ml/s nor over 5.3 ml/s, nor at a high flow against a high pressure (the pump cannot give it with the valve closed).
  Since 2026-12-30 the updates without a pulse of a slow flow get the offset too, at the next pulse, when they lasted `FLOW_IN_GAP_MAX_MS`
  at most; the no-flow safety does not count that part.
- The whole report of that day (every point, the effect of the pressure, the OPV, what it changes for the cup without the scale,
  what is left open) is [`calibration/flow_in_out_2026-12-22.md`](calibration/flow_in_out_2026-12-22.md), with its raw points
  (`.csv`) and the journal of the coffees; `tools/flow/flow_in_correction.py` fits the correction again from the points and draws its chart.
- To check or redo it: the same two console steps; with the correction in force the In of their line must agree with the scale
  (checked the same day, boiler still cool: 3.49 ml/s for 3.50 g/s and 1.79 for 1.80, valve open).
- `c flow [level] open` is to be run with the boiler COLD: hot (90 °C), with no pressure at the grouphead, part of the water leaves
  as steam and is not weighed (seen by the user: 0.2 to 0.9 g/s missing on the scale, without any rule). The heater goes on during the step
  and heats this water as the one of an extraction: switch the boiler off to keep it cold. `c flow [level] scale`
  does not mind: the water of the OPV return never goes through the boiler.

### The In sensor against a measured volume (earlier series, replaced)

This series gave the factor used until 2026-12-02 (**12.56 pulses per ml**), against which the Out sensor was calibrated
(next section). Its factor came from: **25 runs**, each giving the number of pulses the sensor counted (the
interrupt service routine increments a counter at every pulse) and the volume of water that came out, measured at the output of the
machine. The raw data are in [`calibration/in_flow_sensor.csv`](calibration/in_flow_sensor.csv):

| Column | Meaning |
|---|---|
| `run` | number of the run (1 to 25) |
| `pulses_in` | pulses counted by the In sensor during the run (the interrupts) |
| `measured_ml` | volume measured at the output, in millilitres |
| `k_in_of_the_run` | `pulses_in` ÷ `measured_ml`: the factor this run alone would give |

**Result.** The factor is the total number of pulses over the total volume, so that a long run weighs more than a short one:

```
K_IN = 55 681 pulses / 4 435.3 ml = 12.554 pulses per ml      -> 12.56 (until 2026-12-02)
```

- A run is **2 185 to 2 272 pulses** for **173.5 to 183.1 ml** (about 177 ml on average).
- The factor of each run goes from **12.30 to 12.94** (median 12.54): a standard deviation of **0.17**, that is **1.4 %** from one
  run to the next (the scatter of the measurement of the volume and of the sensor). The total over 25 runs
  smooths it: the error on the factor itself is about 1.4 % ÷ √25 = **0.3 %**.
- The volume the machine shows is `pulses / K_IN`; a factor 1 % too high would show 1 % too little water (0.4 ml on a 40 ml cup).
- To do it again (a new sensor, another pump or tubing): run the pump, note the pulses (`FlowSensor` counts them) and the
  volume measured at the output, compute `pulses / ml` over the total of several runs, and put it in `FLOW_K_FACTOR_IN`.

### The Out sensor against the In sensor (2026-11-19)

**Method.** The Out sensor was wired **in series** with the In one, so that both count the same water. The In sensor was taken as
calibrated (12.56 pulses/ml at that time, see above; the ml of this section are those). A dedicated sketch (the branch `out-calibration`, not the machine firmware)
ran **10 sequences of 100 ml** after a push: valve open, pump on until In had counted 100 ml, pump off, the pulses of both sensors
counted for 2 more seconds (the water still moving), 3 s of pause. The heater was off, the board was powered by a
power supply (not a PC), and every sequence was saved in the EEPROM and read afterwards over the serial line.

| Sequence | Pulses In | Pulses Out | In (ml) | K_OUT of the sequence |
|---:|---:|---:|---:|---:|
| 1 | 1295 | 7629 | 103.10 | 73.99 |
| 2 | 1294 | 7599 | 103.03 | 73.76 |
| 3 | 1288 | 7607 | 102.55 | 74.18 |
| 4 | 1295 | 7639 | 103.10 | 74.09 |
| 5 | 1285 | 7655 | 102.31 | 74.82 |
| 6 | 1291 | 7814 | 102.79 | **76.02** (left out) |
| 7 | 1287 | 7686 | 102.47 | 75.01 |
| 8 | 1283 | 7559 | 102.15 | 74.00 |
| 9 | 1288 | 7554 | 102.55 | 73.66 |
| 10 | 1291 | 7621 | 102.79 | 74.14 |

**Result.** K_OUT = K_IN × (pulses of Out) ÷ (pulses of In), over the sequences kept (**all but the sixth**, the user's choice: it
is 2.5 % above the others, an air bubble is the likely cause):

```
K_OUT = 12.56 × 68 549 / 11 606 = 74.18 pulses per ml          (with the 10 sequences: 74.37, 0.25 % more)
```

- The nine sequences agree: K from 73.66 to 75.01, standard deviation 0.45 (0.6 %). The Out sensor counts **5.9 pulses for one
  of the In sensor** (the placeholder of the code, 50, was 33 % too low).
- **Applied** then: `FLOW_K_FACTOR_OUT` = 74.18. With the same sensors it would now be **69.75** (the same ratio of pulses,
  times the new In factor 11.81). That Out sensor melted; the Digmesa (30.68) replaces it since 2026-12-02.
- The raw data are kept in [`docs/calibration/`](calibration/) (the table in CSV, and what the board printed).
- To do it again (a new sensor, a new pump): the sketch of the branch `out-calibration`, with the sensors in series, gives the
  new coefficient in about 15 minutes.

### The pump keeps going after the stop

In the same series the In sensor counted **1283 to 1295 pulses** for a sequence that was stopped at 100 ml: **102.2 to 103.1 ml**,
that is **2.7 ml more** on average (standard deviation 0.35 ml) at about 5 ml/s. About 0.6 ml of it is the 250 ms between two
readings of the sensors in the old code; the rest is the water that goes on after the pump stops. The machine now stops
before the target and learns the delay itself, see [The stop before the target](#the-stop-before-the-target).

---

## 🛡 Safeties

Where each one is in the code: the header of `src/core/control/SafetyRules.h`.

| Safety | What it does |
|---|---|
| **No-flow** | If the water entering the boiler (In sensor) does not increase by 2 ml in 5 s while the pump runs, the pump stops and the drop blinks. A pump that the regulation of a profile phase has stopped itself (the pressure over the setpoint or the limit of the phase: a choked puck) does not run: that time is not counted, the 5 s start again when the pump runs again (review 2026-12-21; `DURATION_MAX` still ends a shot that stays choked). **AUTO / profile extraction** (pre-infusion or main phase, asked 2026-12-06): it is only **paused**, the valve stays as it was and the phase is kept; after refilling the tank, a push of the start button makes it **go on where it stopped** (the pause counts neither in the duration nor in the curve, nor for `DURATION_MAX`), up to the target; a second push ends it as usual. Nobody comes back: after **5 min** (`NO_WATER_PAUSE_MAX_MS`) the extraction ends in the no-water error (the valve closes) and the standby can come. No CAL is offered after it and the scale does not correct the loss. **["Descale"](#the-descaling-program)** is paused as a coffee is. **MANUAL, the cup warming and the [cleaning program](#the-cleaning-program)** stop (against its blind basket no flow is normal while the pressure is 5 bar or more, or, without the transducer, while the flow says that it holds: that time is not counted): a push of the start button clears the error (the only way) |
| **Overpressure** (with `PRESSURE_SENSOR`) | 5 windows of 20 ms in a row (100 ms; 3 until 2026-12-23) at **12 bar** or more (`PRESSURE_MAX_BAR`, the top of the range of the transducer; 11 bar until 2026-12-11), or over the range (over 4.8 V, about 12.9 bar) **while the pump runs** (a pressure the transducer cannot read; pump off it is only a fault: a short to the 5 V), stop the pump **whatever runs**: extraction, MANUAL, flush, warm up, cooldown, or even nothing (the boiler under pressure). The drop blinks as for the no-flow error, but the start button does NOT clear it: **only a reboot** does. Written in the journal with the reason `OVERPRESSURE` and the phase it stopped (`RUN`, `FLUSH`, `WARM`, `MANUAL`, `IDLE` = nothing ran, or only the drops after a stop were counted: that extraction keeps its own line) |
| **[Cleaning program](#the-cleaning-program)** | [Without a pressure to trust](#without-the-pressure-transducer) its pump stays at 60 %, under the OPV, and the flow tells whether the basket is there. No flush can be started while "Clean" is chosen. With another profile nothing but the overpressure safety stops a flush against the blind basket: take it out first |
| **[Descaling program](#the-descaling-program)** | As above without a pressure to trust, and no flush. At 5 bar, or once the flow says so, the pump stops: the steam wand is closed ("Open wand"). The machine is locked in it, the boiler not heated, until the end of the rinse of its grouphead, whatever stops the program before (`ExtractionController::descaling()`). A fault of the pump dimmer or of the buttons pauses it where it is ("Error"), an overpressure ends it |
| **No pressure** (with `PRESSURE_SENSOR`) | The transducer is out of range (5 windows, 100 ms: unplugged, cut wire), or has given nothing good since the start: only the profiles that need it are refused, "Flat" and "Adaptive", with "No sensor" in place of their name, until the pressure is back. Auto, "Bloom", "Manual", "Time", a flush and a warm up start as usual, "Clean" and "Descale" in their own way (above) (decided by the owner 2027-01-02). **The overpressure safety then sees nothing: only the OPV limits the pressure.** The extraction that runs when the transducer is lost goes on to its end, at full power where it held a pressure. A start pushed in the first 100 ms, before this is known, acts at once; "Flat" or "Adaptive" then stops, without a line in the journal, if the transducer turns out to be silent. Over its range (a short to the 5 V) it is an overpressure as soon as the pump runs |
| **Probe fault** | One faulty reading of the temperature probe: the heater is off and "ERR" is in place of the temperature (not with ["Clean"](#the-cleaning-program) chosen). The coffee in progress goes to its end, also after a pause for lack of water; no other starts, "Manual" and "Time" included, until the board restarts (the machine switched off and on). "Clean", "Descale", a flush and a warm up still start, they need no heat (no flush nor warm up with "Clean" or "Descale" chosen) |
| **Buttons lost** (ESP32 board only) | The chip that reads the buttons has not answered for 0.5 s: the pump stops, the boiler does not heat, nothing that needs water starts, and "No button" is in place of the name, until it answers |
| **Machine switched off** (ESP32 board only) | The ON/OFF switch open for 100 ms: what runs ends as if stopped by hand, the valve closes, no heat, no cooldown, the screen is dark, nothing starts; a value being set is kept. Switched on again, the board writes what waits (settings, journal, learned values, OPV; 5 s at most, `MACHINE_RESTART_WAIT_MS`), then restarts, which clears what lasts until a reboot (probe, overpressure, pressure lost). An unplugged or cut switch wire (TB5) reads the same. Buttons that do not answer are not an OFF |
| **Maximum duration** | An extraction stops with an error after `DURATION_MAX` seconds (120 by default). A cleaning or descaling program has its own limit: the sum of the durations of its phases plus 10 s (`UTILITY_TIME_MARGIN_S`), pauses not counted |
| **Pre-infusion timeout** | The pre-infusion ends after `pretimeout` (30 s by default, 5 to 120, set from the phone) even if its volume is not reached |
| **Temperature sensor** | MAX31865 fault or implausible value, even a single reading: the heater is off and the screen shows **ERR** **until the next reboot** (power off and on), even if the next readings are good |
| **Probe not read** | The probe is good but has given no reading for 1 s (`PROBE_SILENT_MS`): the heater is off, in every mode, until the next reading. A chip (MAX31865) that has lost its configuration and repeats its last value counts as not read: it is set again at each try. Not a fault: no "ERR", the coffee goes on, the next one starts. The command `p` counts it, `/log` of the ESP32 says it |
| **Standby** | Heater off after 30 minutes without activity, the welcome picture is shown |
| **Watchdog** | If `loop()` is blocked for 5.6 s the board resets (pump and valve relays go back to idle) |

> [!TIP]
> **Relay inputs.** The relays are driven active HIGH. After a reset (the watchdog's included) the pins of the
> Nano are floating inputs until `setup()` runs again, and a floating input can switch a relay on. Wire a
> 10 kΩ pull-down resistor between each relay input (pump, valve, heater) and GND: the relays then stay off
> while the pin is not driven. Some relay modules already have one: check yours.

---

## 🔌 Hardware and wiring

| Function | Nano pin |
|---|---|
| Select button (to GND) | A5 |
| Encoder (rotation and push; the short push only leaves the settings mode, it is filtered and counted) | Ga D3, Gb D2 (interrupts): the CJMCU-111 signals the push on the same two lines Ga / Gb |
| TFT chip select | D10 |
| TFT data / command | D7 |
| TFT reset | D8 |
| TFT backlight | D9 |
| MAX31865 chip select | D6 |
| Start / stop button (optional) | A0, between A0 and GND (the internal pull-up is used: no resistor) |
| Steam switch (two positions) | A6, between A6 and GND (internal pull-up: no resistor); closed = steam. Its mains wiring must be removed |
| Pump SSR (after the dimmer) | D4 |
| Heater relay | D5 |
| 3-way valve relay | A3 |
| Flow sensor In | A1 |
| Flow sensor Out | A2 |
| Pressure transducer | A7 (analog): G1/4, 5 V supply, 0.5 to 4.5 V output for 0 to 1.2 MPa (12 bar), between the pump and the boiler, see below |
| Pump dimmer (DimmerLink, I2C) | D1 = SDA, D0 = SCL (hardware I2C, 10 kΩ pull-ups to 5 V, see below) |
| Water level of the tank (Joy-IT SEN-US01 / HC-SR04P, I2C, optional) | D1 = SDA, D0 = SCL, in parallel with the dimmer (see [The water level of the tank](#the-water-level-of-the-tank-2026-12-23)) |

The TFT and the MAX31865 share the hardware SPI (SCK D13, MOSI D11, MISO D12), each with its own chip select.
The pins are defined in `src/common/config/Pins.h`.

**Board:** the **Arduino Nano R4** (RA4M1, 5 V I/O). The flow sensors need an external interrupt channel, and A0 has none. That
is why the flow sensors are on A1 (In) and A2 (Out): A1 and A2 are interrupt channels 6 and 7 of the R4 (checked in the pin table
of its core); the valve relay is on A3 (a plain output) and the start / stop button on A0 (a plain input). The encoder (D2, D3) is
on channels 0 and 1; do not use A4 (it shares channel 1 with D3) nor A5 (channel 2, shared with A3) as interrupt pins. A7 is the
analog input of the pressure transducer. D0 / D1 are the I2C bus of the pump dimmer and
of the water level sensor (a hardware I2C of SCI2); the USB serial of the R4 is separate, so the dimmer does not disturb the upload or the journal.
A GPIO of the R4 gives 8 mA at most: check the current of the display backlight (D9) and of the relay inputs, and use a
transistor if they need more. (The Nano R3 version, with the same wiring, is on the `r3` branch.)

### Parts to add when wiring (checklist, 2026-12-06)

The resistors and other parts advised in this documentation, in one place:

| Part | Where | Why |
|---|---|---|
| **100 kΩ** | from **A7** to GND | the pressure transducer: a cut wire then reads 0 V (a fault the firmware sees), not noise that could look like an overpressure |
| **10 kΩ** ×2 (needed) | from **SDA (D1)** and **SCL (D0)** to **5 V** | the I2C of the pump dimmer: the internal pull-ups of the R4 do not hold the lines and the module has none on SCL (not to 3.3 V: the I/O are 5 V) |
| **10 kΩ** ×3 (advised) | from each relay input, **pump SSR D4**, **heater D5**, **valve A3**, to GND | the relays stay off while the board starts, resets or is flashed (the pins float then) |
| **100 µF + 100 nF** | on the 5 V, near the screen | the current of the screen and its backlight |
| **One 5 V supply** for everything | Nano on its 5V pin, transducer, screen, sensors | the reading of the transducer is a ratio of the 5 V: the Nano and the transducer must have the SAME 5 V. Upload with a USB cable **without its 5 V wire** rather than through a Schottky diode (its drop would make the two 5 V differ) |
| Independent **thermal fuse / thermostat** | on the boiler | no firmware safety replaces it |
| Optional: **1 kΩ in series + 1 µF to GND** | on A7, near the Nano | a low-pass (about 160 Hz) before the readings at 1 kHz, only if the windows of `b` are noisy |

### The pressure transducer (read since 2026-12-06, with `PRESSURE_SENSOR`)

A G1/4 transducer, 5 V, **0.5 to 4.5 V for 0 to 12 bar**, mounted **between the pump and the boiler** (the cold side: no steam
reaches it), output on **A7**.

- **Same 5 V for everything.** The transducer, the Nano (on its 5V pin, no Schottky) and the rest are fed by the same 5 V supply,
  and that 5 V is also the reference of the ADC of the R4. The reading is therefore a **ratio of the supply**: when the 5 V moves, the
  output of the transducer and the reference move together, and the pressure does not. No reading of the 5 V on another input is
  needed. (With two supplies, the Nano on the USB and the transducer on the 5 V supply, this would not hold.)
- **Sampling** (`src/hw/platform/PressureAdcRenesas.cpp`): a timer of the RA4M1 (`FspTimer`) reads A7 1000 times a second in an interrupt
  (14 bits). Every 20 readings, i.e. 20 ms = one period of the 50 Hz mains, their average makes a **window**: the ripple of the
  vibration pump, at the frequency of the mains, cancels out. The windows wait in a queue of 320 ms; the loop takes them all on its
  next pass, so a slow pass (a drawing) delays them but never changes their timing.
- **Filter** (`src/hw/drivers/PressureFilter.h`): a Kalman filter with two states, the pressure and its rate, the idea of the one of
  GaggiMate (code written for this project). Following the slope, it smooths the noise without lagging behind a ramp of the pump.
  Values in `Config.h` (`PRESSURE_KF_*`): R 0.001, Q 5, leak 0.95: those of GaggiMate at first (R 0.01, Q 0.5; asked 2026-12-11), retuned the same day on recordings of the machine (`c filter`).
- **Fault** (`src/hw/drivers/PressureSensor.h`): a window under 0.2 V or over 4.8 V (unplugged, cut, short) 5 times in a row (100 ms)
  makes the transducer faulty: the pressure reads 0 until a good window comes back.
- **Zero:** 0.5 V (`PRESSURE_ZERO_RATIO`) until `c zero` measures the real one (see the calibration below; kept in the EEPROM).
- **Fitted or not:** `#define PRESSURE_SENSOR` in `src/common/config/Tuning.h` (defined: the transducer is fitted; comment it out on a machine without one: with the option and no transducer that answers, "Flat" and "Adaptive" stay in the menu and are refused). Without it nothing is
  read and the overpressure safety cannot act: an open input "floats" and could read a false overpressure. With the transducer, fit
  a **100 kΩ resistor from A7 to GND**: a cut wire then reads 0 V (a fault), not noise.
- **Overpressure:** see [Safeties](#-safeties). The line of `b` ends with the highest window since the start (`peak`) and
  `OVERPRESSURE` once it happened.
- **The letter `b`** on the USB serial line (115200) answers one line, e.g.
  `PRESSURE 9.12 bar | rate 0.4 bar/s | window 9.05 bar (0.7032 = 3516 mV) | min 8.80 max 9.31 bar | zero 0.1000 | windows 1234 lost 0 | faults 0 now no | peak 9.40 bar | OPV stored 9.42 bar`:
  the filtered pressure and rate, the last window (its ratio of the 5 V and its voltage, for a 5.00 V supply), the lowest and highest
  window since the previous `b`, the zero, the windows taken and lost (queue full), the faults, the highest window since the start,
  the pressure of the OPV kept by `c opv [count] save` (`none` when there is none).

#### Profiles with a pressure (2026-12-06)

- **The profiles built in** are the JSON files of `docs/profiles/` (GaggiMate format) converted by `tools/profile_to_header.py` into
  `src/common/model/Profiles.h`: `current_auto.json` (the AUTO extraction as before, short name "Ascaso") then `adaptive.json` ("Adaptive": a fill at
  5 ml/s until 1.2 bar, a soak at 2 ml/s until 3.5 bar, a ramp to 9 bar in 3 s from the pressure measured, a hold, then the flow through
  the puck at the end of that hold, limited at 9 bar, until the volume: see "A held flow" below). Then `manual.json` ("Manual"), `time.json` ("Time"), see below, `bloom.json` ("Bloom") and `flat.json` ("Flat").
- **What the menu holds** (2026-12-08): the profiles in **alphabetical order** of their short names (sorted by
  `tools/profile_to_header.py`), **only those the machine can run**. Each profile knows the sensors it needs from what its phases do
  (`ShotProfile::requiredSensors()`): the pressure transducer for a pressure pump, limit or target; the Out flow sensor for a constant
  or a held flow. The Out sensor is always there; the transducer is fitted or not in `Config.h` (`PRESSURE_SENSOR`): without the transducer "Adaptive" is not in the
  menu, and comes back by itself with it. The scale never changes the menu (it comes and goes during the day). A chosen profile that
  leaves the menu gives way to "Ascaso"; the lines of the journal keep its name. Test `test_profile_menu`. The profiles that make no coffee
  (`"utility": true`: ["Clean"](#the-cleaning-program), ["Descale"](#the-descaling-program)) come after the others, whatever their name.
- **Data flash** (2026-12-08): it never holds a place in the menu but the
  **slot** of the profile (`"slot"` of its JSON: Ascaso 0, Adaptive 1, Manual 2, Time 3, Bloom 5, Flat 6, and 4 is free; 8 at most, nine profiles): the chosen profile
  (in the settings of the machine), the learned stop delays and the profile of a journal line. The slot of a profile never changes. That of a removed one
  may be given again, but not in the same update as the removal: the values left in a slot without a profile are blanked at the first start without it. "Const Flow" (slot 4)
  was removed on 2026-12-27. A machine whose choice was that profile starts on "Ascaso", and its old coffees are named "Ascaso" in the text of the journal (a past coffee on the screen has no name).
  Test `test_profile_slots`. "Clean" and "Descale" have no slot: they are never written there.
- **Flow of the pump by level** (measured 2026-12-08 with `tools/flow/pump_level.cpp`, env `pump_level`: valve open, no portafilter, so no
  pressure; `docs/calibration/pump_level_2026-12-08.txt`): nothing up to 40 %, 42 % 0.14 ml/s, 44 % 0.93, 46 % 1.21, 48 % 1.50, 50 % 1.81,
  60 % 3.19, 70 % 4.37, 80 % 5.14, 100 % 5.39. `FLOW_LIMIT_MIN_LEVEL` and `PREINFUSION_PUMP_MIN` were raised from 25 to 42 %; `PREINFUSION_PUMP_MIN` to 44 % on 2026-12-08 (at 42 % the no-flow safety, 2 ml in 5 s, paused every pre-infusion).
- **The pump `"constant-flow"`** (2026-12-08, asked by the user: the flow through the puck must not rise as the puck erodes during the extraction; not a
  GaggiMate target). **No profile uses it**: its profile, "Const Flow", was removed on 2026-12-27, and the pump is kept for a profile to come. The phase starts at 100 % for `CONSTANT_FLOW_SETTLE_MS` (3 s), then the flow through
  the puck, **In - Out** (the water of the OPV does not go through the coffee), is averaged over `CONSTANT_FLOW_MEASURE_MS` (2 s). Once that flow
  is measured, the pump goes straight to `CONSTANT_FLOW_START_LEVEL` (85 %: above it the level hardly changes the flow, and the
  extractions of 2026-12-08 let In - Out rise 35 % over the measure while the loop came down from 100 %), and the flow
  is then a **ceiling** held by the loop of the flow limit (`FlowLimit`, on In - Out, `FLOW_LIMIT_GAIN` per window of 1 s): when the puck
  resists less the level of the pump goes down (the pressure drops, the OPV closes first), under it the level climbs back to 100 %. The
  flow held is at least 0.5 ml/s (`FLOW_LIMIT_MIN_TENTHS`) and such a profile has no flow limit to set (2026-12-08): it manages its flow by itself. The level never goes under
  `FLOW_LIMIT_MIN_LEVEL` (42 %, see below). The times and the 85 % are FIRST GUESSES (the jump to 85 % is not tried yet).
  Test `test_constant_flow`.
- **A held flow** (`"flow": -1`, 2026-12-24, decided by the user; the last phase of "Adaptive"): the phase holds the flow through the puck,
  **In - Out**, that the phase before had at its end. That one must regulate a pressure (the converter refuses -1 anywhere else). While it runs
  its pressure and In - Out go through a low-pass filter of 1 s (`pump/HoldMeasure.h`), which says the same as a mean over 2 s. Then
  (`PumpController::takeMeasuredFlow()`):
  - **the pressure was held** (at most `HELD_FLOW_PRESSURE_MARGIN_BAR`, 0.5 bar, under its setpoint: 8.5 bar for 9): In - Out is held by the
    loop of the flow limit, from the level the pump has but 85 % at most (`HELD_FLOW_START_LEVEL`). 1.0 ml/s at least
    (`HELD_FLOW_MIN_ML_PER_S`), no upper limit. As the puck erodes the pressure falls and the flow stays (a little over the value held while the
    puck gives way: the loop follows). When In - Out goes down (nothing goes through the puck and the OPV lets back more than the pump gives) the
    flow counts as 0 and the level climbs, 2.5 % a second for 0.5 ml/s, up to the pressure limit (2026-12-29).
    The level also **follows the measured pressure**, `HELD_FLOW_PERCENT_PER_BAR` (3 %) per bar, at every step of 50 ms (2026-12-25): when the
    pressure falls, the same level gives more water and the OPV takes less back, so the level goes down with it, at once, without waiting for a
    window of the flow. Only for this held In - Out, when the pump was already running as the phase began: not after a pause (the pressure
    climbs back from about 0 and would push the level up), where the flow loop works alone for the rest of the phase. A pressure that cannot be
    trusted moves nothing, and it comes back without a jump. It does not move the level up while the pressure limit holds the pump. It is a
    positive feedback (a lower level lowers the pressure further), and it hunts at 5 %/bar in simulation: do not raise it without a new look.
    SIMULATED on two real coffees (overshoot 0.66 -> 0.38 and 0.59 -> 0.21 ml/s), NOT YET TRIED on the machine;
  - **it was not** (a coarse grind, a pressure that cannot be trusted, a pause for lack of water during that phase): `HELD_FLOW_DEFAULT_ML_PER_S`,
    2.2 ml/s of the PUMP (In), as a plain flow.

  The `pressure` of the phase stays a ceiling; a pause during the phase keeps the flow it had taken; a transition has no effect. An imported
  GaggiMate profile therefore holds the flow of the puck here, not the one of the pump. The console says once what was taken (the journal
  does not keep it): `HELD FLOW 0.75 ml/s In - Out | measured 0.75 ml/s at 8.8 bar, 8.5 needed`, or
  `HELD FLOW 2.20 ml/s In (default) | measured 2.40 ml/s at 7.1 bar, 8.5 needed` (`| paused` at its end after a pause). Tests
  `test_held_flow`, `test_pump_controller`. Not tried with coffee yet.
- **The puck resists** (`{ "type": "resistance" }` in the `targets`, 2026-12-24, asked by the user): the end of the "Auto" pre-infusion, written
  in the JSON of a profile; not a GaggiMate target. Same rules as "Auto" (see PRE above): the pressure held, else the flow; at the
  duration of the phase the extraction goes on without the wait, and offers no CAL. Another target of the phase reached first is a normal end.
  Only in a pre-infusion phase whose pump runs and that has a longest duration (the converter and the editor refuse the rest). It adds **no setting** to the menu:
  only `"menu": true` does; in such a profile it makes "Auto" the default of PRE. No profile uses it today.
- **"Bloom"** (2026-12-08, for light roasts): a gentle pre-infusion (pump at 50 % until 10 ml, 30 s at most), a soak of **30 s** with the
  valve open, then the pump at 100 % up to the volume of the menu. Like every profile it keeps its own values, set on the
  machine and on the phone; those of `bloom.json` are their defaults. Not tried with coffee yet.
- **"Flat"** (2026-12-23, slot 6, `flat.json`; named "Flat 6 bar", `flat_6_bar.json`, until its pressure became a setting): the pump is regulated at **6 bar** up to the volume of the menu, the setpoint going from the
  pressure measured to 6 bar in 3 s; the pressure never decreases as it does in "Adaptive". The pre-infusion (a volume or "Auto") and
  the wait are those of the menu as for "Ascaso"; its default is NO pre-infusion (the pump goes straight to 6 bar), which is also
  the only case where the first drop is counted. A flow limit turns the extraction into a limited flow capped at 6 bar. The
  pressure is a setting, on the machine (the row **LIMIT** in **bar**, in the cycle right after the flow limit, which has the same tag in
  ml/s: `docs/images/set-pressure.png`) and on the phone, `pressure` (2026-12-24): whole bar, 1 to 9 (from 3 until 2026-12-26), 6 by default (its JSON), which replaces the 6 bar
  above. It is one of the values each profile keeps (its byte follows the flow limit in the record of the profile), used and listed
  only for a profile of the menu whose main extraction regulates a pressure (`ShotProfile::takesPressure()`): this one. Asked by the
  user to compare the scale with the flow sensors while the pressure does not fall. Tried with one coffee, at 6 bar (#255, see `DECISIONS.md`). Test `test_profile_run`.
- **Only what the profile uses is in the settings mode** (2026-12-08): pre-infusion and wait only for "Ascaso", "Bloom" and
  "Flat", the flow limit only for "Ascaso", "Bloom" and "Flat"; the wait only with a pre-infusion; no volume for "Manual".
- **"Manual" and "Time"** (2026-12-07): no target volume; the pump runs at full power with the valve open while the volume (or the weight
  of the scale) and the time go on, until a push of the start button ("Manual" also stops with an error after `DURATION_MAX`, 120 s).
  "Time" also stops by itself at its duration, the arc around the screen following it. The duration (1 to 120 s, default 30) is shown at
  rest in small digits under the large volume, as with the other profiles, and set in the settings mode in place of the volume (large digits meanwhile, small from 100 s), only there; it is saved (EEPROM 8184). Neither goes to
  the journal, but the graph of their pressure is on the screen, in live and with the result (2026-12-26; whole at once at the stop: their last drops are not counted); their settings mode has no pre-infusion, flow limit nor wait.
- **Choosing one:** at rest or over the result of an extraction (volume selected, nothing running), **turning the encoder to the right** shows the profile in use, then turning it either way goes from one profile to the
  next, on the **profile screen** (asked by the user 2026-12-06, variant B of the previews): the first turn fades the whole screen out
  with the backlight (`PROFILE_FADE_OUT_MS` 80 ms, faster than the steaming mode), draws "PROFILE" in orange, the short name of the
  profile in the middle and one dot per profile under it (the chosen one orange and larger) in the dark, and fades the backlight in
  (`PROFILE_FADE_IN_MS` 150 ms). Under the chosen dot is the **number of the profile** (its place in the menu, from 1: asked by the user
  2026-12-08, it was its slot + 1 before the menu became alphabetical); the main screen gives the profile by its name (below). At each change the number **rolls sideways**: the old one leaves,
  the new one comes in from the side of the turn, following the dot (`PROFILE_ROLL_MS`, 180 ms). While the profiles scroll **only the
  numbers and the dots move**: the name stays, and `PROFILE_NAME_DELAY_MS` (100 ms; 400 until 2026-12-08, shortened at the user's request) after the last turn it gives way to the one of the
  chosen profile (as a change of parameter: `FADE_OUT_MS` then `FADE_IN_MS`, no dark screen). `PROFILE_NAME_SHOW_MS` (2.5 s) after the last turn, or at once on any other action (a button, a short
  push of the encoder, the steam switch, an extraction), the usual screen comes back the same way. The choice is saved in the EEPROM.
  The volume is set in the settings mode (long push of the encoder). A short name has up to 11 characters (letters, digits, spaces and
  "/", the slash being the code ':' of `FontName`) and at most `PROFILE_NAME_MAX_WIDTH` (176 px) wide (`test_text`); in the journal line
  its spaces become "_" (`| profile Adaptive`).

  ![profile screen](images/profile-bloom.png) ![the name fading](images/profile-fade.png) ![profile screen](images/profile-ascaso.png)
- **What overrides the JSON:** only the volume of the menu (the `volumetric` target of every phase but MANUAL's). The temperatures of
  the phases are ignored (the setpoint of the settings applies). The pre-infusion volume, wait and flow limit of the menu apply to
  the AUTO profile only.
- **Pumps:** `pump.target = "pressure"` regulates the pressure (`pump/PressureControl`: feedforward `PRESSURE_FF_PERCENT_PER_BAR` +
  PID `PRESSURE_KP/KI/KD`, every `PRESSURE_CONTROL_PERIOD_MS`, a new level for the dimmer at most every `PUMP_LEVEL_HOLD_MS` because
  each write is read back; the drive 0..100 % is mapped to the levels `PUMP_START_LEVEL`..100, the pump does not pump below
  42 %, measured). `pump.target = "flow"` uses the flow limit of the extraction (window of 1 s, the In sensor), with the `pressure` of the JSON as a
  ceiling; -1 is a held flow (above). Transitions instant, linear and the eases, adaptive (from the value measured) or from the previous setpoint, as GaggiMate.
  A transition moves with the time, with what arrives in the cup or with the water pumped since the start of the phase (its `target`: `time`, `volumetric`,
  `pumped`), and never goes back within a phase; the rules are in [`profiles/ARCHITECTURE.md`](profiles/ARCHITECTURE.md). No profile of the menu uses
  the last two, not tried with coffee.
  The proportional gain and the two limits of the integral were tuned on the machine (2026-12-12); **the other gains are first guesses on a simulation**: the calibration below gives measured ones.
- **Targets:** `pressure` and `flow` (judged after `PROFILE_TARGET_SETTLE_MS` = 1 s in the phase), `volumetric` (the menu volume),
  `pumped`, and the phase durations. Without a pressure that can be trusted (no transducer, fault) the pressure targets are never
  reached (the phases end on their duration) and a pressure pump runs at 100 %.
- **Stop delay:** each profile learns its own (EEPROM, 8 slots), with or without a flow limit.

#### The screen with the pressure

**During an extraction** with the transducer, whatever the profile ("Manual" and "Time" too), the [graph of the result](#after-an-extraction) is already there and is drawn **in live** (asked by the user
2026-12-26): the line of the pressure with its cream dot, the grey area of its setpoint, the dotted line of 9 bar. Over it one row, "9.2 bar" and,
small and dim, "92 °C" in whole degrees, takes the place of the name of the profile; there is no thermometer and no heater dot. The progress arc goes
on around it. Nobody knows how long the extraction will last, so the width of the graph goes by steps: it stands for 30 s, then 45, 60 and
90 s (`LIVE_GRAPH_SECONDS`), the next one when the line reaches the right edge. After 90 s the curve is full and stays as it is. At the stop the graph takes its final width, the name
comes back and [the arc closes](#icons-and-progress-arc). The line starts 1 s after the start (two samples).

![extraction with its graph in live](images/extraction-live.png)

A whole graph is long to draw (about 26 ms on the board) while the pump is regulated every 50 ms: a new sample draws only its own columns, and a step
draws the graph again in 8 parts of 24 px, one per pass, from the left (`PressureGraph::drawPart()`).

##### The pressure changed during an extraction

Asked by the user 2026-12-26. While "Flat" holds its pressure (its third phase, the ramp of its start included), a turn of the encoder moves the setpoint
by **0.5 bar per notch** (`PRESSURE_TURN_STEP_BAR`), between `PRESSURE_TARGET_MIN_BAR` (1) and `PRESSURE_TARGET_MAX_BAR` (9). It is for **the extraction in
progress only**: the setting `pressure`, what is saved and the next coffee do not change. The setpoint goes from where it is to the new value at 2 bar/s
(`PRESSURE_TURN_BAR_PER_S`), without a jump, what was left of the ramp of the phase included; the integral of the regulation is not reset. The curve of the
setpoint (the grey area, the journal, the page) follows.

For 2 s after a turn (`SETPOINT_DISPLAY_MS`) the row over the graph shows the **setpoint** asked for in place of the measured pressure, at once and in
the same cream colour, then the measure comes back. Each turn starts the 2 s again, also at a limit, where the value does not change. The end of the
phase or of the extraction ends it.

A turn does nothing, and is not kept for later, in the pre-infusion, the wait, a pause for lack of water, with a flow limit (the main extraction then holds a flow and the
pressure is only its ceiling), without a pressure to trust (the pump is then at full power), and in every other profile. A phase allows it with `"adjustable": true` in its JSON
([format](profiles/ARCHITECTURE.md)); only `flat.json` has it. Tests: `test_pressure_turn`, `test_phase_setpoint`, `test_machine`, `test_compact`, and `flat turned` in the trials of the simulator.

**During a flush and a warm up** nothing of the pressure is shown (asked by the user 2026-12-26): the temperature row stays exactly as at rest, with its
icon, its tenth and its heater dot, under the name of the profile. Nothing of it is drawn again at their start or at their end.

![warm up](images/warming.png)

In the steaming mode and its cooldown the pressure is under the temperature (nothing there without a transducer).

"--" when the pressure cannot be trusted. Redrawn at most every `PRESSURE_DISPLAY_MS` (200 ms).

Without the transducer: ![steaming without the pressure](images/steaming.png) ![cooldown without the pressure](images/cooldown.png)

#### The journal with the pressure

Each line keeps the slot of the profile and a bit "pressure". A line of another profile
than AUTO ends with `| profile Adaptive`. The curve of an extraction with the transducer has the pressure (tenths of bar, at the end of
each 500 ms sample) after the In / Out samples, every sample (the chain of records keeps everything); the `CURVE` line gets `| pressure 0,12,85,...` before `| weight`. `journal_viewer.html` draws it on the flow chart with its
own scale on the right (the Android app must be rebuilt to get it). Older entries read as AUTO without pressure: no `journal_clear`.

#### Calibration from the console (the "wizard")

Steps run one at a time from the serial line, the machine at rest; each answers lines starting with `CAL` (or `ERR`). An extraction
started by the start button in the very pass the line was read is not "at rest" either (the control checks again on its real state):
`ERR busy`, the extraction and a step never own the pump together; the valve by hand (`o 1`) is refused the same way
(`VALVE refused (busy)`).

| Line | What it does |
|---|---|
| `c` | the list of the steps |
| `c zero` | the transducer reads 0 bar now (machine at rest, pressure let out by a flush): its ratio becomes the zero, refused out of 0.4..0.6 V. The pressure is not valid until the next window (20 ms): a second `c zero` before it is refused. `ERR CAL ZERO not stored: ...`: the data flash did not take it, it holds until the restart only |
| `c opv` | valve closed (water only through the OPV), pump 100 %: `CAL OPV 9.4 bar (plateau after 1080 ms), 4.2 ml/s back through it`. Stops at 11.5 bar (`PRESSURE_CAL_STOP_BAR`, 10.5 until 2026-12-11) so that the overpressure safety does not lock the machine. The plateau counts only if In still counts water and the pressure holds (less than 0.3 bar lost over its last 0.5 s, at most 1.5 bar under the peak of the start): a tank that runs dry on it gives `CAL stopped: ...`, no value |
| `c opv [count]` | `count` measurements in a row (1 by default, 10 at most: `PRESSURE_CAL_OPV_COUNT_MAX`), one line each (`CAL OPV 2/5: 9.4 bar (plateau after 1080 ms), ...`), then `CAL OPV mean 9.42 bar (min 9.38, max 9.47), 5 measurements`. Between two the pump is off and the valve OPEN (the pressure is let out through the grouphead, so that the OPV closes again: a little water falls from it), until the pressure is under 0.5 bar (`PRESSURE_CAL_OPV_REST_BAR`) and 2 s at least: each one is a new climb from no pressure. Not with a blind basket (the pressure would not fall). Whatever stops one measurement (11.5 bar, no water, no plateau, a fault, a button, `c stop`, or 30 s without the pressure falling) stops the series; the mean of the complete ones is given all the same (`2 of 5 measurements`). NOTHING is written to the EEPROM, and the last line says so: `\| not stored (option save)`, or `CAL OPV not stored (option save)` after the line of a single measurement. Closing the steam switch does not stop a series: the steaming waits for the end of the whole series, as for any step (decided by the user 2026-12-22) |
| `c opv [count] save` | the same (with or without a count), and the mean is kept in the EEPROM when EVERY measurement asked is complete: the last line ends with `\| to be stored`, then `CAL OPV stored: 9.42 bar` once it is written and read back (at the first quiet moment, the pump off), or `ERR CAL OPV not stored: ...` if the EEPROM did not take it. A series that was stopped stores nothing (`\| not stored`) and the value kept before stays. The stored value is shown by `b`; nothing else uses it, neither the regulation nor a safety (2026-12-22) |
| `c filter [level]` | valve CLOSED (like `c opv`), pump at `level` (80 % by default), every 20 ms window of the transducer kept raw and filtered for 6 s (stops at 11.5 bar). Two lines: `CAL FILTER 300 windows \| lag 80 ms (9 levels) \| end 9.6 bar, slope 0.00 bar/s \| noise raw 29 filt 5 mbar \| peak ...` (the lag of the filter, the mean over the levels of 1, 2, 3... bar; `STILL RISING` after the slope when it is over 1 bar/s: no plateau yet, run it again with the circuit full, e.g. right after `c opv`; the noise of both on the last 1.5 s by second differences) and `CAL FILTER OPV: Out over 0.5 ml/s from 1.7 s, at 9.5 bar \| ... In 2.7 Out 2.7 ml/s` (when the OPV opens, and whether Out has caught In at the end), then 20 lines `CAL FILTER raw 40 ms from N: ...` and `CAL FILTER filt ...` (every second window, hundredths of a bar; each line says where it starts): the record itself, to tune `PRESSURE_KF_*` on the PC |
| `c flow [level]` | valve CLOSED, pump at `level` (60 % by default) for 30 s, the first 5 s not counted (stops at 11.5 bar): the water counted by both flow sensors, which is the same water (all of In comes back through Out). `CAL FLOW 60 %: 25.0 s \| In 40.12 ml (1.60 ml/s) \| Out 42.55 ml (1.70 ml/s) \| Out / In 106.1 % \| 5.52 to 5.61 bar`: the sensors against each other at that flow (2026-12-22) |
| `c flow [level] scale` | the same step, weighed: BEFORE it, take the return hose of the OPV out of the tank and put it into a container on the scale (no tare needed, 20 to 60 g per run). The same water is counted by In, by Out and by the scale, so the line ends with the weight gained over the same 25 s: `... \| 5.52 to 5.61 bar \| scale 40.3 g (1.61 g/s)`, which tells which sensor is wrong. `ERR no weight from the scale` when the scale does not send; the step stops if it stops sending (2026-12-22) |
| `c flow [level] open` | the valve OPEN, weighed: no portafilter, a container on the scale under the grouphead (up to 200 g per run at full level). In against the weight at the flows of a coffee and above, which the closed valve cannot reach; Out counts what the OPV lets back (next to nothing). Same line and same refusals as `scale` (2026-12-22) |
| `c stop` | stops the step running |

Either button, no water (In counts nothing at a level that pumps), a transducer fault, the dimmer or an overpressure also stop a step.
Nothing is written to the data flash and no standby happens meanwhile. Logic in `pump/PressureCalibration` (test
`test_pressure_calibration` on a simulated pump, puck and OPV).

### The pump dimmer (wired 2026-11-28, driven by the firmware in I2C since 2026-11-29)

A **RobotDyn DimmerLink** module (UART / I2C, 4 A: it has its own microcontroller, no zero-cross or PWM pin to drive) sets the power of
the vibration pump (Olab Silent Green K09541, 38 W) by phase angle, 0 to 100 %. Reference: https://github.com/robotdyn-dimmer/DimmerLink.

**Mains side** (unplug the machine before touching it):

```
 Mains L --[fuse / thermostats as before]------------------------> dimmer L
 Mains N --+------------------------------------------------------> dimmer N
           |                                       dimmer OUT --> [pump cut-off, to be validated] --> pump (terminal 1)
           +----------------------------------------------------------------------------------------> pump (terminal 2)
```

- **The dimmer must see the mains when it powers up.** At start it measures the mains frequency on its L / N before it obeys any
  command; started without mains, it stays SILENT (tested 2026-11-29: no answer at all, then answers once restarted with the mains
  on). If the mains comes AFTER its 5 V, it starts to answer but gives a mains frequency of 0 Hz (not calibrated): a software reset
  (`02 58`, no answer) with the mains on makes it calibrate, it then gives 50 Hz (tested 2026-11-29). So L / N are powered directly,
  with no relay or SSR before them.
- **The pump SSR (D4) is between OUT and the pump:** a dimmer alone does not guarantee that the pump is off. Tested on 2026-11-29: SSR
  off and dimmer at 50 %, the pump stays silent; SSR on, it runs at 50 % then 80 %; SSR off, it stops at once.
- OUT is the phase cut by the triac; the other terminal of the pump goes straight to the mains N.

**Low-voltage side** (the colours of the author's build): I2C, address 0x50, on D0 / D1 (since 2026-12-03):

| Wire of the module | Role | Nano R4 |
|---|---|---|
| yellow (TX / SDA) | SDA | **D1** |
| blue (RX / SCL) | SCL | **D0** |
| VCC | power | **5 V** |
| GND | ground | GND (common with the Nano) |

- **I2C, not UART (2026-11-29).** In UART the module hung (LED stuck on, no answer, back only when its 5 V AND its data wires were
  unplugged) when it was asked something while the pump ran: in the extractions, often after more than 100 ml; in a test with the
  valve closed, pump at 100 % and one frame a second, after 12 s; the same test without any frame held 60 s. In I2C, on the same
  wires, with no snubber and no external pull-up: 60 s with one read a second, then 60 s with 20 reads a second (1200 / 1200 good).
  The cause (the module firmware, or noise on the UART) is not known; the I2C avoids it.
- **The hardware I2C of SCI2** (`src/hw/platform/I2cBus.h`, `I2cBusRenesas.cpp`; since 2026-12-03, a software I2C before: the
  tests above were made with it, and with the wires the other way round). 100 kHz through the `Wire` class of the core
  (`TwoWire(0, 1)`: SCL = D0, SDA = D1), about 0.3 ms a transaction, one per pass of the loop. The core leaves these pins push-pull
  (wrong values read): the firmware sets them open drain after `begin()`. A transaction not over after 5 ms is given up and the bus
  opened again; a SDA held at 0 is freed (9 clocks, a stop) and counted. Tried with a test sketch (`tools/dimmer_i2c_hw.cpp`, removed on
  2026-12-22, in the git history): 3000 reads without a failure, levels read back with the mains on; the pump runs on it
  (stated by the user 2026-12-19).
- **Pull-ups are needed:** 10 kΩ from SDA and from SCL to 5 V (tested). The internal ones of the R4 do not hold the lines in this
  mode, and the module has no pull-up of its own on SCL in I2C. Not 3.3 V: the I/O of the R4 are 5 V.
- **Its reads answer the register asked by the PREVIOUS read:** write the register address and read twice, keep the second value.
  Registers: 0x00 status (bit 0 ready), 0x01 command (1 reset, 2 recalibrate, 3 back to UART), 0x02 error, 0x03 version, 0x10 level
  (0 to 100 %, written in one transaction: register then value; 50 reads back 49), 0x11 curve (0 linear), 0x20 mains frequency, 0x23
  calibration (1 done).
- **The mode is kept** in the EEPROM of the module, also after a power cut. It ships in UART (115200 8N1, frames `02` + code: `02 52`
  frequency, `02 53 00 L` level, `02 58` reset); `02 5B` switches it to I2C, register 0x01 = 0x03 back to UART (`Serial1` needs the TX of the module on D0, so the UART needs the wires the other way round).
  The test sketch of the software I2C (`tools/dimmer_i2c_d0d1.cpp`, removed on 2026-12-22, in the git history) ran the pump 60 s
  (valve closed) with 1 or 20 reads a second, then with the level changed every 50 ms between 50 and 100 % (tested 2026-11-29: 1199
  writes, 5 not acknowledged, never 2 in a row, no hang).
- **The labels are confusing:** the wire first taken for the RX of the module is its TX (= SDA). A module without its 5 V pulls its
  lines to 0.
- **In the firmware** (`src/hw/drivers/PumpDimmer.{h,cpp}`, called by `MachineControl` on every pass, one bus transaction per pass at most):
  the extraction switches the SSR and gives a level (`ExtractionController::pumpLevel()`: 0 when the pump is off, the level of the
  phase in the profile (`docs/profiles/current_auto.json`: 100 % in the pre-infusion and the extraction), 100 % when it runs otherwise, the level of the flow limit in RUNNING); the driver writes it
  (register 0x10) whenever it differs from the one confirmed, and reads it back 150 ms later. Every second it reads the frequency and
  the level in turn: a module that lost its level (it restarted) gets it again, a module that answers 0 Hz (the mains came after its
  5 V) is reset (register 0x01 = 1, at most every 10 s, nothing sent for 3 s after). After a good frequency, one 0 Hz alone resets
  nothing: it takes two in a row. A failed operation is tried again 100 ms later.
  Constants `DIMMER_*` and `PUMP_LEVEL_*` in `Config.h`.
- **A dimmer that does not answer any more:** after 3 s without a good operation and 3 failed in a row the driver is SILENT. The pump
  stops, the extraction ends in error (reason `DIMMER` in the journal); the module is still asked every second and a good answer ends
  the silence.
- **Boiler button of the app and of the bridge page:** the letter `h` answers `HEAT <°C at the grouphead> <boiler 0/1>` (`-` without a valid temperature); the page asks it every 2 s and shows "Boiler On/Off" with the temperature on its home page, green while on, red while off; a tap switches the boiler.
- **State while the machine runs:** the letter `d` on the USB serial line (115200) answers one line, e.g.
  `DIMMER I2C ready 1 | 50 Hz 420 ms ago | level 100 % asked 100 % | last answer 120 ms ago | operations 5310 lost 0 | bus recoveries
  0 | resets 0 | silences 0` (level -1: not confirmed yet; `SILENT` after ready while it is silent).
- Tested on the machine (2026-11-28, from an ESP32): 50 % for 2 s then 0 %, and 80 / 50 / 20 / 0 % for 2 s each: the pump runs; at
  20 % it was not heard. The level where the vibration pump starts to pump is to be measured (with the In sensor).
- If the pump disturbs the dimmer again: an RC snubber across the pump, after the SSR (100 nF X2 + 100 to 220 Ω, or 0.33 µF X2 + about
  165 Ω, 3 W), short wires, the data wires away from the mains.

### The water level of the tank (2026-12-23)

Optional: a Joy-IT **SEN-US01** (an HC-SR04P board) above the tank, in its **I2C mode**, on the same bus as the pump dimmer.

- **Wiring:** VCC to the **5 V**, GND to the common ground, **SDA to D1** and **SCL to D0** in parallel with the dimmer (the two 10 kΩ
  pull-ups already there serve both). The I2C mode is chosen by a **10 kΩ resistor soldered on the board**: R4 on the board of 2020, R2
  ("M1") on the one of 2021. The board is not waterproof: keep it away from the condensation above the water.
- **Protocol** (the example code of the maker): address **0x57**; the byte 0x01 starts a measurement; 200 ms later 3 bytes are read, the
  distance in micrometres, the high byte first. 2 to 450 cm; anything else is taken as no measurement.
- **The dimmer comes first.** One transaction per pass of the loop on this bus, and the sensor only gets the passes the dimmer leaves.
  It is asked **at rest only** (no extraction, flush, warm up, cooldown nor calibration), every 2 s: the order in one pass, the
  read in a later one, never a wait. While water runs the level stays the last one. A transaction that does not end is given up after
  5 ms, as for the dimmer. **A sensor that held the bus for good would silence the dimmer too**, and the pump would stop.
- **Detected at the start:** the sensor is there if it acknowledges one of its first 3 orders. One that was not is never asked again: plug
  it, then restart the machine. One that was detected and gives no distance 3 times in a row has no level (as without a sensor) until it
  measures again.
- **The level** goes from 0 % (the distance "empty", 250 mm by default) to 100 % (the distance "full", 50 mm), in a straight line. It is made of the median of
  the last 5 distances, and a change of one point is ignored (the sensor is accurate to 2 %); 0 and 100 % are always reached.
  The level is not known before 5 distances were measured, so that a bad first echo is never the level: about **8 s** at rest after the power-up, or after
  a lost sensor measures again. More if water runs meanwhile (nothing is measured then) or if a measurement gives no distance.
- **On the screen** the level is in the drop, always in the orange of the icons, in every state of the main screen. By default
  the drop **fills**: the water goes from the bottom of its inside to its tip in proportion to the height (23 rows), with the same gap to
  the outline as in the thermometer. The setting `waterlook` = 1 shows the **percentage** instead (without the % sign, smaller for 100). Without the sensor,
  or when the level is not known, the drop is empty.

  ![filling](images/water-filling.png) ![percentage](images/water-number.png)
- **At 0 % the drop blinks** as for the no-water error (hidden at once, then 600 ms shown, 600 ms hidden, no fade: `DROP_BLINK_MS`), **and nothing that
  needs water starts** (`MachineControl::tankEmpty()`): no extraction whatever the profile, no flush, no warm up, no steaming mode; the
  steaming mode is left without the cooldown, no pump runs and the boiler cools by itself, its heater off. The pushes still wake the
  machine from the standby. What already runs is never stopped by the level: the detection of the missing water by the flow does that,
  and a paused extraction still goes on with the start button.
  Without the sensor, or when the level is not known, nothing is refused. After a refill the level needs 4 to 6 s to leave 0 %, and the starts stay refused meanwhile (the
  median of 5 distances, one every 2 s), and at least 2 % of water (a change of one point is ignored). The level is read in the
  steaming mode too. A steam switch closed at 0 % does nothing, even when water is added later: open it and close it again.
- **To calibrate:** the letter `l` on the console answers `WATER sensor 1 | level 72 % | distance 106 mm, last 107 mm | readings 310 lost 0`
  (-1: not known). Read the distance with the tank full, then at the lowest level wanted, and put them in the settings `tankfull` and
  `tankempty` (the tab Settings of the page and of the app, or `s tankfull 55`). They are kept in the data flash.
- Constants `WATER_LEVEL_*` in `Tuning.h`, driver `src/hw/drivers/WaterLevel.{h,cpp}`.

**On the ESP32 board** (never run on a board yet) the sensor is an HC-SR04P with the chip RCWL-9610A, read in one of its two modes. **The machine finds which one by itself**: nothing to set, nothing to
flash. All the rest above (at rest only, every 2 s, the median, 0 %) is the same.

| | Trig / Echo | I2C |
|---|---|---|
| Module | as it is sold: pins 7 and 9 of the chip not connected | 10 kΩ on the pin 7 of the chip, pin 9 open |
| Connector of the interconnect board | J11 "LEVEL" | J10 "I2C", the same straight cable: Trig becomes SCL, Echo becomes SDA |
| Is the sensor there? | an echo says it | it acknowledges the first order |
| What a measurement takes | 20 µs of pulse and two short interrupts | two transactions of the shared bus, about 0.2 and 0.4 ms |

- **How it is found:** the measurements go to the I2C, then to Trig / Echo, in turn, until one gives a distance; that one is kept. In I2C the sensor is found at once, in Trig / Echo after 6 s, and
  its level comes 8 s later. A sensor plugged later is found too, with the machine on. After 10 failures in a row (20 s) the search starts again: a sensor moved to the other connector is found.
- **The letter `l`** ends its line with `by I2C`, `by Trig / Echo` or `searching`.
- **Where the 10 kΩ goes is to be checked on the board**: the sources disagree on the name of the place (M1 for most of them, R6 or R8 for others). With the power off, the right one is joined to
  the pin 7 of the chip by the ohmmeter.
- **Never plug a module left in Trig / Echo on J10**: its Echo pin holds SDA at 0, and the whole bus stops (buttons, dimmer, pressure). The machine then goes to its safe state, "No button".
  A module in I2C on J11 only gives no level.
- Times of the sensor (RCWL-9610 datasheet V3.0, `hardware/board/datasheets/sensors/` of the repository esp32_coffee_screen): a pulse on Trig of more than 10 µs, Echo that rises some 20 ms later, 120 ms at most
  for a measurement, in both modes. The 200 ms before the distance is taken cover them.

**Parts:** Arduino Nano R4, GC9A01 round display, CJMCU-111 encoder, MAX31865 board with a PT100, three relays
(pump, heater, valve; solid state relays in the author's build: a DC-DC one for the pump, an AC one for the heater and one for the
valve), two flow sensors (In and Out / OPV return), a 5 V power supply (2 A), the pump dimmer (RobotDyn DimmerLink).

> [!IMPORTANT]
> **Power supply.** The relays did not always switch on when the screen and the boiler were running (the pump relay stayed off,
> with the firmware driving its output correctly, a test sketch showing it). That was a **lack of power**, not a firmware matter:
> from the 5 V of the Nano (powered by a PC USB port) the input of the pump solid state relay saw only **3.4 V** with the screen
> on, just at its turn-on threshold (about 3 to 3.5 V), and over 4 V without the screen. The fix, confirmed on the machine: the
> screen (and its backlight), the flow sensors and the MAX31865 are fed directly by a **dedicated 5 V supply** (5.15 V measured,
> 2 A), not by the 5 V pin of the Nano. In the final build everything is on that supply, and the USB cable is plugged in only with the
> machine switched off (upload, debug).
>
> - Join the grounds: the GND of the supply, of the Nano, of the screen, the sensors and the relay inputs.
> - Never put the USB 5 V and the 5 V of another supply in parallel: use a USB cable without its 5 V wire to upload, or a Schottky
>   diode (1N5819) in series between the supply and the 5V pin of the Nano.
> - A 100 µF + 100 nF capacitor near the screen helps; check the voltage of a cheap supply (5.0 to 5.3 V) before connecting.
> - A mains supply without a case has live parts: put it in a closed insulating box, with a fuse on its input.

### Flow sensors and the simulator

The calibration factors, in pulses per millilitre, are `FLOW_K_FACTOR_IN` (11.81) and `FLOW_K_FACTOR_OUT` (**30.68**), both weighed on 2026-12-02, see [Calibration of the flow sensors](#-calibration-of-the-flow-sensors)).

> [!IMPORTANT]
> The board reads the **In** sensor (A1: the water entering the boiler) and the **Out** sensor (A2: the return of the OPV
> valve). Both have to be connected: the volume in the cup is In − Out − the loss.

---

## ⚙️ Configuration

Every pin, limit, timing and tuning constant is in `src/common/config/`, with comments: the pins in `Pins.h`, the limits, defaults, thresholds
and regulation in `Tuning.h`, the gestures, screen durations and animations in `UiConfig.h` (`Config.h` includes the three). The main ones:

| Constant | Default | Meaning |
|---|---|---|
| `LONG_PUSH_MS` / `DOUBLE_PUSH_MS` | 800 / 350 | Push detection times |
| `DEFAULT_TEMPERATURE` / `BREWING_TEMPERATURE_MIN` / `_MAX` | 93 / 85 / 100 | Water temperature, °C (BrewingTemp), and its limits, wherever it is set |
| `TEMPERATURE_MAX` | 150 | The highest steaming temperature, °C |
| `DEFAULT_STEAMING_TEMPERATURE` / `STEAM_SETPOINT_SHOW_MS` | 135 / 2000 | Steaming mode: SteamingTemp, °C, and how long the setpoint is shown after a turn (ms) |
| `TEMPERATURE_OFFSET` | 5 | The probe is hotter than the water at the grouphead of this machine, °C |
| `volumetric` target of `current_auto.json` | 40 | Default target volume, ml (`VOLUME_MAX` 99) |
| pre-infusion and wait of `current_auto.json` / `DEFAULT_FLUSH_SECONDS` | 10 / 5 / 5 | AUTO defaults (`WAIT` up to 30 s; `FLUSH` 1 to 10 s, `FLUSH_MIN_SECONDS` / `FLUSH_MAX_SECONDS`) |
| `DEFAULT_WARM_ML` / `WARM_MIN_ML` / `WARM_MAX_ML` | 60 / 30 / 100 | Water of the cup warming, ml |
| `DEFAULT_LOSS_ML` / `LOSS_MAX_ML` | 50 / 200 | Water that does not end in the cup: the first value, and the limit of what CAL can set |
| `CALIBRATION_GAIN` | 0.75 | How far a weighing moves the loss (1 = it replaces it) |
| `SETTINGS_RING_GLIDE_MS` | 250 | The time the gauge of the settings mode takes to grow from 0 when an edit starts, and to reach each new value (ms) |
| `SETTINGS_RING_FADE_MS` | 300 | The fade out of the part of the ring that is left in the navigation of the settings mode (ms) |
| `ARC_FIRST_DROPS_TENTHS` | 7 | The weight in the cup from which the progress arc of a weighed extraction follows it, in place of the water (tenths of g) |
| `ARC_CLOSED_MS` | 300 | How long the full circle stays, once the last drops are counted, or at the end of a phase of "Clean" (ms) |
| `ARC_SEGMENTS` / `ARC_SEGMENTS_PER_UPDATE` | 240 / 12 | Steps of the progress arc, and how many are drawn by one `update()` (see [Icons and progress arc](#icons-and-progress-arc)) |
| `ARC_DOT_SIZE` | 7 | Diameter of the dot at the tip of the progress arc and of the gauge of the settings mode, px (8 at most, the width of the ring; 0 = no dot) |
| `GRAPH_DOT_SIZE` | 5 | Diameter of the dot at the tip of the graph of the pressure while it grows (in live, then the tail of the result), px (0 = no dot) |
| `LIVE_GRAPH_SECONDS` | 30, 45, 60, 90 | What the width of the graph in live stands for, step by step (s) |
| `ROLL_DURATION_MS` / `FADE_OUT_MS` / `FADE_IN_MS` | 260 / 60 / 550 | Rolling seconds, fade out and fade in of a change of parameter or of mode (0 = instant, see [Fonts and transitions](#fonts-and-transitions)) |
| `HEATER_WINDOW_MS` | 1000 | The relay of the heater is on for a part of each window (the gains are in `boiler/BoilerModel.h`, generated: see [The regulation of the boiler](#the-regulation-of-the-boiler)) |
| `HEATER_OVERHEAT_C` | 10 | No heat with the probe this many °C over the setpoint |
| `PROBE_SILENT_MS` | 1000 | No heat when the probe has not been read for this long (ms) |
| `WATER_END_S` / `WARM_END_S` | 6 / 3 | The heat for the water stops this long (s) before its end: extraction / warm up of the cup |
| `WATER_END_BACK_S` | 2 | It comes back if more than this (s) over the value above is left after all |
| `STEAM_FULL_POWER_BELOW` | 1.0 | Steaming mode: full power this many °C under the setpoint |
| `STANDBY_MINUTES` | 30 | 0 = no standby |
| `STANDBY_SCREEN_OFF_MINUTES` | 10 | The screen goes off this long after the standby began, 0 = never |
| `PIN_STEAM_SWITCH` / `STEAM_SWITCH_DEBOUNCE_MS` | A6 / 30 | The steam switch (between the pin and GND) |
| `STEAM_TIMEOUT_MINUTES` | 5 | The steaming mode is left by itself after this long without action (0 = never) |
| `COOLDOWN_DONE_MARGIN` / `_FIRST_PULSE_MS` / `_PULSE_MS` / `_REST_MS` | 2.0 / 10000 / 5000 / 8000 | The cooldown of the boiler when the steaming mode is left: done at this many degrees over the brewing setpoint (probe), the pump pulses |
| `COOLDOWN_RINSE_MS` | 20000 | The last step of the cooldown: the pump with the valve closed, through the OPV and the Out sensor |
| `COOLDOWN_MAX_ML` / `_MAX_MS` / `_NO_FLOW_MS` | 300 / 140000 / 3500 | Its limits: volume, time, and the time without water after which it stops |
| `COOLDOWN_LAG_MS` / `_LAG_DEG_PER_ML` | 16000 / 0.07 | The lag of the probe: the water of this last time still has to cool the boiler by this many degrees per ml |
| `BACKLIGHT_FADE_OUT_MS` / `BACKLIGHT_FADE_IN_MS` | 150 / 250 | Fade of the backlight at the big changes of the screen: steaming mode and standby (0 and 0 = instant) |
| `WELCOME_MS` | 2000 | The welcome picture stays this long at start-up, ms |
| `NO_FLOW_TIMEOUT_MS` / `NO_FLOW_MIN_ML` | 5000 / 2 | No-flow safety |
| `DURATION_MAX` | 120 | An extraction stops with an error after this many seconds |
| `WATCHDOG_MS` | 5592 | The watchdog resets the board if `loop()` is blocked this long, ms. The R4 rounds UP to its steps (2796 or 5592 here; 4000 gave 5592): the build refuses more than 5592 |
| `PIN_START_BUTTON` | A0 | The start / stop button (between the pin and GND); `PUSH_BUTTON_DEBOUNCE_MS` 30 (also the select button) |
| `FLOW_K_FACTOR_IN` / `FLOW_K_FACTOR_OUT` | 11.81 / 30.68 | Pulses per ml of the two flow sensors (both weighed on 2026-12-02; Out is the Digmesa) |
| `FLOW_IN_GAIN` / `FLOW_IN_OFFSET_ML_S` | 0.906 / 0.266 | The correction of In: real flow = gain x flow read + offset (ml/s), only while In gives pulses (weighed 2026-12-22) |
| `FLOW_IN_GAP_MAX_MS` | 1000 | The longest time without a pulse, between two pulses of a slow flow, that gets the offset too (2026-12-30) |
| `FLOW_IN_PRESSURE_ML_S_PER_BAR` / `FLOW_IN_PRESSURE_FROM_BAR` | 0.0159 / 5 | ...plus this per bar over that pressure (nothing when the pressure cannot be trusted) |
| `STOP_DELAY_DEFAULT_S` / `STOP_DELAY_MAX_S` / `STOP_DELAY_GAIN_TENTHS` | 0.40 / 1.5 / 3 | Stop before the target: first delay, its limit, and how fast it is learned (default of `flowgain`; seconds of flow, see "Cup volume") |
| `STOP_SETTLE_MS` / `STOP_ANTICIPATION_MAX_ML` | 2000 / 6 | How long after the stop the water that still comes is measured, and the most the pump stops before the target |

---

## 🔨 Build and upload

With PlatformIO (board Arduino Nano R4, platform `renesas-ra`, environment `nano_r4`; PlatformIO downloads the platform at the first
build):

```
pio run
pio run -t upload
```

What is specific to the board is in `src/hw/platform/` (`Platform.h`): the external interrupts that count the pulses of the
flow sensors and note the edges of the encoder (`PinInterrupts.cpp`), and the watchdog (`PlatformRenesas.cpp`, `WATCHDOG_MS` in `Config.h`).
`src/hw/platform/nano_r4/wiring_private.h` is an empty header that the display library needs and the R4 core lacks. The R4 has
256 KB of flash and 32 KB of RAM (the firmware uses about 191 KB and 21.5 KB). Upload by the USB port: if the upload cannot find the
board, put it in its bootloader by a double push on RESET, then upload again.

The project follows the Arduino sketch layout (`coffee_screen.ino` and the `src/` folder). Libraries:
Adafruit GFX and Adafruit GC9A01A (display). The EEPROM, SPI and Wire libraries come
with the Arduino core.

The PlatformIO project is the folder `machine/` of the repository (`platformio.ini` is in it; run `pio` from there).

The USB serial of the R4 loses what is printed before a monitor has opened the port.

> [!TIP]
> **Memory.** `./tools/check_flash.sh` builds the firmware, shows its size and fails over the budget of 24 000 bytes of RAM
> (the CI runs it on every push, `tools/check.sh` before every deploy). The flash has no budget: the linker already refuses a program over the 256 KB of the board
> (`FLASH_BUDGET=<bytes>` gives an earlier alarm if you want one). Some code written to fit in the 30 KB of the Nano R3 is kept
> because it works: the screen texts drawn by `putText()`, the compressed icons, `F()` and `pgm_read_*` (no-ops on the R4).

---

## 🧪 Tests

The logic (state machine, settings, screen controller, machine, encoder, temperature, volume) is tested on a
computer, with no Arduino:

```
./test/run.sh
```

It compiles every `test/test_*.cpp` with `g++`, with stubs of the Arduino libraries in `test/stubs` and a
mock of the flow sensor in `test/mock`. The Arduino API that all the tests share (clock, pins, `Serial`, `SPI`,
`EEPROM`) is in `test/stubs/ArduinoStubs.cpp`, and `test/stubs/TestSupport.h` gives them `CHECK`. The
`test_sim_*` tests use a flow simulator (`test/mock/FlowSimulator.h`, the simulated water follows the pump relay).

The progress arc has `test_arc` (the ring between its two radii, each segment at its angle, the same pixels whatever the cuts, a clean erase),
and its dot `test_arc_progress` (at the tip at every step, the ring drawn step by step equal to a fresh one, also on the hold and on the gauge of the settings mode in both ways, none on the parts, its cost; the water, the weight and the time that fill one circle without a jump).
`test_machine_arc` follows it over whole coffees of the machine (the first drops, the wait, each way to end, the scale lost and back, the probe fault, the
overpressure) and `test_machine_arc_bare` is the same without the pressure transducer;
`test_machine_scale` follows the scale of a coffee on the ring over whole coffees (when it comes, each way it goes, the coffees without one, fast clicks in the past coffees; `test_machine_scale_files`: with the journal of the ESP32), `test_scale_ring` its drawing (the words clear of everything,
the dot for every flow, a part a pass), and `test_verdict` its rule, with the one of the journal page on the same coffees;
`test_machine_clean` runs the cleaning program on the whole machine (its five cycles, its steps on the screen with and without the scale, the select button and the console that start no water, what it must not keep, the basket forgotten, the tank empty, the backstop on a flush with the basket still in place, the choice that goes);
`test_machine_descale` runs the descaling program on the whole machine (no heat nor open valve, its volumes, its soaks, the wait for the start button, its pauses, the machine locked in it, its faults, the ON/OFF switch);
`test_machine_blind` runs both without the pressure transducer, lost and back too, on the water measured on the machine and with two OPVs (`test_blocked_way`: its detection alone);
`test_machine_probe` makes the probe fail in every phase of every coffee (it ends as without the fault, the next one is refused, the cleaning and the water are not), then leaves it without a reading (the heater alone waits for it);
`test_machine_flush` follows the water of a flush on the screen (from rest, over a result, into a warm up, with the scale);
`test_machine_reset` holds the select button in the settings mode (given up, to its end, cut by a start or by the steam; what goes back to the defaults and what stays);
`test_machine_gestures` makes the gestures of the console line `g` in every state of the machine, and sends it noise;
`test_machine_switch` opens the ON/OFF switch of the ESP32 board (what stops and stays refused, what is written before the restart, a flash that fails, a start
with the switch open);
`test_machine_link` gives the machine a scale of its own, as on the ESP32 (the same coffee as by the console, the tare, the scale that dies, the console lines of the network, the restart it asks), `test_link_scale` has the rules of that scale and
`test_link_console` the way of a line and of its answer between the web server and the loop,
`test_link_upload` the files received (nothing written while the machine works, only the firmware of this machine);
the whole interface in random walks `test_screen_walk` (the ring, the graph, the settings mode and what runs, mixed), and the ring of the settings mode `test_settings_ring` (the parts and the gap for every count, the gauge of every parameter, the time of
its glide, the fade out of the part that is left, the whole ring never in the same pass as the rows, and the ring drawn step by step equal to a fresh one).
The screen animations have their own tests: `test_roll` (the rolling digits), `test_fade` (fade out / fade in of a parameter or of
the mode, frame by frame), `test_fade_random` (random pushes and phase changes, then the screen must equal the one of quiet ones) and
`test_fade_machine` (the same during a whole extraction and its flush, with the phases and the return to ready, against a full redraw) and `test_backlight` (the fade of the
backlight at the steaming mode and the standby: the old screen untouched until the backlight is off, the new one drawn in the dark,
durations, a change during a fade). The tests of the logic of the
screen are built without animation (`run.sh` passes `-DROLL_*_MS=0 -DFADE_*_MS=0 -DBACKLIGHT_FADE_*_MS=0`), and the tests that follow the cup volume number
by number are built with a loss of 30 ml (`-DDEFAULT_LOSS_ML=30.0f`), whatever the default of the machine is.

No test opens a class by redefining `private` (`run.sh` refuses it): a test reaches the firmware from outside (the pins, the clock,
the serial line and the EEPROM of the stubs, the snapshot of the machine), else by a public accessor, else by the one named test
access of the class. [`test/README.md`](../test/README.md) says how.

**Continuous integration** (`.github/workflows/machine.yml` at the root of the repository), on every push: the tests, a `cppcheck` static
analysis, and the build of the firmware for the Nano R4, which shows the flash size and fails over the RAM
budget (`./tools/check_flash.sh`).

**Screen pictures.** `./tools/display/render_screens.sh` draws every screen with the real display code into a frame
buffer and writes the PNG files of `docs/images` (needs `g++` and Python with Pillow). Run it again after a
change of the display code or of a font (`tools/display/generate_fonts.py`).

**The orange on the real screen.** `tools/display/color_picker/color_picker.cpp` (`pio run -e color_picker` from `machine/`; `tools/check.sh` does
not build it) takes the place of the firmware for a moment: on the left the orange of the icons (`COLOR_ICON`), on the right another one, on an
icon, two tags and a patch. A turn of the encoder changes the value selected (hue, saturation, brightness, backlight), a short push
selects the next one, a long push goes back to the reference. The number at the bottom is the RGB565 to write in `Layout.h`; each
change is also a line `COLOR` on the serial. Heater, pump and valve stay off, the data flash is not touched. It goes to the R4 through
the bridge as `flash_image` does (`curl`, with `.pio/build/color_picker/firmware.bin`); `sh tools/check.sh deploy r4` brings the firmware back.

---

## 🧱 Code architecture

The list of the files is below. How they work together (the layers and who may include whom, who owns what, the snapshot and the
requests, one pass of the main loop, where a new thing goes) is in [`ARCHITECTURE.md`](ARCHITECTURE.md); why it is so, in
[`DECISIONS.md`](DECISIONS.md).

```
coffee_screen.ino          setup / loop, watchdog
platformio.ini             the PlatformIO project: board, pinned libraries, the include path of the board
src/
  app/
    CoffeeMachine          the application: owns the control, the user interface and the console; the order of the steps of a pass, when the screen
                             allows a write of the data flash, and a change of the settings from the console (which concerns the control and the draft)
  core/                    what measures, decides and drives
    control/
      MachineControl         the control: owns every module that measures, decides or drives, the settings in force and the snapshot; decides what the
                               requests of the interface and of the console do; knows nothing of the screen, the gestures or the serial line
      ExtractionController   the sequencer of an extraction, a flush, a warm up: states, starts and stops, the steps of a pass  (its `update()` is a row of steps: pause, no-flow safety, end of the phase, countdowns, target volume, maximum duration)
      ShotLearning           what is learned from the extractions outside the settings (stop delays, barloss, first drop), kept per profile and written when quiet
      MachineModes           the steaming mode, the cooldown of the boiler that follows it and the standby; whether the boiler may heat
      SafetyRules.h          the rules of the safeties the control carries out (overpressure, utility, empty tank, silent dimmer), and in its header the list of
                               ALL the safeties of the machine with their place (pure logic)
      NoFlowWatch.h          the no-flow safety: the pump runs, no water enters (pure logic)
      BlockedWay.h           the way out of the water is closed, told by the flow in a utility without the pressure (pure logic)
      PhaseSetpoint.h        the setpoint of a regulated pump, with the transition of its phase, over the time or the water (pure logic)
      OnDemandWater.h        what the flush and the warm up count; a warm up that goes on from a flush (pure logic)
      ExtractionOutcome.h    what an extraction gave and how it ended; what makes it calibratable (data)
      PhaseProgress.h        the countdowns and the progress of a phase, for the screen (functions)
      WaterEnd               the water is about to stop: predicted from what is left (pure logic)
      ExtractionJournal      the line and the flow curve of the AUTO extraction, for the journal
      VerdictRule.h          slow, normal, fast, low pressure: the verdict of a coffee, the same rule as on the journal page (pure logic)
      PastCoffees            the past coffees shown again at rest: the list, the one chosen, its readings of the data flash, one per pass
      JournalLines           the two places that make a line of the journal (extraction end, overpressure stop), pure functions
      FlowRecorder           the curve of the flow In and Out of an extraction
      LiveSamples            the measures of an extraction told every 100 ms, for the bridge (as lines: ConsoleEvents)
      PuckResistance.h       the end of an "Auto" pre-infusion: the puck resists (pure logic)
    volume/
      Volume                 where the water of an extraction is counted (the interface the sequencer asks)
      CupCounter             the two sources below, the choice of one at the start, the fall back when the scale is lost, what is learned
                               on them; owned by MachineControl, given by reference to ExtractionController and ShotLearning
      FlowVolume             source: the flow sensors, (In - Out) - loss
      ScaleVolume            source: the cup weighed by the Bluetooth scale
      Scale                  the weights sent by the bridge
      FirstDrop.h            the delay from 1 bar to the first drop, learned (pure logic)
      StopDelay              the stop before the target and the delay it learns (pure logic)
      LossCalibration        the loss corrected by a weighing of the cup, CAL or the scale (pure logic)
    boiler/
      HeaterController       the relay of the heater: its window, what keeps it off
      BoilerControl          the power needed, from a model of the boiler (pure logic)
      BoilerModel.h          its gains, generated by tools/mpc/export_firmware.py
      BoilerCooldown         the cooldown of the boiler when the steaming mode is left (pure logic)
    pump/
      PumpController         the pump (SSR and level) and the valve relay, the overpressure lock, the regulation
      PressureControl        the level of the pump that holds a pressure (pure logic)
      PressureCalibration    the calibration of the pressure from the console (pure logic)
      HoldMeasure            the pressure and the flow a phase ends with, for a held flow (pure logic)
      FlowLimit              the flow limit of the main extraction: the level of the pump (pure logic)
    storage/
      SettingsStore          the settings and the learned values in the data flash: layout, addresses, validation of what is read back
      StorageScheduler       the writes to the data flash that can wait, their order: one block operation at most per pass, none unless quiet
      Journal                the last extractions and their flow curves (EEPROM ring)
      JournalFormat          a line of the journal as the console prints it
      JournalText            the whole text of the journal (the answer to j), made piece by piece for whoever sends it
      BootLog                why the board restarted, for the last starts
      Flash                  the only door to the EEPROM (reads and writes), one block operation per block touched
                               (FlashXiao.cpp, FlashZonesXiao.h: the same door on the ESP32-S3, in NVS and LittleFS; port in progress)
  user/                    the user's side: the gestures and the screen
    ui/
      UserInterface          the user's side: what the gestures do, the settings mode, the draft of the settings and the screen; reads the snapshot only
      UserInput              the gestures (encoder, select and start buttons, steam switch) and the settings mode, turned into events for the interface
      ParameterEditor        the settings being edited, the parameter selected, the cycle, the limits, the entry of CAL (pure logic);
                               owned by UserInterface, read by the screen
      ParameterPanel         the changes of the settings being edited that the screen follows: the editor first, then the screen told
      ScreenFeed             what the screen shows of the machine, read from the snapshot, the draft of the settings and the settings mode only (section 4 of a pass)
    display/
      ScreenController       what is shown and when it is redrawn (dirty flags, fades of the rows); reads the draft through a DraftView, never changes it
      DraftView              what the screen reads of the draft (settings, parameter selected, weight of CAL): implemented by ui/ParameterEditor
      Blinker, DigitRoll,    the timing of the animations: blinking (FLUSH tag, drop), rolling digits,
      BacklightFade            fade of the backlight at a big change of the screen
      ProfileScreen          the profile screen: its dots, the roll of its number, the fade of its name
      ProgressRing           the ring around the screen: the progress arc, the parts and the gauge of the settings mode, the scale of a coffee
      PressureGraph          the graph of the pressure, in live or of a result: which curve is wanted, what the screen holds
      Display                drawing of the fields of the screen
      DisplayText            the text engine: anti-aliased glyphs, numbers that roll
      DisplayIcons           the icons and the pictures
      DisplayArc             the progress arc around the screen, and the erasing of the zones that never touches it
      DisplayGraph           the pixels of the graph of the pressure (integers only)
      Screen.h               the GC9A01 driver with a fast SPI output
      Layout.h               colours, sizes and positions
      Fonts.h                the anti-aliased fonts (generated by tools/display/generate_fonts.py from Poppins Bold)
      IconsData.h            the icons and the welcome picture, compressed (generated from tools/display/icons_raw.h)
  console/
    SerialConsole          the commands of the USB serial line (j = journal, p = performance trace)
    RemoteSettings         the names and the limits of the settings of the line s (the phone)
    ConsoleCommands        the answers that need the machine (s settings, c calibration, o valve, g gestures, status lines); reads the snapshot and the settings in force, asks the control through ConsoleRequests (a change of the settings: the application, ConsoleHost)
    LateLine.h             may a line start the pump or open the valve: the web server does not give those late
    ConsoleEvents          the lines the machine says by itself (TARE, the samples S, S END / S DROP, NEWSHOT), for the bridge and the app
  link/                    the ESP32 only (port in progress): what the bridge does for the R4
    LinkXiao               what the application gives and takes, model/MachineLink.h
    ScaleXiao              the Bluetooth scale, in a task of its own (the library of bridge/lib)
    WebXiao                the web server: the routes of the bridge, in a task of its own, and the watch over it
    WifiXiao               joins the Wi-Fi and keeps it
    ProfilesXiao           the routes of the profiles kept in files
    ProfileOrder.h, ProfileAnswers.h   a checked profile on its way to the loop, and what is answered (pure logic)
    FileRoom.h             what an app may take of the files: the room of the journal, of the curves and of the profiles is kept (pure logic)
    LogXiao                the last events, and the page /log
    UpdatesXiao            the firmware and the phone app received by the network
    GuardedUpload.h, UploadChecks.h   a file received at rest only, and what it must be (pure logic)
    HandOver.h             all that the main loop and the tasks of the link share
    LineMailbox.h          a console line on its way to the loop (pure logic)
    ConsoleRing.h, ConsoleTee.h, CommandAnswer.h   what the console says, for the web server, and where an answer ends (pure logic)
    MachineWord.h          what is told of the machine without the console (pure logic)
    ScaleFeed.h            the battery before the weights, a tare sent at once or never (pure logic)
    HeldServer.h           how long a request may have waited behind another (pure logic)
    FlashGate.h            may a task write in the flash now (whose turn it is to use the files: hw/platform/xiao_s3/FileLock.h)
  hw/                      the parts of the board
    drivers/
      CJMCU111               rotary encoder + push button (short, double, long push)
      PushButton             the start / stop and select buttons: debounce, push and long push
      SteamSwitch            the two position steam switch: debounce, closed and opened
      TemperatureSensor      MAX31865 reading, validity, filter, PT100 polynomial
      FlowSensor             flow sensors (the pulses the board counted, as volumes and rates); replaced by a mock or a simulator in the tests, but in test_flow_sensor
      PressureSensor         the pressure transducer: conversion, faults; PressureFilter, its Kalman filter (pure logic)
      PumpDimmer             the dimmer of the pump (I2C): level written and read back, silence detected
      WaterLevel             the ultrasonic sensor of the tank: detected at the start, distance and level
      DigitalOutput          an on / off output, active high: the heater relay, the pump SSR, the valve relay (owned by HeaterController and PumpController)
    platform/
      Platform, I2cBus       what is specific to the board (watchdog, interrupts, ADC timer of the pressure, I2C of the dimmer and of the water level sensor)
      DistanceSensor         one measurement of that sensor: DistanceI2c, and on the ESP32 DistanceTrigEcho too, chosen by DistanceSearch
      ConsoleOut             console text that never blocks the loop; where it goes (the USB, or another destination)
      FormatFixed            a number as text for the console lines, without the float printing of printf
      Perf                   the performance trace (longest loop pass, drawing, flash operation), printed by the console command p
  common/                  what every layer may include
    config/
      Config.h               includes the three files below
      Pins.h                 the wiring of the board
      Tuning.h               limits, defaults, thresholds, calibrations, safeties, regulations
      UiConfig.h             gestures, screen durations, animations
    model/
      ShotProfile            the profile of an extraction and its phases
      ProfileReader, JsonText   a profile read from its JSON, with the checks of the converter (the ESP32 only)
      ProfileSlots.h         who has each slot (the ESP32 only)
      ProfileKeeper.h        what the application asks of the profiles kept in files (the ESP32 only)
      Profiles.h             the profiles of docs/profiles/*.json (generated by tools/profile_to_header.py)
      ExtractionState.h      the phases an extraction goes through
      Settings               the values the user sets and what each profile keeps for itself (plain data and its logic)
      PressureCurve          the pressure of the last extraction and its setpoint, for the screen: a pointer to the samples of the recorder, no copy
      PastCoffee             the past coffee shown again: its values, its pressures and their setpoints, for the screen
      Verdict                how a coffee ran: slow, normal or fast, its flow, the pressure missed
      MachineSnapshot        what the machine is in a pass (temperature, pressure, extraction, scale, modes), taken once after the control
      MachineRequests        what the interface asks of the control (starts, stops, tare, settings validated, weight of CAL): the only way back
      RemoteGesture          a gesture made from the console, and where the user is in the menus, for its answer
      LearnedValues          what the machine learned (stop delays, barloss, first drop of each profile), published by the control for the list of the console
      ConsoleRequests        what the console asks of the control (a learned value set, calibration of the pressure, valve, status lines of its drivers)
      BoilerStep             a step of the regulator of the boiler, for its trace (console line t)
      MachineEvents          what the control tells by itself: the tare asked of the scale, the samples of an extraction and their end, the journal changed, the trace of the boiler
      PressureCalibrationStep.h  the names of the steps of the calibration of the pressure
test/                      host tests (run.sh, stubs, mocks)
tools/                     size and RAM budget (check_flash.sh), layers (check_layers.sh), profiles (profile_to_header.py), the firmware put on the ESP32 (esp32_deploy.py)
  display/                 screen pictures (render_screens), fonts (generate_fonts), icons and welcome picture (compress_icons, icons_raw.h,
                           welcome_from_svg), the orange chosen on the real screen (color_picker, a sketch flashed on the board)
  flow/                    the flow sensors and the pump: sketches flashed on the board (flow_calibration, pump_level), the correction of In
                           (flow_in_correction), the cup counted without the scale (no_scale_estimate)
  journal/                 the journal as a page (journal_view), erased (journal_clear), written back (journal_restore, its data, their generator)
  mapping/                 the map of the data flash (flash_map), the backup of the machine and its way back (flash_backup), its bytes read and
                           written (flash_image, a sketch and its PC side), the journal converted (journal_migrate)
  mpc/  first_drop/        the studies of the boiler model and of the first drop, with their records
docs/                      this documentation, ARCHITECTURE.md, DECISIONS.md, the profiles (JSON), the calibration data, images/ (the screen pictures)
.github/workflows/         continuous integration: tests, cppcheck, firmware build
```

The main loop is cooperative: no RTOS and no `delay()`. Each pass calls `CoffeeMachine::update()`, which
calls in a fixed order the steps of the console, of the user interface (`UserInterface`: polls the encoder and the buttons, redraws
what changed) and of the control (`MachineControl`: runs the extraction, reads the temperature, drives the heater).
The modules do not know each other: `MachineControl` connects those that measure and drive (the heater and the extraction
receive their inputs as parameters); the interface and the console only see its snapshot and ask through `MachineRequests` and
`ConsoleRequests`.

**Conventions.** Identifiers and comments are in English. A source file has the name of the class it holds
(`CoffeeMachine.cpp`), the data members of a class end with `_` (`pumpPin_`), and the tests, tools and
scripts are in snake_case.

---

## 🙏 Credits

- The encoder driver is the project's own, rewritten from the datasheet and the tests; an earlier version came from the
  [CJMCU-111 rotary button demo](https://github.com/ChrisPHL/CJMCU-111-rotary-button-demo) of Christian Pohl (GPL v3) and is no
  longer used.
- Ideas from similar open source projects: Gaggiuino, CleverCoffee, espgaggia.
