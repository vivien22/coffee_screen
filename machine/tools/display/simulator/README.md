# The screen simulator

The real firmware running on the PC, with its screen live in the browser: to SEE an animation before a build and a flash. It is the code
of `machine/src`, compiled for the PC with the Arduino stubs of the tests (`test/stubs`): nothing of the interface is written again here.

## The design, and why

One program (C++, `g++` of the host tests) that runs the firmware and serves the page itself, on `127.0.0.1` only:

- **The firmware** runs pass by pass (`CoffeeMachine::update()`) on a simulated clock, the one `millis()` reads. The passes wait for the
  clock of the PC, so that one second of the machine lasts one second.
- **The screen** is the frame buffer of the stub `Adafruit_GFX`, the one `render_screens` makes the pictures of the documentation from. The
  page asks for it as often as the browser draws, and shows it round, under the light of the backlight.
- **The inputs** of the page become levels on the pins (encoder, buttons, switch): the debounce, the long and the double pushes are
  those of the firmware.
- **The rest of the machine** (water, pressure, boiler, scale) is a small model fed by the outputs of the firmware.

What was set aside:

- a window of its own (SDL or another library): nothing of the kind is on this PC, and nothing is to be installed for this tool;
- a Python server between the program and the page: a second process, a protocol between the two and one more copy of each frame, only to
  save the hundred lines of sockets that the program needs to answer the browser;
- the drawing sent as a list of windows and pixels: a frame is 115 KB and never leaves the PC, so the whole buffer is sent every time and the page
  cannot be out of step with it.

## How to start it

    sh machine/tools/display/simulator.sh

On Windows and on Linux (`g++`, Python with Pillow for the checks). It builds (a few seconds), starts and opens the page; Ctrl+C in the terminal stops it. `PORT=8300` before the command chooses another
port than 8240, `--build` only builds, `--check` compares it with the pictures of the documentation (below), `--help` lists
all of it. An unknown option or a journal file that does not exist is refused before the build: nothing starts. The settings and the past
coffees stay from one run to the next, in a file of the temporary folder; "restart, blank flash" forgets them.

## The keys and the buttons

| On the machine | In the page |
|---|---|
| turn of the encoder | wheel over the screen, or the left and right arrows |
| push of the encoder | click on the screen, or `E`; held, it is a long push |
| select button | `S` |
| start / stop button | space |
| steam switch | `T` |
| | `P` pause, `.` next pass that draws, `,` one pass |

The buttons also put the scale and the water on or off, take the cup with its coffee off the scale or put an empty one there ("cup on it":
while the scale is on, the screen shows its weight, so a coffee left on it stays shown; a push of the encoder tares), heat or cool the boiler at once, choose the level of the tank, run
a whole coffee, slow the time down to a tenth or speed it up ten times. "3 past coffees" makes three at once, for the recall.
The tap of the steam wand, closed at the start, has no button: the order `wand open` or `wand closed`, sent by a script (`simulator_client.py`), for the descaling program.
The line at the bottom is the console of the machine: the same letters as over USB (`p`, `v`, `s volume 40`...).

## The time a drawing takes

On the PC a drawing takes no time; on the board it holds the loop. Each pixel, window, flash block and pass therefore costs a time
on the simulated clock (`pass_cost.cpp`), and the table lists the passes over 20 ms, in colour from 50 ms.

**These costs are averages**, not a measurement of each: 1.1 us per pixel and 40 us per window come from three drawings timed on the
board on 2026-12-27 (`pass_cost.h`): 6 % too short at most on a whole screen, 12 % on the ring. Good to compare two ways to draw, not to promise a duration. The
computation is not counted apart (a drawing with much of it is longer on the board), nor the reading of the data flash. To make them better: the
line `TASKS` of the letter `p` on the board, against the same drawing here.

## A real coffee again

The journal keeps the curve of the last coffees. One of them can take the place of the model of the water: the board restarts with the settings of that
coffee (profile, target, pre-infusion, loss, delay of the stop), pushes start, and its sensors read what they read that day at each
moment. The firmware does the rest for real: phases, pump, screen, stop, result. Under the list, the page shows the line of that day, the one
of the replay and how far the two pressures are. The settings of the simulator stay those of the coffee.

The journal comes from:

- the machine: "read from the machine" asks its bridge on the Wi-Fi, by its route `/journal` (which only
  reads), and keeps a copy. `BRIDGE=192.168.1.20` before the command for another address than `coffee-screen.local`. It needs `curl`, that
  Windows and most Linux have. With the machine off, the bridge gives the journal it kept; no answer is said after 8 s. Not by USB: the
  serial port may be in use, and a saved capture does the same;
- a copy in the folder `journals/` beside this file, which git ignores (the journal is the data of the user): the page lists them;
- a file: "a file..." in the page, or its path after the command: `simulator.sh docs/calibration/journal_2026-12-22.txt` (from `machine/`).
  It is a saved answer to the letter `j`: a capture of the console or of the journal page.
