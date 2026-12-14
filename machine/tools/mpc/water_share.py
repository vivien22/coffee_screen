"""A proposal, NOT in the firmware: the unknown power d of the observer must not wind up while water runs. Results in "Proposal" of README.md.

  - While water runs, the error of the observer goes to the heat the water takes (m, W per ml/s) and not to d: it leaves with the water.
  - For HOLD_S after at least MIN_ML of water, both move at SLOW times their speed: the probe is still falling late, d would learn that.
  - The warm up of the cup is cut too, a few seconds before its end.

Two tests: the simulated loop (machine_loop.py), and the MEASURED curves computed again with another regulator. The second keeps the defects
that the model shows on the machine (the probe falling longer, eff moving): the simulated loop hides them and is too kind to the proposal."""
from multiprocessing import Pool

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

from check_mpc import fit_eff, water_end
from control import CP, DT, FLOW_TAU, FirmwareControl
from data import COLD_START, joined_record, journal_curve, journal_record
from loop import score
from machine_loop import BLANKS, COFFEES, COOLDOWN, H, SP, Water, run, stays
from model import FILTER_TAU
from plants import NOMINAL, OTHERS
from simple_fix import MPC

SLOW, HOLD_S, MIN_ML = 0.4, 90.0, 10.0
SHARE_MAX = 90.0                 # limit of m, W per ml/s (the nominal water takes 260)


class WaterShare(FirmwareControl):
    def __init__(self, slow=SLOW):
        super().__init__(SP, NOMINAL, **MPC)
        self.slow = slow

    def start(self, temperature, duty):
        super().start(temperature, duty)
        self.m, self.got, self.since = 0.0, 0.0, 1e9

    def go(self, temperature, flow, applied, heat_water=True):
        p = self.p
        if self.x is None:
            self.start(temperature, 0.0)
            self.d, self.smooth = 0.0, 0.0
        self.smooth += (flow - self.smooth) * DT / FLOW_TAU
        self.us[-1] = applied
        self.ws = self.ws[1:] + [self.smooth]
        w = self.ws[0]                                        # the water that reaches the block now
        if flow > 0.3:
            if self.since > 20:                               # another water: nothing is kept from the one before
                self.got = self.m = 0.0
            self.got += flow * DT
            self.since = 0.0
        else:
            self.since += DT
        speed = self.L[4] * (self.slow if self.got >= MIN_ML and self.since < HOLD_S else 1.0)
        d = self.d
        self.d += self.m * w
        self.x = self.step(self.x, self.us[0], w)
        self.d = d
        e = temperature - self.x[3]
        self.x = self.x + self.L[:4] * e
        if w > 0.5:
            self.m = min(max(self.m + speed * e / max(w, 1.0), -SHARE_MAX), SHARE_MAX)
        elif self.smooth <= 0.3 and w <= 0.3:
            self.d = min(max(d + speed * e, -400.0), 400.0)
        hold = p["loss"] * (self.sp - p["Troom"]) - self.d
        if heat_water:
            hold += (p["eff"] * CP * (self.sp - p["Tin"]) - self.m) * self.smooth
        target = np.array([self.sp + min(hold, p["P"]) / self.g, self.sp, self.sp, self.sp])
        u = min(max((hold + float(self.K @ (target - self.x))) / p["P"], 0.0), 1.0)
        self.us = self.us[1:] + [u]
        return u


def today():
    return FirmwareControl(SP, NOMINAL, **MPC)


MAKE = {"today": today, "proposal": WaterShare}
EVERY = [NOMINAL, *OTHERS.values()]
USUAL = [{**p, "eff": e, "Tin": t} for p in EVERY for e in (0.70, 0.85, 1.0) for t in (16.0, 22.0)]
BLANK = [{**p, "eff": e} for p in EVERY for e in (0.85, 0.95, 1.05, 1.12)]             # what the blank shots of 2026-12-14 showed


def warm_up(seconds=14.5, ml=60.0):
    t = np.arange(0, seconds + 5, H)
    return Water(np.minimum(t, seconds) * ml / seconds, 0 * t, seconds)


def again(r, stop, control, p, cut=None, cold=False):
    """The measured curve r with another regulator = the measure + what the model says of the DIFFERENCE of heat"""
    t = (np.arange(len(r.duty)) + 1) * DT
    Y = np.interp(t, (r.t_obs + 1) * DT, r.y)
    control.start(Y[0], 0.0 if cold else p["loss"] * (Y[0] - p["Troom"]) / p["P"])
    control.smooth = 0.0
    if cold:
        control.d = 0.0
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    h = b = s = probe = f = 0.0
    nw, late = int(round(p["dw"] / DT)), [0.0] * (int(round(p["du"] / DT)) + 1)
    T, U, u = [], [], r.duty[0]
    for i in range(len(t)):
        T.append(Y[i] + f)
        u = control.go(T[-1], r.flow[i], u, not (cut is not None and stop - cut <= t[i] <= stop))
        U.append(u)
        late = late[1:] + [u - r.duty[i]]
        w = r.flow[i - nw] if i >= nw else 0.0
        q, z = (h - b) * g, p["ks"] * (b - s)
        h += DT * (p["P"] * late[0] - q) / Ch
        b += DT * (q - p["eff"] * CP * w * b - z - p["loss"] * b) / Cb
        s += DT * z / p["Cs"]
        probe += DT / p["tau_p"] * (b - probe)
        f += DT / FILTER_TAU * (probe - f)
    return np.array(T), np.array(U)


