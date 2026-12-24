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

It builds (a few seconds), starts and opens the page; Ctrl+C in the terminal stops it.
