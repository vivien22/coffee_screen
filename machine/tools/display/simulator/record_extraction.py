# The animated picture of one extraction on the home page of the repository: the real firmware on the simulator, a coffee on the settings of a
# blank data flash, weighed by the scale, its screen taken at a steady pace and played 4 times faster. The profile is Adaptive (60 g), whose ramp
# and hold at 9 bar show the setpoint of the pressure, the grey area under the curve.
#
#   sh tools/display/simulator.sh --record
#
# The machine is paused between two pictures and its clock is its own (simulator_client.py): two runs give the same coffee (the file too,
# most of the time: now and then a few pictures are taken some ms apart).
#
# usage: record_extraction.py <simulator.exe> <page.html> <extraction.gif>
import os
import sys
from collections import Counter

from PIL import Image

from simulator_client import SIZE, Simulator, colors_of

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
from to_png import SCALE, round_picture   # the same round look as the other pictures

SPEED = 4
FRAME_MS = 70          # of the picture (a multiple of 10, what a GIF can say)
REST_MS = 1000         # of the picture, before the start
RESULT_MS = 2000       # of the picture, on the result at the end
AFTER_MS = 1500        # of the machine, once the last drops are counted: the result is drawn
START_AT_MS = 120000   # the clock of the board at its start: the same whatever the speed of the PC
RESTART_MS = 5000
PUCK = "1 0.01"        # the usual one, that opens a little as the water passes: the pressure falls once Adaptive holds the flow
SETTLE_MS = 25000      # then the filter of the probe
LONGEST_MS = 120000


def film(sim):
    sim.do("speed 0", "pause")
    sim.go(START_AT_MS - sim.state()["ms"])
    sim.do("blank", "boiler 98")
    sim.go(RESTART_MS)   # the machine has started again before the scale speaks: said during the restart, it may be lost
    sim.do("scale on", "puck " + PUCK, "turn 1")   # (the first detent only opens the profile screen)
    sim.go(1000)
    sim.do("turn -1")
    sim.go(1000)
    if "\nPROFILE 1 1 Adaptive" not in sim.ask("s"):
        raise SystemExit("FAIL Adaptive is not the profile in use")
    at = sim.go(SETTLE_MS)["clock"]
    frames, durations = [sim.raw_frame()], [REST_MS]
    sim.do("start short")
    end, started = at + LONGEST_MS, False
    while at < end:
        at += FRAME_MS * SPEED
        now = sim.go(max(1, at - sim.go(0)["clock"]))   # (a pass may end a little later than asked: no drift)
        frames.append(sim.raw_frame())
        durations.append(FRAME_MS)
        running = now["active"] or now["settling"]
        if started and not running:
            end = min(end, at + AFTER_MS)
        started = started or running
    if not started or running:
        raise SystemExit("FAIL the coffee did not start, or did not end")
    durations[-1] = RESULT_MS
    return frames, durations


def picture(data):
    image = Image.new("RGB", (SIZE, SIZE))
    image.putdata(colors_of(data))
    return round_picture(image.resize((SIZE * SCALE, SIZE * SCALE), Image.NEAREST))


# The palette: the most used colors exactly, then each other one that is farther than `apart` from all those taken. `apart` grows until
# they fit: the flat colors stay exact, and a rare step of a soft edge takes its close neighbour (no dithering)
def palette_of(counts, size):
    def distance(a, b):
        return max(abs(a[0] - b[0]), abs(a[1] - b[1]), abs(a[2] - b[2]))

    apart = 0
    while True:
        taken = []
        for color in sorted(counts, key=lambda color: (-counts[color], color)):
            if all(distance(color, other) > apart for other in taken):
                taken.append(color)
                if len(taken) > size:
                    break
        if len(taken) <= size:
            nearest = {color: min(range(len(taken)), key=lambda i: distance(color, taken[i])) for color in counts}
            return taken, nearest, apart
        apart += 1


# One palette for all the pictures, from their own colors, and the index 0 for the outside of the glass
def save(pictures, durations, path):
    counts = Counter()
    for p in pictures:
        counts.update({color[:3]: n for n, color in p.getcolors(p.width * p.height) if color[3]})
    colors, nearest, apart = palette_of(counts, 255)
    outside = (255, 0, 255)   # any color that no picture has
    palette = bytes(outside) + bytes(v for color in colors for v in color)
    indexed = []
    for p in pictures:
        q = Image.new("P", p.size)
        q.putdata([nearest[rgba[:3]] + 1 if rgba[3] else 0 for rgba in zip(*[iter(p.tobytes())] * 4)])
        q.putpalette(palette)
        indexed.append(q)
    # "optimize": only what changed is stored; "disposal 1": the rest stays on the screen
    indexed[0].save(path, save_all=True, append_images=indexed[1:], duration=durations, loop=0, transparency=0,
                    disposal=1, optimize=True, palette=palette)
    print("%s: %d colors (%d kept, at most %d apart), %.1f s, %d KB"
          % (path, len(counts), len(colors), apart, sum(durations) / 1000, os.path.getsize(path) // 1024))


def main():
    program, page, path = sys.argv[1:4]
    sim = Simulator(program, page)
    try:
        frames, durations = film(sim)
    finally:
        sim.stop()
    save([picture(data) for data in frames], durations, path)


main()
