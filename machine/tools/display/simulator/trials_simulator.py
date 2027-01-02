# The trials of the machine that can be made without it: the real firmware on the simulator, pushed, turned and switched as by the user, and
# judged on what it shows (the pixels), drives (the pins), prints and writes in its journal.
#
#   sh tools/display/simulator.sh --trials             all of them
#   sh tools/display/simulator.sh --trials err tank    only those whose name has one of these words
#
# usage: trials_simulator.py <simulator.exe> <page.html> <docs/images> [<word>...]
#
# The machine is paused between two orders and its clock is its own (simulator_client.py): the result does not depend on the speed of the PC,
# and 30 minutes of standby take some seconds. Each trial starts on a board with a blank data flash. One line each, with what it covers of the
# checklist of 2026-12-24 ("2.3": the third of its section 2, "old": the older ones, at its end; "new": what came after it); README.md says what a trial here does not prove.
import math
import os
import re
import sys

from PIL import Image

import simulator_client
from simulator_client import SIZE, Simulator, raw_pixels, report

# common/model/ExtractionState.h
IDLE, PRE, WAIT, RUN, WARMING, FLUSHING, MANUAL, FINISHED, ERROR, NO_WATER = range(10)

ADAPTIVE, BLOOM, FLAT = 1, 5, 6   # the slots of the profiles (docs/profiles)
CHOSEN = 40.0                           # ml or g, the volume of a blank data flash


class Failed(Exception):
    pass


def check(good, what):
    if not good:
        raise Failed(what)


# ---------- The board ----------

def fresh(sim, *lines):
    # Paused before anything else: "speed 0" lets the machine run freely, for a time that is the one of the PC, and the gestures of the trial then
    # came at another moment after its start each time it was run
    sim.do("speed 0", "pause")
    # To the end of a pass, the board restarts from there; and not in the first minute of its clock, where the waits counted from 0 are not over
    sim.go(max(1, 60000 - sim.state()["ms"]))
    sim.do("hand 0", "puck 1", "water on", "scale off", "steam off", "tank -1", "transducer on", "boiler 98", "blank")
    sim.go(5000)
    for line in lines:
        answer = sim.ask(line)
        check("OK" in answer, "%s: %s" % (line, answer))
    sim.go(3000)
    sim.trace()


def running(now):
    return now["active"] or now["settling"]


# The start button, then to the end of the coffee, its last drops counted, its line and its curve written
def coffee(sim, seconds=130):
    sim.do("start short")
    check(sim.go_until(running, 2), "the coffee does not start")
    check(sim.go_until(lambda now: not running(now), seconds, 100), "the coffee does not end")
    return sim.go(3000)


def reach(sim, state, seconds):
    now = sim.go_until(lambda now: now["state"] == state, seconds, 20)
    check(now, "the state %d is not reached in %d s" % (state, seconds))
    return now


# The lines of the journal, the last coffee first, and its curves by number: the lists by name ("in", "pressure"...)
def journal(sim):
    text = sim.ask("j", 4000)
    lines = re.findall(r"^#\d+ .*", text, re.M)
    curves = {}
    for number, rest in re.findall(r"^CURVE #(\d+) \d+ ms \d+ \| (.*)", text, re.M):
        curves[int(number)] = {part.split(" ", 1)[0]: part.split(" ", 1)[1].split(",") for part in rest.split(" | ") if " " in part}
    return lines, curves


def seconds_of(line):
    return int(re.search(r"\| (\d+) s \|", line)[1])


# The states one after the other
def states(trace):
    out = []
    for line in trace:
        if not out or out[-1] != line["state"]:
            out.append(line["state"])
    return out


# ---------- The screen ----------

TEMPERATURE_ROW, VOLUME_ROW, DURATION_ROW = (40, 97), (104, 153), (154, 200)   # y, display/Layout.h
ROWS = (TEMPERATURE_ROW, VOLUME_ROW, DURATION_ROW)
DURATION_TEXT_X = 94                                                           # (the clock is wider than the two other icons)
TEXT_X, TEXT_END_X = 84, 225                                                   # right of the icons and of the heater dot
CONTENT_RADIUS = 106                                                           # the ring is outside: its own fades are not those of a row
INK = 63                                                                       # the brightest a text is


def brightness(pixel):
    return max((pixel >> 11) * 2, (pixel >> 5) & 63, (pixel & 31) * 2)


