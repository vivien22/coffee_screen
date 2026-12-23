"""The closed loop closer to the machine than loop.py: boiler in steps of 50 ms, relay window of 1 s, flow counted in pulses, steps of
the probe, filter of the firmware, end of the water predicted as WaterEnd.h does. Run it for the results of "On the machine" in README.md."""
import math

import numpy as np

from control import DT, CurrentPid, FirmwareControl
from data import journal_curve
from model import CP, FILTER_TAU
from plants import NOMINAL, OTHERS
from simple_fix import MPC

H = 0.05
N = int(round(DT / H))
WINDOW = int(round(1.0 / H))
SP = 95.0
PULSES_IN, PULSES_OUT = 11.81, 30.68      # per ml, as Config.h
CUT_S, CUT_BACK_S, RATE_TAU, RATE_MIN = 6.0, 8.0, 2.0, 0.3      # WATER_END_* of Config.h
OVERHEAT = 10.0                           # HEATER_OVERHEAT_C of Config.h
COFFEES = (198, 189, 190, 191, 192, 193, 194)
BLANKS = (196, 197, 204)


def mpc(share=True):
    return FirmwareControl(SP, NOMINAL, share=share, **MPC)


class Pid:
    """The regulator before the LQG, called the same way"""

    def __init__(self):
        self.c = CurrentPid(SP)

    sp = property(lambda self: self.c.sp, lambda self, v: setattr(self.c, "sp", v))

    def start(self, temperature, duty):
        self.c.start(temperature, duty)

    def restart(self):
        self.c.last = None

    def go(self, temperature, flow, applied, heat_water=True, cooldown=False):
        return self.c(temperature, flow, None if heat_water else 0.0)


class Water:
    """Volumes In and Out counted since the start, on the H grid; stop: when the pump stops (s)"""

    def __init__(self, into, out, stop, before=0.0):
        pad = np.zeros(int(round(before / H)))
        self.into, self.out, self.stop = np.concatenate([pad, into]), np.concatenate([pad, out]), before + stop
        k = min(int(self.stop / H), len(self.into) - 1)
        self.target = int(self.into[k] * PULSES_IN) / PULSES_IN - int(self.out[k] * PULSES_OUT) / PULSES_OUT

    @staticmethod
    def of_curve(number, before=0.0):
        c = journal_curve(number)
        t = np.concatenate([[0], c["t_s"]])
        grid = np.arange(0, t[-1], H)
        total = [np.interp(grid, t, np.concatenate([[0], np.cumsum(c[k])])) for k in ("in_ml", "out_ml")]
        return Water(*total, c["t_s"][np.flatnonzero(c["pump_pct"] > 0)[-1]], before)

    @staticmethod
    def pulses(on, rate=5.0, seconds=600.0):
        """The pump on during the intervals (start, end) given"""
        grid = np.arange(0, seconds, H)
        return Water(H * rate * np.cumsum(sum(((grid >= a) & (grid < b)).astype(float) for a, b in on)), 0 * grid, seconds)


COOLDOWN = ((0, 10), (18, 23), (31, 36), (44, 49), (57, 62), (70, 75))      # the pulses of a cooldown from 145 C (s)
NO_WATER = Water(np.zeros(1), np.zeros(1), 0.0)


class WaterEnd:
    """src/core/control/WaterEnd.h"""

    def __init__(self):
        self.rate, self.ending = 0.0, False

    def __call__(self, ml_left, rate):
        self.rate += (rate - self.rate) * DT / RATE_TAU
        left = ml_left / self.rate if self.rate >= RATE_MIN else math.inf
        self.ending = left <= (CUT_BACK_S if self.ending else CUT_S)
        return self.ending