def in_a_row():
    """A blank shot, a warm up at 120 s, a coffee at 180 s"""
    n = int(260 / H)
    parts = ((0, Water.of_curve(207)), (120, warm_up()), (180, Water.of_curve(209)))
    total = []
    for f in ("into", "out"):
        x, base = np.zeros(n), 0.0
        for at, water in parts:
            y, k = getattr(water, f), int(at / H)
            x[k:] = base + y[np.minimum(np.arange(n - k), len(y) - 1)]
            base = x[-1]
        total.append(x)
    return Water(*total, 180 + parts[2][1].stop)


def job(a):
    name, kind, p, n, cut, T0 = a
    c = MAKE[name]()
    if kind == "cold":
        T = run({**p, "Troom": 21.0}, c, T0=21.0, cold=True, seconds=900)[0]
        return stays(T, SP, 1.0), T.max() - SP
    if kind == "cooldown":
        T = run(p, c, Water.pulses(COOLDOWN), T0=145.0, seconds=500, allowed=lambda t: t >= 100)[0][400:]
        return stays(T, SP, 1.0), T.max() - SP
    if kind == "row":
        water, q = in_a_row(), p["ks"] * 20 + p["loss"] * (SP - p["Troom"])
        T = run(p, c, water, seconds=400, cut=6.0, state=(SP + q * p["tau_h"] / (p["C"] * p["fh"]), SP, SP - 20, SP))[0]
        end = int(water.stop / DT)
        return T[160:480].max() - SP, T[560:720].max() - SP, T[720] - SP, T[720:end].min() - SP, T[end:].max() - SP
    water = warm_up() if kind == "warm" else Water.of_curve(n)
    return score(run(p, c, water, T0=T0, cut=cut)[0], SP, water.stop)


if __name__ == "__main__":
    print("The measured curves computed again: lowest, highest, shown (recorded: lowest, highest)")
    shots = (206, 207, 208, 196, 197, 203, 204, 209, 198)
    fig, ax = plt.subplots(2, 4, figsize=(20, 7), sharex=True, sharey="row")
    for n in shots:
        r, c = journal_record(n), journal_curve(n)
        stop = water_end(c)
        p = {**NOMINAL, "Tin": r.extra["Tin"]}
        p["eff"] = fit_eff(p, r, 0.0)[0]
        line = "  #%d (%.1f %.1f)" % (n, r.y.min() - 5, r.y[r.y.argmin():].max() - 5)
        k = (206, 207, 208, 209).index(n) if n in (206, 207, 208, 209) else None
        if k is not None:
            ax[0, k].plot(c["t_s"], c["temp_c"], "k", label="measured"); ax[1, k].plot(c["t_s"], c["heat_pct"], "k")
            ax[0, k].set_title("#%d, %s" % (n, "coffee" if n == 209 else "blank shot"))
            for a in ax[:, k]:
                a.axvline(stop, color="b", ls=":"); a.grid()
        for name, make in MAKE.items():
            T, U = again(r, stop, make(), p, 6.0 if n in (198, 209) else None)
            line += " | %s %.1f %.1f, %.1f kJ" % (name, T.min() - 5, T[T.argmin():].max() - 5, U.sum() * DT * 1.1)
            if k is not None:
                color = "C3" if name == "today" else "C0"
                t = (np.arange(len(T)) + 1) * DT
                ax[0, k].plot(t, T - 5, color, label=name + ", computed again"); ax[1, k].plot(t, U * 100, color)
        print(line)
    ax[0, 0].legend(); ax[0, 0].set_ylabel("displayed, C"); ax[1, 0].set_ylabel("heat, %")
    fig.tight_layout(); fig.savefig("proposal_water_share.png", dpi=70)
    for title, r in (("#200-#202", joined_record(COLD_START, "cold")), ("#205", journal_record(205))):
        for name, make in MAKE.items():
            T, _ = again(r, 0.0, make(), NOMINAL, cold=True)
            print("  heat-up %s, %s: within 1 C at %.0f s, highest %+.1f, last %+.1f" % (title, name, stays(T, SP, 1.0), T.max() - SP, T[-1] - SP))

    with Pool() as pool:
        for title, kind, plants, numbers, cut, T0 in (
                ("7 coffees x 24 boilers, end predicted", "coffee", USUAL, COFFEES, "predicted", SP), ("3 blank shots x 16 boilers", "blank", BLANK, BLANKS, None, SP),
                ("3 blank shots, cut 6 s", "blank", BLANK, BLANKS, 6.0, SP),
                *(("warm up from %.0f C shown, cut %s" % (T0 - 5, c), "warm", BLANK, (0,), c, T0) for T0 in (95.0, 97.0) for c in (None, 3.0, 6.0, 9.0))):
            print(title)
            for name in MAKE:
                a = np.array(pool.map(job, [(name, kind, p, n, cut, T0) for p in plants for n in numbers]))
                print("  %-9s drop %.1f (%.1f) | overshoot %.1f (%.1f) | back %3.0f s" % (
                    name, a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 1].max(), np.median(a[:, 2])), flush=True)
        for name in MAKE:
            for kind in ("cold", "cooldown"):
                print("%s, %s:" % (kind, name), " | ".join("%.0f s %+.1f" % x for x in pool.map(job, [(name, kind, p, 0, None, SP) for p in EVERY])))
            a = np.array(pool.map(job, [(name, "row", p, 0, None, SP) for p in BLANK]))
            print("blank, warm up, coffee in a row, %s: highest %+.1f (%+.1f), %+.1f (%+.1f) | coffee starts %+.1f, lowest %+.1f, highest %+.1f (%+.1f)" % (
                name, a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 1].max(), a[:, 2].mean(), a[:, 3].mean(), a[:, 4].mean(), a[:, 4].max()))