class Row:
    def __init__(self, pixels, row):
        background = pixels[100 * SIZE + SIZE // 2]   # between two rows
        text_x = DURATION_TEXT_X if row == DURATION_ROW else TEXT_X
        lit = [(x, y, brightness(pixels[y * SIZE + x])) for y in range(*row) for x in range(text_x, TEXT_END_X)
               if pixels[y * SIZE + x] != background and (x - SIZE / 2) ** 2 + (y - SIZE / 2) ** 2 < CONTENT_RADIUS ** 2]
        self.top = max([b for _, _, b in lit], default=0)
        self.light = sum(b for _, _, b in lit)
        self.unit = self.unit_of(lit)

    # "g" goes under the line of the digits, "ml" ends with a letter that is tall and thin; "" for an empty row, "?" for anything else
    @staticmethod
    def unit_of(lit):
        if not lit:
            return ""
        columns = {}
        for x, y, _ in lit:
            columns.setdefault(x, []).append(y)
        left = right = max(columns)
        while left - 1 in columns:
            left -= 1
        ys = [y for x in range(left, right + 1) for y in columns[x]]
        if max(ys) >= 150:
            return "g"
        return "ml" if right - left < 8 and max(ys) - min(ys) > 18 else "?"


# The ring of the settings mode: the parts at full brightness, by the pixels in the middle of some slices of each
PARTS = 7                 # of the profile of a blank data flash
SLICES = 240              # ARC_SEGMENTS
RING_RADIUS = 116         # the middle of its width (display/Layout.h)
ICON_COLOR = 0xFD68       # COLOR_ICON
RING_LIT = 58             # of 62, the color of the icons: the first step of a fade is at 48


def slice_pixel(slice_):
    angle = (slice_ + 0.5) * 2 * math.pi / SLICES
    return int(120 - RING_RADIUS * math.cos(angle)) * SIZE + int(120 + RING_RADIUS * math.sin(angle))


PART_PIXELS = [[slice_pixel((2 * part + 1) * SLICES // PARTS // 2 + away) for away in (-10, 0, 10)] for part in range(PARTS)]


def lit_parts(pixels):
    return [part for part in range(PARTS) if any(brightness(pixels[at]) >= RING_LIT for at in PART_PIXELS[part])]


# The rows at each change of the picture, at the end of each drawing and also in the middle of one: [(ms, [the three rows])]
FILM_MS = 2


# `held`: a list that receives those that stay on the glass, without the ones of a drawing that is not over: there the new look already covers a
# part of the old one, and the brightest pixel left of the old one can be any gray of its edges. A look is judged on these.
# `rings`: a list that receives [(ms, the parts of the ring at full brightness)] for each of them.
def film(sim, ms, held=None, rings=None):
    seen, last, last_held = [], None, None
    at = sim.go(0)["clock"]
    end = at + ms
    while at < end:
        now = sim.step(min(FILM_MS, end - at))
        at = now["clock"]
        data = sim.raw_frame()
        if data != last:
            last = data
            pixels = raw_pixels(data)
            seen.append((at, [Row(pixels, row) for row in ROWS]))
            if rings is not None:
                rings.append((at, lit_parts(pixels)))
        if held is not None and not now["halfDrawn"] and data != last_held:
            last_held = data
            held.append(seen[-1])
    return seen


def rows(sim):
    pixels = raw_pixels(sim.raw_frame())
    return [Row(pixels, row) for row in ROWS]


# The brightness that a look may gain at once without being a flash: a fade starts at 40 % (FADE_IN_START_PERCENT) and has a frame every 30 ms
FADE_STEP = 32
FADE_IN_START = (20, 36)   # the brightness of its first picture (40 % of the 62 of a full row, and the next frame)


# No flash: a row only becomes much brighter at once when it takes the look of a row that is not set, which it has once its drawing is over.
# `resting`: the light of those, for each row; the temperature moves by a tenth, and its light with it.
DRAWN_MS = 40


def rests(row, lights):
    return any(abs(row.light - light) < 0.08 * light for light in lights)


def flashes(seen, before, resting):
    found = []
    for index in range(len(ROWS)):
        last = before[index]
        for at, now in seen:
            row = now[index]
            if row.top - last.top > FADE_STEP and not any(rests(later[index], resting[index]) for when, later in seen if at <= when <= at + DRAWN_MS):
                found.append("row %d at %d ms: %d to %d" % (index, at, last.top, row.top))
            last = row
    return found


def picture(folder, name):
    image = Image.open(os.path.join(folder, name + ".png")).convert("RGB")
    return [image.getpixel((6 + 2 * x, 6 + 2 * y)) for y in range(SIZE) for x in range(SIZE)]   # (as to_png.py draws them)


def same_zone(colors, wanted, x0, x1, y0, y1):
    return all(colors[y * SIZE + x] == wanted[y * SIZE + x] for y in range(y0, y1) for x in range(x0, x1))


# ---------- 1. Pump, heater and safeties ----------

def standby_after_steam(sim, images):
    welcome = picture(images, "welcome")

    # The usual one, the switch opened; then the worst: a standby shorter than the steam, that comes first, and the steam that times out in it
    for lines, by_hand in (((), True), (("s standby 1", "s steamtimeout 2"), False), (("s standby 1",), True)):
        fresh(sim, *lines)
        sim.do("steam on")
        check(sim.go(1000)["steaming"], "no steaming mode")
        sim.go(100000)
        if by_hand:
            sim.do("steam off")
        check(sim.go_until(lambda now: now["cooldown"], 60), "no cooldown")
        while sim.go(500)["cooldown"]:
            colors, state = sim.frame()
            check(state["backlight"] == 0 or not same_zone(colors, welcome, 60, 180, 60, 180), "the welcome picture during the cooldown")
        sim.go(31 * 60000)
        trace = sim.trace()
        check(any(line["cooldown"] and line["pump"] for line in trace), "the cooldown did not pump")
        check(not any(line["pump"] and line["standby"] for line in trace), "the pump on in the standby")
        last = max(i for i, line in enumerate(trace) if line["cooldown"])
        end = trace[last + 1]["ms"]
        slept = [line["ms"] for line in trace if line["standby"] and line["ms"] > end]
        after = 60 if lines else 1800
        check(slept and abs((slept[0] - end) / 1000 - after) < 5, "the standby comes %s after the cooldown" % (slept and (slept[0] - end) / 1000))
    return "3 cooldowns, no welcome picture and no standby in them; the standby its whole time after"


def standby(sim, images):
    welcome = picture(images, "welcome")
    for gesture in ("start short", "select short", "encoder short", "turn 1", "steam on"):
        fresh(sim)
        sim.do("encoder short")   # the last action
        began = sim.go(500)["ms"]
        check(sim.go_until(lambda now: now["standby"], 1900, 500), "no standby")
        slept = [line["ms"] for line in sim.trace() if line["standby"]][0]
        check(abs((slept - began) / 1000 - 1800) < 2, "the standby after %.0f s" % ((slept - began) / 1000))
        sim.go(2000)
        colors, _ = sim.frame()
        check(same_zone(colors, welcome, 60, 180, 60, 180), "no welcome picture")
        sim.go(60000)
        check(not any(line["heater"] for line in sim.trace()), "the heater on in the standby")
        sim.do(gesture)
        now = sim.go(2000)
        check(not now["standby"], "%s does not wake" % gesture)
        check(gesture == "steam on" or not any(line["pump"] or line["active"] or line["steaming"] for line in sim.trace()), "%s does more than wake" % gesture)
    return "after 1800 s, picture shown, heater off; start, select, push and turn only wake (the steam switch also enters its mode)"


# In the settings mode on CAL, its weight changed by that many grams
def enter_cal(sim, grams):
    sim.do("encoder long")
    sim.go(1500)
    sim.do("turn 1")
    sim.go(1000)
    sim.do("select short")
    sim.go(600)
    sim.do("turn %d" % grams)
    sim.go(500)


def cal_during_calibration(sim, images):
    fresh(sim)
    check(coffee(sim)["calOffered"], "CAL is not offered")
    before = sim.settings()
    enter_cal(sim, 6)
    sim.do("console c filter")
    now = sim.go(800)
    check(now["calibrating"] and now["pump"], "c filter does not run")
    sim.trace()
    sim.do("encoder short")
    now = sim.go(1000)
    check(now["calibrating"] and now["pump"], "the push of the encoder stops the calibration")
    trace = sim.trace()
    check(all(line["pump"] for line in trace), "the pump stops")
    sim.go(20000)
    after = sim.settings()
    check((after["loss"], after["barloss"]) == (before["loss"], before["barloss"]), "the loss changes: %s, %s" % (before, after))
    check(" cal " not in journal(sim)[0][0], "a cal in the journal")
    return "c filter goes on, loss %.1f and barloss %.1f as before, no cal" % (after["loss"], after["barloss"])


def cal(sim, images):
    out = []
    for name, leave in (("push of select", "select short"), ("push of the encoder", "encoder short"), ("start", "start short")):
        fresh(sim)
        done = coffee(sim)
        before = sim.settings()
        enter_cal(sim, 5)
        sim.do(leave)
        sim.go(3000)
        if leave == "start short":
            sim.do(leave)
            sim.go(8000)
        after = sim.settings()
        line = [line for line in journal(sim)[0] if line.startswith("#0 ")][0]
        weight = int(re.search(r" cal (\d+)", line)[1]) if " cal " in line else 0
        check(weight == round(done["volume"]) + 5, "%s: journal %s" % (name, line))
        moved = after["barloss"] - before["barloss"]
        wanted = -0.75 * (weight - done["volume"])
        check(abs(moved - wanted) < 0.5, "%s: barloss moves by %.2f and not %.2f" % (name, moved, wanted))
        out.append("%.1f" % moved)
    return "validated by select, the encoder and start: cal in the journal, the loss counted from 1 bar moves by %s ml" % ", ".join(out)


# The highest and the lowest temperature of the next 3 minutes and a half
def after_water(sim):
    celsius = [sim.go(1000)["celsius"] for _ in range(210)]
    return max(celsius), min(celsius)


def cold_water(sim, images):
    fresh(sim)
    sim.do("scale on")
    sim.go(3000)
    sim.trace()
    sim.do("console c flow 90 open")
    now = sim.go(5000)
    check(now["calibrating"] and now["valve"] and now["level"] == 90, "c flow 90 open does not run")
    peak, lowest = after_water(sim)
    now = sim.go(100)
    check(not now["calibrating"] and not now["pump"], "the step does not end")
    check(any(line["heater"] and line["pump"] for line in sim.trace()), "the heater does not see the water")

    # Judged against a warm up, whose water the regulator has always known: every cold water is followed by some overshoot
    fresh(sim, "s warm 100")
    sim.do("select long")
    usual, _ = after_water(sim)
    check(peak - usual < 1, "%.1f C, a warm up of 100 ml %.1f C" % (peak, usual))
    return "down to %.1f C, then %.1f C at most for 93; a warm up of 100 ml gives %.1f (the model of the boiler is the one its regulator holds: no proof for the real one)" % (
        lowest, peak, usual)


def dimmer(sim, images):
    fresh(sim)
    sim.do("dimmer early", "restart")
    sim.go(1000)
    first = sim.ask("d")
    sim.go(20000)
    answer = sim.ask("d")
    check("ready 1 | 50 Hz" in answer and " resets 1 " in answer, answer)
    coffee(sim)
    after = sim.ask("d")
    check(" resets 1 " in after and "lost 0" in after, after)
    return "started before the mains (%s): one reset, then 50 Hz; a coffee adds none (a simulated dimmer)" % re.search(r"\| ([^|]*?Hz)", first)[1].strip()


def pressure_zero(sim, images):
    fresh(sim)
    sim.do("console c zero", "console c zero")
    answer = sim.ask("b", 1000)
    zeros = re.findall(r"CAL ZERO ([\d.]+) %", answer)
    check(len(zeros) == 2 or "ERR" in answer, answer)
    check(max(map(float, zeros)) - min(map(float, zeros)) <= 0.02, answer)
    return "twice at once: %s %% (no electrical noise here)" % " and ".join(zeros)


# ---------- 2. Extraction and journal ----------

def stopped_in_the_wait(sim, images):
    for scale in (True, False):
        fresh(sim, "s prewait 15", "s preml 50", "s loss 20")   # enough in the cup by then for a CAL, were it an ordinary end
        if scale:
            sim.do("scale on")
        sim.go(3000)
        before = sim.settings()
        sim.do("start short")
        reach(sim, WAIT, 20)
        sim.do("hand 3")
        sim.go(3000)
        cup = sim.go(1)["volume"]
        check(cup > 10, "only %.1f in the cup" % cup)
        sim.do("start short")
        sim.go(10000)
        after = sim.settings()
        line = journal(sim)[0][0]
        check("USER  ended in WAIT" in line and " cal " not in line, line)
        check(not any(line["calOffered"] for line in sim.trace()), "CAL is offered")
        changed = [name for name in before if before[name] != after[name]]
        check(not changed, "changed: %s" % changed)
    return "with the scale and without: USER in WAIT, no cal, no CAL offered, no loss nor delay changed"


def empty_tank(sim, images):
    fresh(sim)
    sim.do("start short")
    reach(sim, RUN, 20)
    sim.go(15000)
    sim.do("water off")
    paused = sim.go_until(lambda now: now["noWater"], 10)
    check(paused and paused["active"] and not paused["pump"], "no pause")
    sim.go(280000)
    now = sim.go(1000)
    check(now["active"] and now["samples"] == paused["samples"], "the curve goes on in the pause: %d samples, then %d" % (paused["samples"], now["samples"]))
    ended = sim.go_until(lambda now: not now["active"], 30)
    check(ended and not ended["valve"], "the pause does not end after 5 min")
    sim.go(5000)
    lines, curves = journal(sim)
    samples = len(curves[0]["in"])
    check("NO_WATER" in lines[0], lines[0])
    check(abs(samples / 2 - seconds_of(lines[0])) <= 1, "%d samples for %d s" % (samples, seconds_of(lines[0])))
    flat = len(re.search(r"((?:,0)*)$", ",".join(curves[0]["in"]))[1]) // 2
    check(flat <= 13, "%d samples without water at the end" % flat)

    # The graph of the result goes to its right end, where the curve of the journal ends
    check(sim.go(100)["graph"], "no graph")
    return "ended by itself after 5 min: %d s, %d samples, the last %d without water (the 5 s that tell it)" % (seconds_of(lines[0]), samples, flat)


def steam_in_a_coffee(sim, images):
    for scale in (False, True):
        fresh(sim)
        if scale:
            sim.do("scale on")
            sim.go(3000)
        sim.do("start short")
        reach(sim, RUN, 20)
        sim.go(8000)
        sim.do("steam on")
        check(sim.go_until(lambda now: now["steaming"], 60), "the steaming mode does not start")
        trace = sim.trace()
        end = [line for line in trace if line["state"] == FINISHED][0]
        check(abs(end["volume"] - CHOSEN) < 5, "ended at %.1f" % end["volume"])
        check(not any(line["steaming"] and (line["active"] or line["settling"] or line["pump"]) for line in trace), "the mode over the coffee")
        check(sim.go(100000)["celsius"] > 120, "it does not heat")
        lines, curves = journal(sim)
        check(len(lines) == 1 and "TARGET  ended in RUN" in lines[0] and 0 in curves, "journal: %s" % lines)
    return "with the scale and without: the coffee goes to its target, its line and its curve are kept, then the mode starts and heats"


# The orange of the tag TIME in its place, over the seconds of the duration (Layout.h: DURATION_TAG_X, its baseline 168)
def time_tag(sim):
    pixels = raw_pixels(sim.raw_frame())
    return sum(pixels[y * SIZE + x] == ICON_COLOR for y in range(156, 168) for x in range(151, 192)) > 50   # (not the cream of a number)


# The end by the time of the last phase: the last drops are counted as on the target (the arc stays where it is, the scale of the coffee comes after), and
# nothing is learned
def adaptive_to_its_end(sim, images):
    def ring():
        pixels = raw_pixels(sim.raw_frame())
        return [brightness(pixels[slice_pixel(slice_)]) >= RING_LIT for slice_ in range(SLICES)]

    out = []
    for scale, settle_ms in ((False, 2000), (True, 5000)):
        fresh(sim, "s @%d volume 99" % ADAPTIVE)
        choose(sim, "Adaptive")
        sim.do("puck 3")   # a fine grind: the flow it holds does not reach 99 ml in the 80 s of its last phase
        if scale:
            sim.do("scale on")
            sim.go(3000)
        before = sim.settings(ADAPTIVE)
        sim.trace()
        sim.do("start short")
        stop = sim.go_until(lambda now: now["settling"], 130, 20)
        check(stop, "the drops are not counted")

        sim.go(300)
        arc = ring()
        check(arc[2] and not arc[SLICES - 3], "no open arc after the stop")   # it starts at 12 o'clock, and is not closed
        late = sim.go(settle_ms - 600)
        check(late["settling"] and ring() == arc, "the arc moves or goes while the drops are counted")
        check(time_tag(sim), "no TIME while the drops are counted")
        sim.do("start short")
        check(sim.go(1000)["state"] == FINISHED, "a push during the count starts something")
        check(not sim.go(1000)["settling"], "the count does not end")
        after_it = ring()
        quarter = SLICES // 4
        check(not any(after_it[:quarter]) and not any(after_it[-quarter:]) and any(after_it), "the ring has not the scale of the coffee alone")

        now = sim.go(3000)
        check(time_tag(sim), "no TIME with the result")
        check(not any(line["pump"] for line in sim.trace() if line["ms"] > stop["ms"]), "the pump runs again")
        after = sim.settings(ADAPTIVE)
        line = journal(sim)[0][0]
        check("TIMER" in line and "Adaptive" in line and " cal " not in line, line)
        cup = float(re.search(r"cup ([\d.]+)", line)[1])   # (without the scale it is In - Out - loss: Out still turns a little when the pump has stopped)
        check(cup == round(now["volume"], 1) and (cup >= stop["volume"] or not scale), "the journal has %.1f, the screen %.1f, %.1f at the stop" % (cup, now["volume"], stop["volume"]))
        check(not now["calOffered"], "CAL is offered")
        check(before == after, "learned: %s" % {name: after[name] for name in after if after[name] != before[name]})
        sim.go(30000)
        check(not time_tag(sim), "TIME stays after the result")
        sim.do("turn -1")
        sim.go(1500)
        check(sim.go(100)["past"] and time_tag(sim), "no TIME over the coffee recalled")
        out.append("%.1f then %.1f of 99 %s" % (stop["volume"], cup, "g" if scale else "ml"))
    return "ended by its time (TIMER), its drops counted with the arc still, TIME until the end of the result and over the recall: %s; nothing learned" % ", ".join(out)


# The last phase of "Adaptive": the flow through the puck at the end of the hold at 9 bar, held while the water opens the puck; a grind too
# coarse for 9 bar gets the default flow of the pump
def adaptive_holds_the_flow(sim, images):
    said = []
    for puck, by_puck in (("puck 2 0.05", True), ("puck 0.5", False)):
        fresh(sim, "s @%d volume 60" % ADAPTIVE)
        choose(sim, "Adaptive")
        sim.do(puck)
        sim.request("GET", "/console")
        coffee(sim)
        told = re.findall(r"^HELD FLOW ([\d.]+) ml/s (In - Out|In \(default\)) \| .*$", sim.request("GET", "/console").decode(), re.M)
        check(len(told) == 1 and (told[0][1] == "In - Out") == by_puck, "the console: %s" % told)
        held = float(told[0][0])

        # The curve (a sample = 0.5 s, tenths of ml and of bar) from 5 s after the end of the hold to the stop of the pump
        curve = {name: [float(v) for v in values] for name, values in journal(sim)[1][0].items() if name in ("in", "out", "pressure", "setpoint", "pump")}
        begin = max(i for i, bar in enumerate(curve["setpoint"]) if bar) + 11
        end = max(i for i, level in enumerate(curve["pump"]) if level) - 1
        check(end - begin >= 6, "the last phase is too short to be judged: %d samples" % (end - begin))
        flows = [(i - (o if by_puck else 0)) / 5 for i, o in zip(curve["in"], curve["out"])][begin:end]
        mean, first, last = sum(flows) / len(flows), curve["pressure"][begin] / 10, curve["pressure"][end] / 10
        check(abs(mean - held) < 0.25, "%s: %.2f ml/s held, %.2f in the curve" % (puck, held, mean))
        if by_puck:
            check(last < first - 1, "the pressure does not fall: %.1f to %.1f bar" % (first, last))
        said.append("%s %.2f ml/s asked, %.2f in the curve, %.1f to %.1f bar" % (told[0][1], held, mean, first, last))
    return "; ".join(said) + " (pucks of the model)"


# "Flat" at its 6 bar, then the encoder while it is held: three notches down. In the curve the setpoint has no jump and the pressure goes with
# it; the setting and the next coffee keep 6 bar
def flat_turned(sim, images):
    fresh(sim, "s @%d volume 60" % FLAT)
    choose(sim, "Flat")
    sim.do("puck 2")
    before = sim.settings(FLAT)
    sim.do("start short")
    reach(sim, RUN, 5)
    sim.go(16000)   # (the puck is full and the pressure held)
    sim.do("turn -3")
    check(sim.go_until(lambda now: not running(now), 130, 100), "the coffee does not end")
    sim.go(3000)
    curve = {name: [float(v) for v in values] for name, values in journal(sim)[1][0].items() if name in ("pressure", "setpoint")}
    asked, bar = curve["setpoint"], curve["pressure"]
    check(asked[30] == 60 and asked[42] == 45, "the setpoint: %s" % asked[:45])
    # a sample is 0.5 s: 1 bar at most from one to the next at 2 bar/s, half a bar for the rounding and the time of the samples
    check(all(abs(b - a) <= 15 for a, b in zip(asked[29:42], asked[30:43])), "the setpoint jumps: %s" % asked[29:43])
    check(abs(bar[30] - 60) < 5 and abs(bar[42] - 45) < 5, "the pressure: %s" % bar[:45])
    check(sim.settings(FLAT) == before, "a setting changed")
    coffee(sim)
    again = [float(v) for v in journal(sim)[1][1]["setpoint"]]
    check(again[30] == 60 and again[42] == 60, "the next coffee: %s" % again[:45])
    return "%.1f bar held, %.1f after three notches down, 6 again in the next coffee (a puck of the model)" % (bar[30] / 10, bar[42] / 10)


# With the encoder, as the user does, until the console says that this profile is the one in use
def choose(sim, name):
    for _ in range(12):   # as many as a menu may have (PROFILE_PLACES of ShotProfile.h)
        if re.search(r"^PROFILE \d+ 1 %s\s*$" % name, sim.ask("s"), re.M):
            sim.go(4000)
            return
        sim.do("turn 2")   # the first one only opens the profile screen
        sim.go(500)
        sim.do("encoder short")
        sim.go(1500)
    raise Failed("the profile %s is not found" % name)


def curves_kept(sim, images):
    fresh(sim)
    coffee(sim)
    coffee(sim)
    lines, old = journal(sim)
    sim.do("scale on")
    sim.go(3000)
    coffee(sim)
    new_lines, new = journal(sim)
    check(new_lines[1:] == lines and all(new[number] == old[number] for number in old), "an old one is not read as before")
    for line in new_lines:
        number = int(line[1:line.index(" ")])
        tail = len(new[number]["in"]) / 2 - seconds_of(line)
        check(0 <= tail <= 6, "#%d: %.1f s of curve after the stop" % (number, tail))
    sim.do("restart")
    sim.go(8000)
    check(journal(sim) == (new_lines, new), "not the same after a restart")
    return "3 coffees: the first two unchanged by the third and by a restart, each curve ends with the last drops"


# ---------- 3. The screen ----------

# What the rows look like when they are not the one that is set: with another one selected
def resting_looks(sim):
    sim.do("turn -1")   # the temperature
    sim.go(2000)
    temperature = rows(sim)
    sim.do("turn 1")    # the volume
    sim.go(2000)
    volume = rows(sim)
    return [{volume[0].light, temperature[0].light}, {temperature[1].light, volume[1].light}, {temperature[2].light}]


# The graph of the result (GRAPH_* in user/display/Layout.h): its pixels, and the column its line has reached (the only thing in it that is not grey)
GRAPH_LEFT, GRAPH_RIGHT, GRAPH_TOP, GRAPH_BOTTOM = 28, 212, 55, 91
GRAPH_RADIUS = 106   # (px from the middle: the graph is cut at 104, and the arc closes around the graph while the last drops are counted, over the corners of this box)


def graph(sim):
    colors, _ = sim.frame()
    middle = (SIZE - 1) / 2
    columns = [[colors[y * SIZE + x] if (x - middle) ** 2 + (y - middle) ** 2 < GRAPH_RADIUS ** 2 else (0, 0, 0)
                for y in range(GRAPH_TOP, GRAPH_BOTTOM)] for x in range(GRAPH_LEFT, GRAPH_RIGHT)]
    lit = [x for x, column in enumerate(columns) if any(red > blue + 60 for red, _, blue in column)]
    return columns, GRAPH_LEFT + lit[-1] if lit else None


# After the stop the line goes on with each sample, up to the edge; what it leaves behind does not change, nor when the coffee is recalled
def tail_of_the_graph(sim, images):
    said = []
    for scale, last_drops_ms in (("off", 2000), ("on", 5000)):
        fresh(sim)
        sim.do("scale " + scale)
        sim.go(3000)
        sim.do("start short")
        reach(sim, RUN, 30)
        stop = sim.go_until(lambda now: not now["active"], 130, 10)
        check(stop, "the coffee does not end")
        sim.go(50)
        shown, reached = graph(sim)
        check(reached, "no graph at the stop")
        steps = [(50, reached)]
        settling = True
        while settling:
            now = sim.go(10)
            settling = now["settling"]
            columns, x = graph(sim)
            if columns != shown:
                kept = reached - GRAPH_LEFT - 2   # (the round end of the line, which goes on)
                check(x > reached, "%d ms after the stop the line goes from x %d to %d" % (now["ms"] - stop["ms"], reached, x))
                check(columns[:kept] == shown[:kept], "%d ms after the stop what was drawn changes" % (now["ms"] - stop["ms"]))
                steps.append((now["ms"] - stop["ms"], x))
                shown, reached = columns, x
        # A sample every 500 ms, whose clock is not the one of the stop: when the first one comes before the first look above, it is in the
        # graph already, one step less is seen, and the next one comes more than 500 ms after the stop
        samples = last_drops_ms / 500
        seen = len(steps) - 1
        check(seen == samples or (seen == samples - 1 and steps[1][0] > 500), "steps (ms, x): %s" % steps)
        check(reached == GRAPH_RIGHT - 1, "the line ends at x %d" % reached)
        sim.go(35000)
        sim.do("turn -1")
        sim.go(1500)
        check(sim.go(100)["past"] and graph(sim)[0] == shown, "not the graph of the same coffee recalled")
        said.append("scale %s: %s" % (scale, ", ".join("%d ms x %d" % step for step in steps)))
    return "; ".join(said)


# The settings mode ends the whole result, also 1 s after the stop: the screen is the one of the mode entered from rest, and nothing comes back.
# The coffee goes on in the journal, CAL is offered, and a turn to the left recalls it
def settings_end_the_result(sim, images):
    def numbers():
        return [row.light for row in rows(sim)[1:]]

    fresh(sim)
    rest = numbers()
    sim.do("start short")
    reach(sim, RUN, 30)
    check(sim.go_until(lambda now: not now["active"], 130, 10), "the coffee does not end")
    check(sim.go(1000)["settling"], "the drops are counted already")
    check(graph(sim)[1] and numbers() != rest, "no result")
    sim.do("encoder long")
    now = sim.go(2500)
    check(numbers() == rest, "the numbers of the result are in the mode")
    check(rows(sim)[0].top >= INK - 2, "no temperature in the mode")
    check(now["calOffered"], "CAL is not offered")
    sim.do("encoder short")
    sim.go(2000)
    check(numbers() == rest, "the numbers of the result come back at the exit")
    lines, curves = journal(sim)
    check("TARGET" in lines[0] and 0 in curves, "the journal: %s" % lines)
    sim.do("select short")
    sim.go_until(running, 2)
    check(sim.go_until(lambda now: not running(now), 30), "the flush does not end")
    sim.go(2000)
    check(numbers() == rest, "the numbers of the result come back after a flush")
    sim.do("turn -1")
    sim.go(1500)
    check(sim.go(100)["past"], "the last coffee is not recalled")
    return "entered 1 s after the stop: the screen of the rest in the mode, after it and after a flush; the line, the curve and CAL are there; a left turn recalls the coffee"


def quick_turn(sim, images):
    pictures = 0
    for between in (20, 60, 100, 160):   # ms from a detent to the next: from a flick to a hand that reads
        for way in (1, -1):
            fresh(sim)
            sim.do("encoder long")
            sim.go(2500)
            resting = resting_looks(sim)
            before = rows(sim)
            seen, held, rings = [], [], []
            for _ in range(8):
                sim.do("turn %d" % way)
                seen += film(sim, between, held, rings)
            seen += film(sim, 1000, held, rings)
            found = flashes(seen, before, resting)
            check(not found, "%d ms between two detents: %s" % (between, found))

            # The row that is left goes at once: a row never becomes dimmer, but to the start of a fade in (and not down to nothing, as at the end
            # of a fade out)
            for index in range(len(ROWS)):
                last = before[index]
                for at, now in held:
                    row = now[index]
                    check(row.top >= last.top or FADE_IN_START[0] <= row.top <= FADE_IN_START[1],
                          "%d ms: row %d fades out at %d ms (%d to %d)" % (between, index, at, last.top, row.top))
                    last = row

            # A row in its fade in: the others are at rest already, small again, also in the middle of a drawing (asked by the user 2026-12-24)
            for at, now in seen:
                for index, row in enumerate(now):
                    if row.top < INK - 2:
                        late = [other for other in range(len(ROWS)) if other != index and not rests(now[other], resting[other])]
                        check(not late, "%d ms: row %d fades in at %d ms, before row %s is at rest" % (between, index, at, late))

            # The ring: never two parts at full brightness, also in the middle of a drawing (asked by the user 2026-12-24)
            for at, lit in rings:
                check(len(lit) <= 1, "%d ms: the parts %s of the ring are lit together at %d ms" % (between, lit, at))
            check(len(rings[-1][1]) == 1, "no part of the ring is lit at the end")
            check(max(row.top for row in seen[-1][1]) >= INK - 2, "the row reached does not come up")
            pictures += len(seen)
    return "8 detents, 20 to 160 ms apart, both ways: %d pictures, no flash, no fade out, the row left at rest before the one reached fades in, one part of the ring lit" % pictures


def quick_exit(sim, images):
    delays = []
    for steps in (1, -1):
        for wait in (50, 130, 250, 450):   # not drawn yet, its fade just begun, half way, nearly over
            fresh(sim)
            sim.do("encoder long")
            sim.go(2500)
            resting = resting_looks(sim)
            before = rows(sim)
            sim.do("turn %d" % steps)
            seen = film(sim, wait)
            sim.trace()
            pushed = sim.go(1)["ms"]
            sim.do("start short")
            seen += film(sim, 800)
            started = [line["ms"] for line in sim.trace() if line["pump"]]
            check(started, "no start")
            delays.append(started[0] - pushed)
            check(delays[-1] <= 150, "the pump starts %d ms after the push" % delays[-1])
            found = [flash for flash in flashes(seen, before, resting) if not flash.startswith("row 0")]   # (row 0: the pressure takes its place at once, as at any start)
            check(not found, "%d ms after the turn: %s" % (wait, found))
    return "start 50 to 450 ms after the detent: the pump on in %d to %d ms, no flash" % (min(delays), max(delays))


def recall(sim, scale_at_close):
    sim.do("scale on", "hand 120")   # a cup of 120 g
    sim.go(4000)
    check(coffee(sim)["weighed"], "not weighed")
    sim.do("hand 85.5")   # that cup taken, a lighter one in its place: not the weight of the coffee
    sim.go(35000)
    check(rows(sim)[1].unit == "g", "no weight at rest")
    sim.do("turn -1")
    sim.go(1500)
    check(sim.go(100)["past"], "no past coffee")
    if not scale_at_close:
        sim.do("scale off")
        sim.go(6000)
    check(rows(sim)[1].unit == "g", "the coffee recalled is not in g")


def recall_with_the_scale(sim, images):
    fresh(sim)
    recall(sim, True)
    sim.do("encoder short")
    volume = [(at, now[1]) for at, now in film(sim, 1500)]
    units = [row.unit for _, row in volume]
    check("ml" not in units, "ml on the way: %s" % units)
    darkest = min(range(len(volume)), key=lambda i: volume[i][1].top)
    out, back = [row.top for _, row in volume[:darkest + 1]], [row.top for _, row in volume[darkest:]]
    check(out[-1] <= 5 and sorted(out, reverse=True) == out and sorted(back) == back and len(back) > 5 and back[-1] >= INK - 2, "no fade: %s, %s" % (out, back))
    return "closed: the weight of the coffee fades out, then the one of the scale fades in, always in g"


def recall_without_the_scale(sim, images):
    fresh(sim)
    recall(sim, False)
    sim.do("console s temp 92")
    units = []
    for _, now in film(sim, 3000):
        if now[1].unit == "?":
            continue   # the number is drawn, its unit not yet
        if now[1].unit != (units[-1] if units else None):
            units.append(now[1].unit)
    shown = [unit for unit in units if unit]
    check(shown[-1] == "ml" and rows(sim)[1].unit == "ml" and "g" not in shown[shown.index("ml"):], "units: %s" % units)
    return "a setting from the phone closes it: %s" % " > ".join(unit or "nothing" for unit in units)


# Only the coffees that went to their end (TARGET, TIMER) are recalled: the one shown is known by its pixels, its number over the graph among them
def recall_of_the_complete_coffees(sim, images):
    def stopped_by_hand():
        sim.do("start short")
        reach(sim, RUN, 20)
        sim.go(15000)
        sim.do("start short")
        check(sim.go_until(lambda now: not running(now), 20), "the push does not end the coffee")
        check(sim.go(3000)["graph"], "no graph with the result of a coffee stopped by hand")

    def turned(steps):
        sim.do("turn %d" % steps)
        sim.go(1500)
        return sim.go(100)["past"], sim.raw_frame()

    fresh(sim, "s @%d volume 99" % ADAPTIVE)         # "Adaptive" then ends by its time, before its volume
    stopped_by_hand()                                # 0
    sim.go(35000)
    check(not turned(-1)[0], "a coffee stopped by hand is recalled")
    coffee(sim)                                      # 1
    sim.go(35000)
    past, first = turned(-1)
    check(past, "a coffee that reached its target is not recalled")
    sim.do("encoder short")
    sim.go(2000)
    stopped_by_hand()                                # 2
    check(turned(-1) == (True, first), "over the result of #2, not #1")
    check(not turned(1)[0], "back from #1: not the rest screen")
    coffee(sim)                                      # 3
    sim.go(35000)
    past, last = turned(-1)
    check(past and last != first, "not #3")
    check(turned(-1) == (True, first), "before #3, not #1")
    check(turned(-1) == (True, first), "the oldest one does not stay")
    check(turned(1) == (True, last), "back from #1: not #3")
    check(not turned(1)[0], "back from #3: not the rest screen")
    choose(sim, "Adaptive")
    sim.do("puck 3")                                 # (a fine grind: it does not reach its volume in time)
    coffee(sim)                                      # 4
    sim.go(35000)
    past, timer = turned(-1)
    check(past and timer != last, "a coffee that ended by its time is not recalled")
    check(time_tag(sim), "it has no TIME")
    past, before = turned(-1)
    check(past and before != timer, "nothing before #4")
    check(turned(1) == (True, timer), "back from #3: not #4")
    check(not turned(1)[0], "back from #4: not the rest screen")
    ends = [line.split()[1] for line in journal(sim)[0]]
    check(ends == ["TIMER", "TARGET", "USER", "TARGET", "USER"], "the journal: %s" % ends)
    return "#0 and #2 stopped by hand, with their result and graph, are skipped both ways: #4 (ended by its time), #3, #1; the journal has the five"


def err(sim, images):
    fresh(sim)
    wanted = picture(images, "error-temperature")
    sim.do("probe 250")
    sim.go(3000)
    sim.trace()
    for bad in (True, False):   # then the probe answers again: ERR stays until the restart
        if not bad:
            sim.do("probe 97")
        for _ in range(20):
            sim.go(1500)
            colors, _ = sim.frame()
            check(same_zone(colors, wanted, TEXT_X + 1, 200, *TEMPERATURE_ROW), "not the ERR of the documentation")
    check(not any(line["heater"] or line["probeOk"] for line in sim.trace()), "the heater, or the probe, is back")
    check("PROBE" in sim.ask("p"), "no PROBE line")
    sim.do("restart")
    check(sim.go(6000)["probeOk"], "the restart does not clear it")
    return "ERR as in the documentation for 60 s, also once the probe is good again, heater off; a restart clears it"


DROP = (49, 70, 117, 142)   # its inside: x, y (Layout.h, DROP_WATER)


def power_up(sim, images):
    fresh(sim)
    ready = picture(images, "auto-ready")
    for _ in range(12):
        sim.go(1000)
        colors, _ = sim.frame()
        check(same_zone(colors, ready, *DROP), "something in the drop")
    sim.do("tank 60", "restart")
    sim.go(100)
    booted = sim.go(100)["ms"]
    known = sim.go_until(lambda now: now["tank"] >= 0, 20)
    check(known, "the level never comes")
    sim.go(500)
    colors, _ = sim.frame()
    check(not same_zone(colors, ready, *DROP), "no water in the drop")
    return "without the sensor the drop stays empty; with a simulated one %d %% after %.0f s" % (known["tank"], (known["ms"] - booted) / 1000)


# ---------- 4. The settings from the phone: the side of the R4 ----------

def right_profile(sim, images):
    fresh(sim)
    slots = [int(slot) for slot in re.findall(r"^PROFILE (\d)", sim.ask("s"), re.M)]
    before = {slot: sim.settings(slot) for slot in slots}
    sim.do("console s @%d volume 33" % BLOOM)
    for _ in range(2):   # the profile of the machine changes meanwhile (the first detent only opens the profile screen)
        sim.go(300)
        sim.do("turn 1")
    sim.do("console s @%d temp 90" % ADAPTIVE)
    sim.go(3000)
    sim.do("encoder short")
    sim.go(2000)
    check("EDIT 0" not in sim.ask("s"), "the profile of the machine has not changed")
    changed = {}
    for slot in slots:
        now = sim.settings(slot)
        changed.update({(slot, name): now[name] for name in now if now[name] != before[slot][name]})
    check(changed == {(BLOOM, "volume"): 33, (ADAPTIVE, "temp"): 90}, "changed: %s" % changed)
    return "each value is in the profile that its line names, whatever the one of the machine (the page itself is not here)"


# The water of a flush in the volume field: it is always there, in ml, its number moves with the water, and the target is back after it
def flush_shows_its_water(sim, images):
    seen_ml = []
    for profile in ("Ascaso", "Manual"):
        fresh(sim)
        choose(sim, profile)
        sim.go(3000)
        rest = rows(sim)[1]
        sim.do("select short")
        check(sim.go(100)["state"] == FLUSHING, "%s: no flush" % profile)
        during = film(sim, 4500)
        volume = [now[1] for _, now in during]
        check(all(row.top > FADE_STEP for row in volume), "%s: the volume disappears during the flush" % profile)
        check(sim.go(0)["state"] == FLUSHING, "%s: the flush is over" % profile)
        held = rows(sim)[1]
        check(held.unit == "ml", "%s: the unit is %r" % (profile, held.unit))
        numbers = len({row.light for row in volume})
        check(numbers >= 15, "%s: %d pictures of the number" % (profile, numbers))
        seen_ml.append(numbers)
        sim.go(4000)
        check(abs(rows(sim)[1].light - rest.light) < 5, "%s: the target is not back" % profile)
    return "the number moves (%d and %d pictures of it), always in ml; the target is back after it" % tuple(seen_ml)


# The select button held in the settings mode gives the defaults of the profile back, and of this one only; let go before, it does nothing
def held_for_the_defaults(sim, images):
    fresh(sim, "s @%d volume 33" % BLOOM)
    slots = [int(slot) for slot in re.findall(r"^PROFILE (\d)", sim.ask("s"), re.M)]
    standard = sim.settings()
    others = {slot: sim.settings(slot) for slot in slots if slot != 0}
    changed = {"temp": 90, "volume": 55, "preml": 7, "prewait": 4, "loss": 12}
    for name, value in changed.items():
        sim.ask("s %s %d" % (name, value))
    check(all(sim.settings()[name] == value != standard[name] for name, value in changed.items()), "the settings are not changed")

    sim.do("encoder long")
    sim.go(2500)
    parts = lit_parts(raw_pixels(sim.raw_frame()))
    check(len(parts) == 1, "the ring of the navigation: %s" % parts)
    sim.do("select down")
    sim.go(1600)
    half = lit_parts(raw_pixels(sim.raw_frame()))
    sim.do("select up")
    sim.go(1000)
    check(PARTS // 2 - 1 <= len(half) <= PARTS // 2 + 1, "half way the ring has %s" % half)
    check(lit_parts(raw_pixels(sim.raw_frame())) == parts, "the ring of the navigation is not back")
    sim.ask("g push")
    check(sim.settings()["volume"] == 55, "a hold given up has changed something")

    sim.do("encoder long")
    sim.go(1500)
    sim.do("select down")
    sim.go(3000 + 300)
    now = sim.settings()
    sim.do("select up")
    sim.go(1000)
    check(now == standard, "not the defaults: %s" % {name: now[name] for name in now if now[name] != standard[name]})
    check("settings mode" in sim.ask("g warm"), "the mode is left")
    check({slot: sim.settings(slot) for slot in others} == others, "another profile has changed")
    check(not sim.go(0)["pump"], "the pump runs")
    return "half way the ring has %d parts of %d and nothing changes; at 3 s the settings of the profile are the defaults, those of the others stay" % (len(half), PARTS)


# The programme "Clean" as the user runs it: with detergent, then with clear water; then the blind basket forgotten. A puck that lets nothing through
# is the blind basket (its first 40 ml fill it: more than the real one takes)
def clean_twice(sim, images):
    fresh(sim)
    lines_before = journal(sim)[0]
    sim.do("puck 1000", "turn 1")
    for _ in range(12):   # to the last profile of the menu
        sim.go(200)
        if "profile Clean" in sim.ask("g turn 1"):
            break
    sim.go(4000)
    check("UTILITY Clean" in sim.ask("s"), "Clean is not chosen")

    for run in ("detergent", "clear water"):
        sim.trace()
        sim.do("start short")
        check(sim.go_until(running, 2), "%s: it does not start" % run)
        ended = sim.go_until(lambda now: not running(now), 100, 100)
        check(ended and ended["seconds"] == 90, "%s: %s s" % (run, ended and ended["seconds"]))
        trace = sim.trace()
        ran = [line for line in trace if line["active"]]
        cycles = sum(1 for one, two in zip(ran, ran[1:]) if two["valve"] and not one["valve"]) + 1
        highest = max(line["bar"] for line in ran)
        check(cycles == 5, "%s: %d cycles" % (run, cycles))
        check(all(line["valve"] or not line["pump"] for line in ran), "%s: the pump runs against the closed valve" % run)
        check(8.5 < highest < 10, "%s: %.1f bar" % (run, highest))
        sim.go(5000)
    check(journal(sim)[0] == lines_before, "a line in the journal")

    # No settings, and no water from the select button, however it is pushed, nor from the console
    sim.do("puck 0.02", "encoder long")
    sim.go(1500)
    check(sim.ask("g stop").strip().endswith("rest, profile Clean"), "the settings mode is open")
    for pushes in (("select short",), ("select short", "select short"), ("select long",)):
        for push in pushes:
            sim.do(push)
            sim.go(200)
            check(not sim.go(0)["pump"], "%s: water" % push)
        sim.go(1000)
        now = sim.go(0)
        check(not now["pump"] and not now["active"], "%s: something runs" % pushes[0])
    check("ERR no flush" in sim.ask("g flush"), "the console does not refuse the flush")
    check("ERR no warm up" in sim.ask("g warm"), "the console does not refuse the warm up")
    check(not sim.go(500)["pump"], "the console started the water")

    # The basket is forgotten: the programme does not go on
    sim.do("start short")
    check(sim.go(9000)["active"], "it ended before the end of the first phase")
    now = sim.go(2000)
    check(not now["active"] and not now["valve"] and not now["noWater"], "it goes on without the basket")
    check("no basket" in sim.ask("g stop"), "the console does not say why")

    # The standby gives the coffee back
    sim.ask("s standby 1")
    check(sim.go_until(lambda now: now["standby"], 90, 1000), "no standby")
    sim.do("encoder short")
    sim.go(3000)
    check("UTILITY" not in sim.ask("s"), "Clean is still chosen after the standby")
    return "2 x 5 cycles at %.1f bar at most, nothing in the journal; without the basket it ends after 10 s; the coffee is back after the standby" % highest


# The same without the pressure transducer: the flow sensors tell the blind basket, the pump stays under the OPV
def blind_clean(sim, images):
    fresh(sim)
    sim.do("puck 1000", "transducer off", "turn 1")
    for _ in range(12):
        sim.go(200)
        if "profile Clean" in sim.ask("g turn 1"):
            break
    sim.go(4000)
    sim.trace()
    sim.do("start short")
    check(sim.go_until(running, 2), "it does not start")
    ended = sim.go_until(lambda now: not running(now), 200, 100)
    check(ended and not ended["noWater"] and "no basket" not in sim.ask("g stop"), "it does not go to its end")
    ran = [line for line in sim.trace() if line["active"]]
    level = max(line["level"] for line in ran)
    check(level == 60, "the pump at %d %%" % level)
    sim.do("puck 0.02", "start short")
    check(sim.go(25000)["active"], "it ended before the time of a slow first filling")
    sim.go(7000)
    check("no basket" in sim.ask("g stop"), "the console does not say that there is no basket")
    sim.do("transducer on")
    return "to its end in %d s, the pump at %d %% at most; without the basket it ends after 30 s" % (ended["seconds"], level)


# ---------- The older ones ----------

def auto_preinfusion(sim, images):
    fresh(sim, "s preml 51")
    now = coffee(sim)
    trace = sim.trace()
    check(states(trace)[:4] == [PRE, WAIT, RUN, FINISHED] and now["calOffered"], "states %s" % states(trace))
    first = [line["ms"] for line in trace if line["state"] == PRE][0]
    full = [line["ms"] for line in trace if line["state"] == WAIT][0] - first

    # So coarse that it does not resist. The water of these 30 s goes to the cup: a target that it does not reach before the main phase
    sim.ask("s volume 99")
    sim.do("puck 0.03")
    now = coffee(sim)
    trace = sim.trace()
    check([state for state in states(trace) if state in (PRE, WAIT, RUN)] == [PRE, RUN] and not now["calOffered"], "coarse: states %s" % states(trace))
    late = [line["ms"] for line in trace if line["state"] == RUN][0] - [line["ms"] for line in trace if line["state"] == PRE][0]
    check(abs(late - 30000) < 500, "coarse: %d ms" % late)
    return "a puck that resists ends it after %.1f s; one that does not, at 30 s, without the wait nor CAL (a puck of the model)" % (full / 1000)


def bloom(sim, images):
    fresh(sim)
    choose(sim, "Bloom")
    settings = sim.settings()
    sim.trace()
    coffee(sim)
    trace = sim.trace()
    check([state for state in states(trace) if state != IDLE] == [PRE, WAIT, RUN, FINISHED], "states %s" % states(trace))
    entered = {state: [line for line in trace if line["state"] == state][0] for state in (PRE, WAIT, RUN)}
    waited = (entered[RUN]["ms"] - entered[WAIT]["ms"]) / 1000
    check(abs(waited - settings["prewait"]) < 0.5, "a wait of %.1f s" % waited)
    line = journal(sim)[0][0]
    check("TARGET" in line and "Bloom" in line, line)
    return "gentle pre-infusion (pump at %d %%), %.0f s of rest, then the extraction to its target" % (entered[PRE]["level"], waited)


def first_drop(sim, images):
    fresh(sim, "s @%d volume 40" % ADAPTIVE)
    choose(sim, "Adaptive")
    sim.do("scale on")
    sim.go(3000)
    before = sim.settings()
    check(coffee(sim)["weighed"], "not weighed")
    after = sim.settings()
    check(before["dropdelay"] == 0 and after["dropdelay"] > 0, "dropdelay %.2f, then %.2f" % (before["dropdelay"], after["dropdelay"]))
    sim.do("scale off")
    sim.go(5000)
    now = coffee(sim)
    check("TARGET" in journal(sim)[0][0] and abs(now["volume"] - 40) < 5, "without the scale: %.1f ml" % now["volume"])
    return "learned from a weighed coffee: %.2f s and %.1f ml after 1 bar; the next one, not weighed, ends at %.1f ml (a puck of the model)" % (
        after["dropdelay"], after["dropvolume"], now["volume"])


# The cup touched in a weighed coffee: a hand on it, then lifted and put back
# The whole programme, with the real regulation of the pump against the model of the water
def descale(sim, images):
    fresh(sim)
    lines_before = journal(sim)[0]
    sim.do("puck 0.02", "wand open", "turn 1")
    for _ in range(12):   # to the last profile of the menu
        sim.go(200)
        if "profile Descale" in sim.ask("g turn 1"):
            break
    sim.go(4000)
    check("UTILITY Descale" in sim.ask("s"), "Descale is not chosen")
    sim.trace()

    def pumps_then_stops(what, seconds):
        check(sim.go_until(lambda now: now["pump"], 2), "%s: the pump does not start" % what)
        stopped = sim.go_until(lambda now: not now["pump"], seconds, 100)
        check(stopped and stopped["active"], "%s: the pump does not stop, or the programme does" % what)

    def waits_for(what):
        sim.go(2000)
        answer = sim.ask("g flush")
        check("ERR descaling" in answer and not sim.go(0)["pump"], "%s: %s" % (what, answer))

    sim.do("start short")
    for what in ("the first descaler", "the second descaler"):
        pumps_then_stops(what, 200)
        sim.go(595000)
        check(not sim.go(0)["pump"], "%s: no soak" % what)
        sim.go(6000)
    waits_for("fill the tank")
    sim.do("start short")
    pumps_then_stops("the first rinse", 300)
    sim.go(61000)
    pumps_then_stops("the second rinse", 300)
    waits_for("close the wand")
    trace = sim.trace()
    check(not any(line["valve"] for line in trace), "the valve opens before the wand is closed")

    # A blind basket was left: a pause, far from the overpressure lock; without it the water goes through
    sim.do("wand closed", "puck 1000", "start short")
    pumps_then_stops("the blind basket", 95)
    highest = max(line["bar"] for line in sim.trace())
    check(highest < 6, "the blind basket: %.1f bar" % highest)
    sim.do("puck 0.02", "start short")
    began = sim.go_until(lambda now: now["pump"] and now["valve"], 2)
    check(began, "the grouphead: no water")
    ended = sim.go_until(lambda now: not now["active"], 95, 100)
    check(ended and not ended["noWater"], "the grouphead: it does not end")
    trace += sim.trace()
    check(not any(line["heater"] for line in trace if line["active"]), "the boiler is heated")
    check(sim.go_until(lambda now: now["heater"], 60), "the heating does not come back")
    check(journal(sim)[0] == lines_before, "a line in the journal")
    return "the valve closed until the wand is; a blind basket there: %.1f bar, a pause; then the water of the grouphead in %.0f s; no heat before the end" % (
        highest, (ended["ms"] - began["ms"]) / 1000)


def cup_moved(sim, images):
    out = []
    for name, hand, seconds in (("pressed", 45, 3), ("lifted", -150, 3), ("pressed long", 45, 12)):
        fresh(sim)
        sim.do("scale on")
        sim.go(3000)
        sim.do("start short")
        check(sim.go_until(lambda now: now["state"] == RUN and now["volume"] > 8, 60), "no coffee")
        sim.do("hand %d" % hand)
        now = sim.go(seconds * 1000)
        check(now["active"] or seconds > 3, "%s: the hand stops the coffee" % name)
        sim.do("hand 0")
        check(sim.go_until(lambda now: not running(now), 60), "no end")
        cup = sim.go(3000)["grams"]
        check(abs(cup - CHOSEN) < 5, "%s: %.1f g in the cup for %.0f" % (name, cup, CHOSEN))
        out.append("%s %d s: %.1f g" % (name, seconds, cup))
    return ", ".join(out) + " for 40"


def cup_lifted_after_the_stop(sim, images):
    out = []
    for after in (500, 1500, 3000, 4500):
        fresh(sim)
        sim.do("scale on")
        sim.go(3000)
        sim.do("start short")
        reach(sim, FINISHED, 90)
        full = sim.go(after)["grams"]
        for grams in (15, -10, -60, -200):   # a hand takes it: a weight more, then less and less
            sim.do("hand %d" % grams)
            sim.go(150)
        sim.go(12000)
        cup = float(re.search(r"cup ([\d.]+)", journal(sim)[0][0])[1])
        out.append("%.1f s: %.1f of %.1f g" % (after / 1000, cup, full))
        check(abs(cup - full) < 3, "lifted after " + ", ".join(out))
    return "the journal keeps the cup, lifted after " + ", ".join(out)


def level_sensor(sim, images):
    fresh(sim)
    sim.do("tank 0", "restart")
    check(sim.go_until(lambda now: now["tank"] == 0, 20), "no level")
    sim.trace()
    for gesture in ("start short", "select short", "select double", "steam on"):
        sim.do(gesture)
        sim.go(3000)
    ready = picture(images, "auto-ready")
    shown = set()
    for _ in range(20):
        sim.go(150)
        colors, _ = sim.frame()
        shown.add(same_zone(colors, ready, 42, 72, 107, 147))
    check(shown == {True, False}, "the drop does not blink")
    check(not any(line["pump"] or line["steaming"] for line in sim.trace()), "something starts with an empty tank")
    sim.do("steam off", "tank 60")
    check(sim.go_until(lambda now: now["tank"] > 50, 20), "the level does not follow")
    sim.do("start short")
    reach(sim, RUN, 20)
    sim.do("tank 0")
    check(sim.go(5000)["active"], "the level stops a coffee")
    return "0 %: the drop blinks, nothing starts; refilled, a coffee starts, and the level does not stop it (a simulated sensor)"


TRIALS = [
    ("1.1", standby_after_steam), ("1.2", standby), ("1.3", cal_during_calibration), ("1.4", cal), ("1.5", cold_water), ("1.7", dimmer),
    ("1.8", pressure_zero), ("2.1", stopped_in_the_wait), ("2.2", empty_tank), ("2.3", steam_in_a_coffee), ("2.4", adaptive_to_its_end),
    ("new", adaptive_holds_the_flow),
    ("new", flat_turned),
    ("2.5", curves_kept), ("new", tail_of_the_graph), ("new", settings_end_the_result), ("3.1", quick_turn), ("3.2", quick_exit), ("3.3", recall_with_the_scale), ("3.4", recall_without_the_scale),
    ("new", recall_of_the_complete_coffees), ("new", clean_twice), ("new", blind_clean), ("new", descale), ("new", flush_shows_its_water), ("new", held_for_the_defaults),
    ("3.5", err), ("3.6", power_up), ("4.1", right_profile), ("old", auto_preinfusion), ("old", bloom), ("old", first_drop),
    ("old", cup_moved), ("old", cup_lifted_after_the_stop), ("old", level_sensor),
]


def main():
    program, page, images = sys.argv[1:4]
    words = sys.argv[4:]
    named = [(item, trial, trial.__name__.replace("_", " ")) for item, trial in TRIALS]
    chosen = [one for one in named if not words or any(word in one[2] for word in words)]
    if not chosen:
        raise SystemExit("FAIL no trial has one of these words in its name: %s" % " ".join(words))
    simulator = Simulator(program, page)
    try:
        for item, trial, name in chosen:
            try:
                report(True, "%s %s: %s" % (item, name, trial(simulator, images)))
            except Failed as reason:
                report(False, "%s %s: %s" % (item, name, reason))
    finally:
        simulator.stop()
    sys.exit(simulator_client.failures != 0)


main()
