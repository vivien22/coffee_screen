<div align="center">

# ☕ coffee_screen

**An open firmware that turns an espresso machine into a precise, programmable one. Arduino Nano, round colour screen,
one knob.**

Built and used every day on an **Ascaso Steel Uno Pro**: it controls the boiler temperature, runs the pump and the
3-way valve, and measures the coffee that really ends in the cup.

<img src="docs/images/extraction.gif" alt="One extraction on the round screen: pre-infusion, then the live pressure graph with its setpoint in grey, the weight and the progress arc up to the target, and the result" width="280">
<br>
<sub>One extraction with the profile "Adaptive", about 4 times faster than real. In grey: the pressure asked for.</sub>

<img src="docs/images/auto-ready.png" alt="Ready" width="200">
<img src="docs/images/auto-running.png" alt="Extraction in progress" width="200">
<img src="docs/images/steaming-pressure.png" alt="Steaming mode" width="200">

![Arduino Nano](https://img.shields.io/badge/board-Arduino%20Nano%20R4-00979D)
![PlatformIO](https://img.shields.io/badge/build-PlatformIO-F5822A)
![Tests](https://img.shields.io/github/actions/workflow/status/vivien22/coffee_screen/machine.yml?label=tests)

[Features](#-features) · [How it feels](#-how-it-feels) · [Hardware](#-hardware) · [Get started](#-get-started) ·
[Quality](#-quality) · [Documentation](docs/DOCUMENTATION.md)

</div>

> [!WARNING]
> This code is not a substitute for an independent thermal fuse / thermostat on the boiler.
> You work on a mains-powered machine with hot water and pressure: do it at your own risk.

---

## ✨ Features

### Brewing
- **Brew by volume.** Set the millilitres you want in the cup; two flow sensors (water in, water out) measure what stays in
  the system, the part that does not reach the cup is deducted, and the pump stops at the target.
- **It learns.** The water keeps coming for a moment after the pump stops: the machine measures it after each extraction and
  stops that much earlier next time, so the cup lands on the target.
- **Calibrate in one step.** Weigh the cup, type the weight: the machine corrects its estimate of the loss.
- **Pre-infusion** by volume, with an optional **soak** time, then the extraction. Each step before it can be switched off by setting it to 0.
- **Flush and cup warming** on demand: a push of the select button rinses the grouphead (1 to 10 s), a long push runs
  60 ml (30 to 100) into the cup to warm it.
- **Manual and Time profiles**: the pump runs until the next push, or for the set duration ("Time"); the screen shows the volume and the time.

### Pressure (with the pressure transducer)
- **The pressure drawn in live**: during an extraction the screen shows the pressure and its curve, from the pre-infusion to the stop, then the whole
  curve with the result.
- **Pressure and flow profiles**: "Flat" holds a pressure, "Adaptive" a ramp to 9 bar and then the flow through the puck. The profiles are JSON
  files in the GaggiMate format ([profiles](docs/profiles/ARCHITECTURE.md)), made in the **[profile editor](docs/DOCUMENTATION.md#profile-editor)** of the
  journal page, phase by phase, with a chart of the setpoints.
- **Cleaning program**: "Clean", the last profile of the list, does a backflush with a blind basket, five times 10 s at 9 bar
  ([how to use it](docs/DOCUMENTATION.md#the-cleaning-program)).
- **Descaling program**: "Descale", after "Clean", passes the descaler and then clear water through the boiler and out by the steam wand, then rinses the grouphead
  ([how to use it](docs/DOCUMENTATION.md#the-descaling-program)). Once started, the machine is locked in it until the end of the rinse, or until it is switched off and on.
- **The pressure of "Flat" changed while it brews**: a turn of the knob moves it by 0.5 bar, for that coffee only.

### Temperature
- **Boiler control from a model of the boiler** (an LQG regulator: Kalman filter and LQ state feedback) that knows the water flow: when cold water enters the boiler the heater anticipates
  instead of reacting late. PT100 probe on a MAX31865, with an offset to show the temperature of the water, not of the probe.
- **Steaming mode**: a two position switch selects a dedicated mode: the machine only regulates the boiler at the steaming
  temperature (135 °C by default), no extraction, the temperature alone on the screen. Opening the switch goes back, through a cooldown of the boiler.
- **Two saved setpoints**: brewing and steaming temperatures are kept apart.
- **Standby** after 30 minutes without activity: heater off, a picture on the screen, switched off 10 minutes later, any action wakes it up.

### Screen and controls
- **A round 240 x 240 colour screen** (GC9A01) that only redraws what changed: no flicker, even while a value is edited.
- **One rotary encoder and a select button**: turn to change the value shown in large digits, hold the knob, turn to pick a setting, push the button to edit it and again to validate. A separate **start / stop button** brews and stops. There is no "save": the settings are stored in the
  EEPROM a moment (1.5 s) after they are set, never during an extraction.
- **A welcome picture** at start-up and in standby.

### Journal
The last 49 AUTO extractions are kept in the EEPROM: how each one ended (target reached, stopped by the button, no water...), the water
counted by the two sensors, the loss, the settings used and, if you weighed the cup in CAL, its weight. For the last 20 of them the flow of the water
through the In and the Out sensor is recorded every half second too. The machine prints all of it on its USB line, to understand a cup that went wrong
([The journal](docs/DOCUMENTATION.md#the-journal-of-the-last-extractions)), and [`web/journal_viewer.html`](../web/journal_viewer.html) draws the charts, with the curves of the flow In,
the flow Out and the volume Out. An Android app ([`app/`](../app/) at the root of the repository) shows the same page on a phone, over the Wi-Fi
([On a phone](../app/README.md)).

<table>
<tr>
<td align="center" valign="top"><img src="docs/images/journal-page-example.png" width="400"><br><b>The journal</b>: an "Adaptive" coffee (from the simulator)</td>
<td align="center" valign="top"><img src="docs/images/profile-editor.png" width="400"><br><b>The profile editor</b>: the same profile</td>
</tr>
</table>

### Safeties
No-water detection (the pump stops and the screen says so), maximum duration of an extraction, probe fault detection
(heater off, `ERR` on the screen), watchdog reset. The details are in
[Safeties](docs/DOCUMENTATION.md#-safeties).

---

## 🎛 How it feels

| You do | The machine does |
|---|---|
| Turn the knob | changes the setting shown in large digits (volume, pre-infusion, warm, flow limit, wait, flush, temperature) |
| Turn the knob to the right at rest, or while the result of an extraction is shown | opens the profile screen |
| Turn the knob to the left there | shows the past coffees again, one after the other: weight or volume, duration, pressure graph |
| Turn the knob while "Flat" holds its pressure | changes that pressure, 0.5 bar per notch, for this coffee only |
| Push the select button | flushes the grouphead at once (a push stops it) |
| Hold or double push the select button | warms the cup with water (a push stops it) |
| Hold the knob | opens the settings mode (an arc fills while you hold): turn to pick a setting, push the select button to edit it and again to validate; the ring around the screen shows where you are in the list, then the value between its limits while you edit it; push the knob or double push the select button (or wait 5 s) to leave |
| Hold the select button 3 s in the settings mode, while picking | puts the settings of the chosen profile back to their defaults (the ring fills while you hold; let go before the end to change nothing) |
| Press the start button | starts the extraction; during it, ends it (the programs "Clean" and "Descale": pauses it, the next press resumes it); clears the "no water" error |
| Close / open the steam switch | enters / leaves the steaming mode |

<table>
<tr>
<td align="center"><img src="docs/images/auto-preinfusion.png" width="170"><br><b>Pre-infusion</b></td>
<td align="center"><img src="docs/images/auto-running.png" width="170"><br><b>Extraction</b></td>
<td align="center"><img src="docs/images/auto-flushing.png" width="170"><br><b>Flush</b></td>
<td align="center"><img src="docs/images/set-temperature.png" width="170"><br><b>Setting</b></td>
<td align="center"><img src="docs/images/steaming-pressure.png" width="170"><br><b>Steaming</b></td>
</tr>
</table>

> These pictures are not mock-ups: they are drawn by the real display code, on a computer (`./tools/display/render_screens.sh`).
> The text is anti-aliased (Poppins Bold), and the screen fades smoothly when you change the parameter or the mode
> ([Fonts and transitions](docs/DOCUMENTATION.md#fonts-and-transitions)). During an AUTO extraction a thin arc around the screen shows
> the progress towards the target volume ([Icons and progress arc](docs/DOCUMENTATION.md#icons-and-progress-arc)).

---

## 🔌 Hardware

| | |
|---|---|
| **Board** | Arduino Nano **R4** (RA4M1). The Nano R3 version is on the [`r3` branch](https://github.com/vivien22/coffee_screen/tree/r3), no longer developed |
| **Screen** | GC9A01 round display, 240 x 240 |
| **Input** | CJMCU-111 rotary encoder, a select push button (A5) and a push button to start / stop |
| **Temperature** | MAX31865 amplifier + PT100 probe |
| **Water** | pump relay, 3-way valve relay, two flow sensors (In, and Out on the return of the OPV valve) |
| **Pressure** | transducer 0-12 bar, 0.5-4.5 V (optional: without it no graph, and no "Adaptive", "Flat", "Clean" nor "Descale") |
| **Heating** | boiler relay, driven by a model of the boiler |
| **Power** | everything is powered by the external 5 V 2 A supply (the Nano, the screen, the sensors, the probe board) |

> [!WARNING]
> The USB cable must only be plugged in with the machine **switched off**, to upload the firmware or to debug.

The pin table, the notes on the power supply and on the relays, and the calibration of the flow sensors are in
[Hardware and wiring](docs/DOCUMENTATION.md#-hardware-and-wiring).

---

## 🚀 Get started

You need [PlatformIO](https://platformio.org/) and the parts above wired as described in the documentation.

```
git clone https://github.com/vivien22/coffee_screen.git
cd coffee_screen/machine
pio run -t upload                          # Arduino Nano R4
```

Everything that depends on your machine is in `src/common/config/` (`Pins.h`, `Tuning.h` and `UiConfig.h`, all included by `Config.h`): the
pins, the limits and defaults of the settings, the temperature offset, the calibration factors of the flow sensors. Each option is
described in
[Configuration](docs/DOCUMENTATION.md#-configuration).

---

## 🧪 Quality

The firmware drives a heater, a pump and a valve, so it is tested like software that matters:

- **Host tests**: the logic (extraction phases, stop before the target, heater, safeties, screen redraw, settings) runs on a
  computer with stubs of the Arduino libraries: `./test/run.sh`. Critical tests are checked by mutation: breaking the code
  must make them fail.
- **Pixel tests**: the screen code is run against a faithful copy of the Adafruit GFX font engine, its texts are counted pixel
  by pixel against the real library, and the pictures above are generated from it. The animations (rolling seconds, fades)
  are tested frame by frame, and with random pushes against a full redraw.
- **Continuous integration**: every push runs the tests, builds the firmware for the R4, checks the memory use,
  and runs cppcheck.

See [Tests](docs/DOCUMENTATION.md#-tests), [how a test reaches the firmware](test/README.md) and the
[architecture of the firmware](docs/ARCHITECTURE.md).

---

## 📖 Documentation

The full description is in **[docs/DOCUMENTATION.md](docs/DOCUMENTATION.md)**:

| | |
|---|---|
| [The screens](docs/DOCUMENTATION.md#-the-screens) | every screen, with its picture |
| [Using the machine](docs/DOCUMENTATION.md#-using-the-machine) | the encoder, the two modes, the start button, the steaming mode, what is saved, standby |
| [Extraction phases](docs/DOCUMENTATION.md#-extraction-phases) | pre-infusion, wait, extraction, flush |
| [Cup volume and calibration](docs/DOCUMENTATION.md#-cup-volume-and-calibration) | how the volume is measured, the loss, the stop before the target |
| [Calibration of the flow sensors](docs/DOCUMENTATION.md#-calibration-of-the-flow-sensors) | the measured factors and the report |
| [Safeties](docs/DOCUMENTATION.md#-safeties) | every protection |
| [Hardware and wiring](docs/DOCUMENTATION.md#-hardware-and-wiring) | pins, boards, power, relays |
| [Configuration](docs/DOCUMENTATION.md#-configuration) | every option of `Config.h` |
| [Build and upload](docs/DOCUMENTATION.md#-build-and-upload) | environments, libraries, memory |

For whoever reads or changes the code:

| | |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | the layers, who owns what, how the data moves, one pass of the main loop, where a new thing goes |
| [docs/DECISIONS.md](docs/DECISIONS.md) | why it is so: what was asked, validated, measured or dropped, with the dates |
| [docs/profiles/ARCHITECTURE.md](docs/profiles/ARCHITECTURE.md) | the profiles and the two sources of the cup volume |
| [test/README.md](test/README.md) | the host tests |
| [CLAUDE.md](CLAUDE.md) | the working rules in force |

---

## 🙏 Credits

The encoder driver is the project's own, rewritten from the datasheet and the tests; an earlier version came from the
[CJMCU-111 rotary button demo](https://github.com/ChrisPHL/CJMCU-111-rotary-button-demo) of Christian Pohl (GPL v3) and is no
longer used. The screen uses the Adafruit GFX and GC9A01A libraries.

The cup of the welcome picture and of the icon of the Android app comes from the [Twemoji](https://github.com/jdecked/twemoji)
"hot beverage" emoji (graphics © Twitter, Inc. and other contributors, licensed
[CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/)), recolored in the orange of the screen.
