# Checks that the simulator shows the real thing, by its own page interface: the same states as pictures of docs/images (made by
# render_screens from the same drawing code) reached with the gestures, and two coffees of a real journal replayed. With "full", also the
# drawing time of the ring and one second of the machine that lasts one second: they judge the simulator more than the firmware.
#
#   sh tools/display/simulator.sh --check [full]
#
# The machine is paused between two orders and its clock goes as fast as the PC can (simulator_client.py): the limits are in the time of the
# machine, and the result does not depend on the speed of the PC. One exception: the real time of "full" lets the machine run by itself.
#
# usage: check_simulator.py <simulator.exe> <page.html> <docs/images> <journal> [full]
import os
import re
import sys
import time

from PIL import Image

import simulator_client
from simulator_client import SIZE, Simulator, colors_of, report

PICTURE_SCALE, PICTURE_BORDER = 2, 6   # as to_png.py draws them
STEP_MS = 100          # of the machine, between two looks at the screen
REPLAY_STEP_MS = 1000
FIRST_ORDER_MS = 60000           # the clock at the first gesture: past the waits counted from 0 (as trials_simulator.py)
REPLAY_AT_MS = (120000, 360000)  # and at the start of each replay: the same whatever came before
REPLAY_SECONDS = 200   # of the machine, the most a replay may take


# The pixels of a picture of the documentation, and which ones the round glass shows whole (the edge of the picture is smoothed)
def picture(folder, name):
    image = Image.open(os.path.join(folder, name + ".png")).convert("RGB")
    return [image.getpixel((PICTURE_BORDER + PICTURE_SCALE * x, PICTURE_BORDER + PICTURE_SCALE * y)) for y in range(SIZE) for x in range(SIZE)]


INSIDE = [i for i in range(SIZE * SIZE) if (i % SIZE + 0.5 - SIZE / 2) ** 2 + (i // SIZE + 0.5 - SIZE / 2) ** 2 < (SIZE / 2 - 1.5) ** 2]


# Paused at that time of the machine. From "speed 0" or a replay it runs by itself until the next order, for a time that is the one of the PC:
# nothing is done to it meanwhile, so it is the same machine at a given time of its clock
def pause_at(simulator, ms):
    simulator.go(max(1, ms - simulator.state()["ms"]))


# The screen becomes that picture, to the pixel, within a few seconds of the machine (the heater dot blinks, a fade ends).
# starting: during the start of the machine, where only step() can stop: go() stops at the end of a pass, and there is none before the first screen
def expect_picture(simulator, folder, name, seconds=8, starting=False):
    wanted = picture(folder, name)
    differ = {}   # by frame: most are the same as the one before, and comparing one takes longer than a step of the machine
    for step in range(seconds * 1000 // STEP_MS + 1):
        if step:
            (simulator.step if starting else simulator.go)(STEP_MS)
        frame = simulator.raw_frame()
        if frame not in differ:
            colors = colors_of(frame)
            differ[frame] = sum(colors[i] != wanted[i] for i in INSIDE)
        if differ[frame] == 0:
            report(True, "%s: the %d pixels of the picture" % (name, len(INSIDE)))
            return
    report(False, "%s: %d pixels differ at best" % (name, min(differ.values())))


# The one check in real time: the machine runs by itself, at the speed of its own clock
def check_time(simulator):
    simulator.do("speed 1")   # (which lets it run)
    before, start = simulator.state(), time.time()
    time.sleep(5)
    after, seconds = simulator.state(), time.time() - start
    rate = (after["ms"] - before["ms"]) / 1000 / seconds
    report(abs(rate - 1) < 0.01, "real time: %.4f s of the machine per second, %.0f passes per second"
           % (rate, (after["passes"] - before["passes"]) / seconds))


# The ring of the hold, erased when the encoder is let go: the drawing whose time was measured on the board (about 30 ms)
def check_cost(simulator):
    simulator.do("encoder down")
    simulator.go(600)
    simulator.do("encoder up")
    simulator.go(500)
    rings = [length for _, length, _, windows, _ in simulator.state()["long"] if windows == 462]
    report(bool(rings) and 28 < rings[0] < 34, "the ring erased in %s ms (guess, about 30 measured)" % (rings[:1] or "?"))


# A recorded coffee: the firmware, given the same water, ends it as it did that day. The lines are those of the journal.
def check_replay(simulator, place, at):
    pause_at(simulator, at)
    simulator.do("replay %d" % place)   # (which lets it run)
    while True:
        simulator.go(REPLAY_STEP_MS)
        state = simulator.state()
        if "replayed:" in state["replay"] or state["ms"] > at + REPLAY_SECONDS * 1000:
            break
    text = simulator.state()["replay"]
    lines = re.findall(r"#(\d+) (\w+) .*?\| (\d+) s \|.*? cup ([\d.]+)", text)
    apart = re.search(r"pressure: ([\d.]+) bar", text)
    if len(lines) != 2 or not apart:
        report(False, "replay %d: no result in %d s" % (place, REPLAY_SECONDS))
        return
    (number, reason, seconds, cup), (_, reason_now, seconds_now, cup_now) = lines
    good = reason == reason_now and abs(int(seconds) - int(seconds_now)) <= 2 and abs(float(cup) - float(cup_now)) <= 3 and float(apart[1]) < 0.1
    report(good, "replay of #%s: %s s and %s g, that day %s s and %s g; pressure %s bar apart" % (number, seconds_now, cup_now, seconds, cup, apart[1]))


def main():
    program, page, folder, journal = sys.argv[1:5]
    full = sys.argv[5:] == ["full"]
    simulator = Simulator(program, page, journal)
    try:
        # The welcome picture is only there while the machine starts: it starts again, step by step (the first start may be over, or not begun)
        simulator.do("speed 0", "pause", "restart")   # (in this order: "speed" lets it run, and the start waits for the first step)
        expect_picture(simulator, folder, "welcome", starting=True)
        pause_at(simulator, FIRST_ORDER_MS)

        # The settings of render_screens.cpp, by the console
        simulator.do("console s temp 93", "console s volume 40", "console s preml 10", "console s prewait 5", "console s flush 5",
                     "console s warm 60", "probe 97.4")
        expect_picture(simulator, folder, "auto-ready", 25)   # (the filter of the probe has to settle)

        # One turn opens the profile screen, then the wheel comes back to where it was
        simulator.do("turn 1")
        expect_picture(simulator, folder, "profile-ascaso", 2)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "profile-const-flow", 2)
        simulator.do("turn -1")
        simulator.go(STEP_MS)   # (a hand does not push while it turns)
        simulator.do("encoder short")
        expect_picture(simulator, folder, "auto-ready")

        # The settings mode: the hold, the navigation, the edit
        simulator.do("encoder long")
        simulator.go(1500)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "set-preinfusion", 4)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "set-warm", 4)

        if full:
            simulator.do("encoder short")
            simulator.go(1000)
            check_cost(simulator)
            check_time(simulator)
            simulator.do("speed 0", "pause")

        for place, at in zip((0, 3), REPLAY_AT_MS):
            check_replay(simulator, place, at)
    finally:
        simulator.stop()
    sys.exit(simulator_client.failures != 0)


main()