def run(p, control, water=NO_WATER, T0=SP, cold=False, seconds=300, cut=None, error=0.0, allowed=lambda t: True, setpoints=(), draw=None,
        state=None, rows=None, settled=True, restart_when_back=False, cooldown=lambda t: False):
    """cut: None, "predicted", or the seconds before the known end (error: later by this much). setpoints: (time, setpoint, full power
    below). cooldown(t): the machine cools down. draw(t): W taken by the steam. state: element, block, slow mass, probe at the start. settled: the controller knows the
    boiler at the start. rows: a list that gets every call of the controller. Returns the filtered probe, the duty, the changes of the
    relay."""
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    rest = 0.0 if cold else p["loss"] * (T0 - p["Troom"])
    Th, Tb, Ts, Tp = state or (T0 + rest / g, T0, T0, T0)
    y = Tp
    if settled and not cold:
        control.start(T0, rest / p["P"])
        control.smooth = 0.0
    late_heat, late_water = int(round(p["du"] / H)), int(round(p["dw"] / H))
    relay = [rest / p["P"]] * (late_heat + 1)
    rng, end = np.random.default_rng(0), WaterEnd()
    into, out, stop = water.into, water.out, water.stop
    seen_in = seen_out = on_steps = changes = 0
    duty, last, full, was_allowed, todo = 0.0, False, 0.0, True, list(setpoints)
    T, U = [], []
    for k in range(int(seconds / H)):
        t = k * H
        if k % N == 0:
            y += (round((Tp + rng.normal(0, 0.03)) / 0.034) * 0.034 - y) * DT / (FILTER_TAU + DT)
            i = min(k, len(into) - 1)
            a, b = int(into[i] * PULSES_IN), int(out[i] * PULSES_OUT)
            flow = max(0.0, ((a - seen_in) / PULSES_IN - (b - seen_out) / PULSES_OUT) / DT) if t <= stop + 0.1 else 0.0
            seen_in, seen_out = a, b
            ending = False
            if cut == "predicted":
                ending = t <= stop and end(water.target - (a / PULSES_IN - b / PULSES_OUT), flow)
            elif cut is not None:
                ending = stop - cut + error <= t <= stop + 0.1
            if todo and t >= todo[0][0]:
                _, control.sp, full = todo.pop(0)
            ok = allowed(t)
            if restart_when_back and ok and not was_allowed:
                control.restart()
            was_allowed = ok
            seen = (round(y, 4), round(flow, 4), round(on_steps / N, 4), not ending, bool(cooldown(t)))
            asked = control.go(*seen)
            if rows is not None:
                rows.append((control.sp, *seen, asked))
            duty = 1.0 if full and control.sp - y > full else asked
            if not ok or y > control.sp + OVERHEAT:
                duty = 0.0
            on_steps = 0
            T.append(y)
            U.append(duty)
        on = (k % WINDOW) * H < duty - 1e-9
        changes += on != last
        last = on
        on_steps += on
        relay.append(float(on))
        u = relay.pop(0)
        i = k - late_water
        w = max(0.0, (into[i] - out[i] - into[i - 1] + out[i - 1]) / H) if 0 < i < len(into) else 0.0
        q, z = (Th - Tb) * g, p["ks"] * (Tb - Ts)
        Th += H * (p["P"] * u - q) / Ch
        Tb += H * (q - p["eff"] * CP * w * (Tb - p["Tin"]) - z - p["loss"] * (Tb - p["Troom"]) - (draw(t) if draw else 0.0)) / Cb
        Ts += H * z / (p["Cs"] or 1.0)
        Tp += H / p["tau_p"] * (Tb - Tp)
    return np.array(T), np.array(U), changes


def stays(T, setpoint, band):
    """When it enters the band for good (s)"""
    out = np.flatnonzero(np.abs(T - setpoint) > band)
    return (out[-1] + 1) * DT if len(out) else 0.0


if __name__ == "__main__":
    from loop import score
    every = [NOMINAL, *OTHERS.values()]
    spread = [{**p, "eff": e, "Tin": t} for p in every for e in (0.70, 0.85, 1.0) for t in (16.0, 22.0)]
    waters = {n: Water.of_curve(n) for n in COFFEES + BLANKS}

    def table(title, numbers, cases):
        print("\n" + title)
        for name, make, options in cases:
            a = []
            for p in spread:
                for n in numbers:
                    T, _, changes = run(p, make(), waters[n], **options)
                    a.append(score(T, SP, waters[n].stop) + (changes,))
            a = np.array(a)
            print("  %-26s drop %.1f (%.1f) | overshoot %.1f (%.1f) | back %3.0f s, never %d/%d | relay %.0f changes" % (
                name, a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 1].max(), np.median(a[:, 2]), np.isinf(a[:, 2]).sum(), len(a),
                a[:, 3].mean()), flush=True)
    table("7 coffees x 24 boilers", COFFEES, [("PID", Pid, {}), ("LQG", mpc, {}), ("LQG, end predicted", mpc, dict(cut="predicted"))] + [
        ("LQG, cut %g s, %+d s" % (c, e), mpc, dict(cut=c, error=e)) for c in (3, 6, 8) for e in (-3, 0, 3)])
    table("3 blank shots x 24 boilers", BLANKS, [("PID", Pid, {}), ("LQG", mpc, {}), ("LQG, end predicted", mpc, dict(cut="predicted"))])
    print("\nCold start from 21 C: within 1 C for good, highest")
    for name, make in (("PID", Pid), ("LQG", mpc)):
        r = [run({**p, "Troom": 21.0}, make(), T0=21.0, cold=True, seconds=900)[0] for p in every]
        print("  %-4s" % name, " | ".join("%3.0f s %+.1f" % (stays(T, SP, 1.0), T.max() - SP) for T in r))
    print("\nSteam at 140 C (probe), nominal boiler; 1500 W drawn for 20 s at 400 s")
    for name, make, full in (("PID + full power", Pid, 1.0), ("LQG + full power", mpc, 1.0), ("LQG alone", mpc, 0.0)):
        T, _, _ = run(NOMINAL, make(), seconds=900, setpoints=[(20.0, 140.0, full)], draw=lambda t: 1500.0 * (400 <= t < 420))
        print("  %-17s 139 C after %3.0f s, %+.1f | after the steam: lowest %.1f, %+.1f" % (
            name, np.argmax(T > 139) * DT - 20, T[:1600].max() - 140, T[1600:].min() - 140, T[1600 + np.argmin(T[1600:]):].max() - 140))
    print("\nAfter the cooldown (100 s without heat, 6 pulses of the pump, from 145 C): highest, within 1 C for good")
    for name, again in (("observer kept", False), ("observer restarted", True)):
        r = [run(p, mpc(), Water.pulses(COOLDOWN), T0=145.0, seconds=500, allowed=lambda t: t >= 100, cooldown=lambda t: t < 100,
                 restart_when_back=again)[0][400:] for p in every]
        print("  %-18s" % name, " | ".join("%.1f %3.0f s" % (T.max(), stays(T, SP, 1.0)) for T in r))
