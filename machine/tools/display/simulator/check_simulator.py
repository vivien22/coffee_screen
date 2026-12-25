# Checks that the simulator shows the real thing, by its own page interface: the same states as pictures of docs/images (made by
# render_screens from the same drawing code) reached with the gestures, and two coffees of a real journal replayed. With "full", also the
# drawing time of the ring and one second of the machine that lasts one second: they judge the simulator more than the firmware.
#
#   sh tools/display/simulator.sh --check [full]
#
# They run in real time, so each replay has a simulator of its own, in a process of its own, at the same time as the pictures. The time of
# the machine is measured after the pictures: just after the launch, with every simulator starting, it is off. The ports: TRIALS_PORT
# (8249) for the pictures, that port + 200 and + 201 for the two replays (8449 and 8450; 8439 and 8440 from tools/check.sh).
#
# usage: check_simulator.py <simulator.exe> <page.html> <docs/images> <journal> [full | --replay <place>]   (--replay: that check alone)
import os
import re
import subprocess
import sys
import time

from PIL import Image

import simulator_client
from simulator_client import SIZE, Simulator, report

PICTURE_SCALE, PICTURE_BORDER = 2, 6   # as to_png.py draws them
REPLAYS = (0, 3)   # the places in the journal of the coffees that are replayed
REPLAY_PORTS = 200   # from the port of the pictures: clear of the one of the simulator being used (8240), which is next to 8239


# The pixels of a picture of the documentation, and which ones the round glass shows whole (the edge of the picture is smoothed)
def picture(folder, name):
    image = Image.open(os.path.join(folder, name + ".png")).convert("RGB")
    return [image.getpixel((PICTURE_BORDER + PICTURE_SCALE * x, PICTURE_BORDER + PICTURE_SCALE * y)) for y in range(SIZE) for x in range(SIZE)]


INSIDE = [i for i in range(SIZE * SIZE) if (i % SIZE + 0.5 - SIZE / 2) ** 2 + (i // SIZE + 0.5 - SIZE / 2) ** 2 < (SIZE / 2 - 1.5) ** 2]


# The screen becomes that picture, to the pixel, within a few seconds (the heater dot blinks, a fade ends)
def expect_picture(simulator, folder, name, seconds=8):
    wanted = picture(folder, name)
    fewest = len(INSIDE)
    end = time.time() + seconds
    while time.time() < end:
        colors, _ = simulator.frame()
        fewest = min(fewest, sum(colors[i] != wanted[i] for i in INSIDE))
        if fewest == 0:
            report(True, "%s: the %d pixels of the picture" % (name, len(INSIDE)))
            return
    report(False, "%s: %d pixels differ at best" % (name, fewest))


def check_time(simulator):
    before, start = simulator.state(), time.time()
    time.sleep(5)
    after, seconds = simulator.state(), time.time() - start
    rate = (after["ms"] - before["ms"]) / 1000 / seconds
    report(abs(rate - 1) < 0.01, "real time: %.4f s of the machine per second, %.0f passes per second"
           % (rate, (after["passes"] - before["passes"]) / seconds))


# The ring of the hold, erased when the encoder is let go: the drawing whose time was measured on the board (about 30 ms)
def check_cost(simulator):
    simulator.do("encoder down")
    time.sleep(0.6)
    simulator.do("encoder up")
    time.sleep(0.5)
    rings = [length for _, length, _, windows, _ in simulator.state()["long"] if windows == 462]
    report(bool(rings) and 28 < rings[0] < 34, "the ring erased in %s ms (guess, about 30 measured)" % (rings[:1] or "?"))


# A recorded coffee: the firmware, given the same water, ends it as it did that day. The lines are those of the journal.
def check_replay(simulator, place):
    simulator.do("speed 10", "replay %d" % place)
    end = time.time() + 20
    while time.time() < end and "replayed:" not in simulator.state()["replay"]:
        time.sleep(0.1)
    text = simulator.state()["replay"]
    lines = re.findall(r"#(\d+) (\w+) .*?\| (\d+) s \|.*? cup ([\d.]+)", text)
    apart = re.search(r"pressure: ([\d.]+) bar", text)
    if len(lines) != 2 or not apart:
        report(False, "replay %d: no result in 20 s" % place)
        return
    (number, reason, seconds, cup), (_, reason_now, seconds_now, cup_now) = lines
    good = reason == reason_now and abs(int(seconds) - int(seconds_now)) <= 2 and abs(float(cup) - float(cup_now)) <= 3 and float(apart[1]) < 0.1
    report(good, "replay of #%s: %s s and %s g, that day %s s and %s g; pressure %s bar apart" % (number, seconds_now, cup_now, seconds, cup, apart[1]))


# The pictures (and with "full" the drawing time and the real time): one simulator, the gestures one after the other
def check_screens(program, page, folder, journal, full):
    simulator = Simulator(program, page, journal)
    try:
        expect_picture(simulator, folder, "welcome")

        # The settings of render_screens.cpp, by the console
        simulator.do("console s temp 93", "console s volume 40", "console s preml 10", "console s prewait 5", "console s flush 5",
                     "console s warm 60", "probe 97.4")
        expect_picture(simulator, folder, "auto-ready", 25)   # (the filter of the probe has to settle)

        # One turn opens the profile screen, then the wheel comes back to where it was
        simulator.do("turn 1")
        expect_picture(simulator, folder, "profile-ascaso", 2)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "profile-const-flow", 2)
        simulator.do("turn -1", "encoder short")
        expect_picture(simulator, folder, "auto-ready")

        # The settings mode: the hold, the navigation, the edit
        simulator.do("encoder long")
        time.sleep(1.5)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "set-preinfusion", 4)
        simulator.do("turn 1")
        expect_picture(simulator, folder, "set-warm", 4)

        if full:
            simulator.do("encoder short")
            time.sleep(1)
            check_cost(simulator)
            check_time(simulator)
    finally:
        simulator.stop()


# This script again, for one replay: what it says is kept, to be shown in its turn
def start_replay(place, port):
    return subprocess.Popen([sys.executable, __file__] + sys.argv[1:5] + ["--replay", str(place)], env=dict(os.environ, TRIALS_PORT=str(port)),
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)


def end_replay(place, run):
    said = run.communicate()[0]
    print(said, end="", flush=True)
    if run.returncode != 0:
        simulator_client.failures += 1
        if "FAIL " not in said:   # (it did not get as far as its check)
            print("FAIL replay %d: its run ended with status %d" % (place, run.returncode), flush=True)


def main():
    program, page, folder, journal = sys.argv[1:5]
    if sys.argv[5:6] == ["--replay"]:
        simulator = Simulator(program, page, journal)
        try:
            check_replay(simulator, int(sys.argv[6]))
        finally:
            simulator.stop()
    else:
        runs = []
        try:
            for i, place in enumerate(REPLAYS):
                runs.append((place, start_replay(place, simulator_client.PORT + REPLAY_PORTS + i)))
            check_screens(program, page, folder, journal, sys.argv[5:] == ["full"])
        finally:
            # waited for, also after a failure: each one stops its own simulator (killed, it would leave it running)
            for place, run in runs:
                end_replay(place, run)
    sys.exit(simulator_client.failures != 0)


main()