| Signal | |
|---|---|
| In, Out | recorded: the volume of each half second. Derived: a constant flow inside it |
| pressure, temperature shown | recorded at the end of each half second (0.1 bar, 0.5 C). Derived: a straight line between two |
| weight in the cup | recorded, when the coffee was weighed. Derived: constant inside a half second |
| the time after the stop | the firmware may stop a little before or after that day. Before: the samples of after the recorded stop come at once. After: the last sample with the pump on goes on |
| the stop by the user | derived: the button is pushed when the recorded pump stopped |

An old curve has less: no pressure then reads 0 bar, no weight means no scale, no temperature leaves the boiler to its model, and
a loss of 0 is replaced by what did not reach the cup.

What may differ from that day:

- the stop, by a second or some grams: the delay of the journal line is taken as the one of the start, and the timing of each weight is not
  recorded;
- what the machine had learned and its other settings (target temperature, first drop...) are not in the journal: they are those of the simulator;
- the heater dot, decided again now; the pump asked by the firmware changes nothing to the water: a profile or a regulation that is
  modified is NOT judged by a replay;
- the temperature goes a second time through the filter of the probe, so it lags;
- a coffee stopped by a fault of the sensors may give no line, and then no result.

## What it does NOT simulate

- the time of the processor, beyond the guess above: a slow computation is not seen;
- the I2C and SPI buses, the interrupts, the watchdog, the pulses of the dimmer, the electrical noise;
- the real water: the pump, the puck (`puck <x> <e>` in `simulator.cpp` makes it open as the water passes), the boiler and the scale are simple models, good enough to go through the screens, not to tune a regulation;
- the bridge and the app: the scale is what the bridge would send, nothing else of them is here;
- the colours and the light of the real screen: the page shows the values sent to it, the eye decides on the machine.

## The check

    sh machine/tools/display/simulator.sh --check
    sh machine/tools/display/simulator.sh --check full

About 5 s, Python with Pillow (`PYTHON=` chooses it). The machine is paused between two orders and its clock goes as fast as the PC can, as for the
trials. It reaches seven states by the gestures and compares each pixel inside the
glass with the pictures of `docs/images`, and checks that two coffees of `docs/calibration` replayed end as they did: 9 lines.
`tools/check.sh` runs this one, and so does the CI on Linux, with the trials. The pictures were drawn on Windows; the only function of the
mathematical library that decides a pixel is the `atan2f` of the ring, and it does so to the last bit only on the diagonals, where its result is exact.

`full` (about 10 s, 11 lines) adds two checks that are left out by default because they say little of the firmware:

- one second of the machine lasts one second: it judges the simulator alone;
- the ring is erased in the time measured on the board: that time comes from the costs guessed above, and `test/test_settings_ring.cpp`
  already bounds the pixels and windows of a pass.

Run `full` after a change of the simulator itself: its clock (`board`, the loop of `simulator.cpp`), its costs (`pass_cost.cpp`).

## The animated picture

    sh machine/tools/display/simulator.sh --record

Makes `docs/images/extraction.gif` again (`record_extraction.py`, Python with Pillow, about 10 s), the animation at the top of the two README
pages: to run after a change of the display, as `render_screens.sh` for the still pictures. One coffee on the settings of a blank data flash
(Adaptive, 60 g: the grey area is the setpoint of its pressure), weighed by the scale, played about 4 times faster than real; the same coffee at each run (the file may differ by a few ms of a picture). As the trials, it says nothing of a
real coffee: the water and the puck are the simple model of `plant.cpp`.

## The trials

    sh machine/tools/display/simulator.sh --trials             all of them, about a minute
    sh machine/tools/display/simulator.sh --trials err tank    those with one of these words in their name

Not at the same time as `--check` (so not during `tools/check.sh` either): the two build in the same folder, and one of them fails.

The checklist of the trials on the machine (2026-12-24), for what can be tried without it: `trials_simulator.py` pushes, turns and switches as
the user does, and judges what the firmware shows (the pixels, also in the middle of a drawing), drives (the pins at each pass), prints
and writes in its journal. The clock is the one of the board, as fast as the PC can: 30 minutes of standby take some seconds. One line per trial, `ok` or
`FAIL` with what was seen instead.

The trial of the quick turn failed now and then until 2026-12-24 (7682f2d): it judged pictures taken in the middle of a drawing, and started at
another moment each time. Since then: no failure in 350 runs from random moments of the clock, nor in 48 runs of all the trials, on a PC with
all its threads busy (2026-12-26). A failure is to be looked at, not run again.

What a trial that is `ok` does NOT say: that the hardware does its part. The dimmer, the level sensor, the fault of the probe, the hand on the
cup and the puck are simulated; the boiler is the very model that its regulator holds, so an overshoot here says nothing of the real one; and
whether a change of the screen pleases the eye is seen on the machine.

## The files

| | |
|---|---|
| `simulator.cpp` | the loop, what the page asks, the state it is given |
| `board` | the clock |
| `gestures` | the levels of the pins |
| `pass_cost` | the time of the drawings |
| `plant` | the water, the boiler, the scale |
| `replay`, `journal_text`, `journal_files` | a recorded coffee, its text, where the text comes from |
| `web_server`, `page.html` | the page |
| `pc` | what Windows and Linux do differently |
| `trace` | what changed in each pass, for a script |
| `trials_simulator.py` | the trials |
| `record_extraction.py` | the animated picture of an extraction |
| `simulator_client.py` | the simulator driven by a script, step by step |
