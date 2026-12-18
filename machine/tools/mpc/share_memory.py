"""Keeping the heat taken by the water (m, shareW_ in the firmware) from one water to the next, instead of starting again from 0: a study,
nothing of it is in the firmware. Results in "Keeping m from one coffee to the next" of README.md.

1. The records replayed: m at the end of the water, against the value the fitted eff of the record gives.
2. The simulated loop (machine_loop.py), coffees with the end predicted, tank from 15 to 35 C. The memory is the value m reaches at the end
   of the water once it starts from it (the fixed point: what a mean over many alike shots gives). Kept on every water, or only on the
   coffees (the firmware could tell them by the water of the OPV: 22 to 44 ml for a coffee, 0 for a blank shot)."""
from multiprocessing import Pool

import numpy as np

from check_mpc import fit_eff, seen_flow, water_end
from control import CP, DT, WATER_SHARE, FirmwareControl
from data import journal_curve, journal_record
from loop import score
from machine_loop import COFFEES, SP, Water, run
from plants import NOMINAL, OTHERS
from simple_fix import MPC

EVERY = [NOMINAL, *OTHERS.values()]
EFFS = (0.80, 0.88, 0.95)          # coffees: 0.88 and 0.89 measured (#198, #209)
BLANK_EFF = 1.05                   # blank shots: 0.84 to 1.14, mostly 0.95 to 1.12
REPLAYED = (196, 197, 198, 203, 204, 206, 207, 208, 209, 210, 211)


class Memory(FirmwareControl):
    """FirmwareControl whose m starts each new water from memory instead of 0"""

    def __init__(self, memory=0.0):
        super().__init__(SP, NOMINAL, **MPC)
        self.memory = memory

    def go(self, temperature, flow, applied, heat_water=True, cooldown=False):
        c = WATER_SHARE
        new = self.x is not None and not cooldown and flow > c["FLOWING"] and (self.since >= c["NEW_WATER_S"] or not self.sharing)
        u = super().go(temperature, flow, applied, heat_water, cooldown)
        if new:
            self.m += self.memory
        return u


def shot(p, n, memory=0.0):
    """(drop, overshoot), m at the end"""
    c, water = Memory(memory), Water.of_curve(n)
    return score(run(p, c, water, cut="predicted")[0], SP, water.stop)[:2], c.m


def learned(p, n, times=4):
    m = 0.0
    for _ in range(times):
        m = shot(p, n, m)[1]
    return m


def job(a):
    """One coffee n (eff, tank) with: no memory, the memory of the same coffee, of blank shots, of the coffee before (another eff and
    another curve), of the same coffee with the tank at 22 C"""
    p, eff, tank, n = a
    q = {**p, "eff": eff, "Tin": tank}
    k = COFFEES.index(n)
    before = {**q, "eff": EFFS[(EFFS.index(eff) + 1) % len(EFFS)]}
    memories = (0.0, learned(q, n), learned({**q, "eff": BLANK_EFF}, 207), learned(before, COFFEES[k - 1]), learned({**q, "Tin": 22.0}, n))
    return [x for m in memories for x in shot(q, n, m)[0]] + list(memories[1:3])


def blank_job(a):
    """A blank shot given the memory of coffees: what it costs if it is used on every water"""
    p, eff, tank = a
    q = {**p, "Tin": tank}
    m = learned({**q, "eff": 0.88}, 198)
    return [*shot({**q, "eff": eff}, 207)[0], *shot({**q, "eff": eff}, 207, m)[0]]


CASES = ("no memory", "same coffee", "blank shots", "coffee before", "tank at 22")


if __name__ == "__main__":
    print("Replayed on the records: m at the end of the water (W per ml/s)")
    for n in REPLAYED:
        r, c = journal_record(n), journal_curve(n)
        t = (np.arange(len(r.duty)) + 1) * DT
        T = np.interp(t, (r.t_obs + 1) * DT, r.y)
        control = FirmwareControl(SP, NOMINAL, **MPC)
        control.start(T[0], NOMINAL["loss"] * (T[0] - NOMINAL["Troom"]) / NOMINAL["P"])
        control.smooth = 0.0
        flow, m = seen_flow(r), []
        for i in range(len(t)):
            control.go(T[i], flow[i], r.duty[max(i - 1, 0)])
            m.append(control.m)
        end = int(water_end(c) / DT)
        eff = fit_eff({**NOMINAL, "Tin": r.extra["Tin"]}, r, 0.0)[0]
        print("  #%d %-6s tank %.1f, OPV %4.1f ml | at -10 s %+4.0f, -5 s %+4.0f, end %+4.0f | eff %.2f gives %+4.0f" % (
            n, "coffee" if n in (198, 209) else "blank", r.extra["Tin"], c["out_ml"].sum(), m[end - 40], m[end - 20], m[end],
            eff, (NOMINAL["eff"] - eff) * CP * (r.y.min() - 2 - r.extra["Tin"])))

    print("\nSimulated coffees, 7 coffees x 12 boilers: drop, overshoot mean (worst), memory by case")
    with Pool() as pool:
        for tank in (15.0, 22.0, 28.0, 35.0):
            a = np.array(pool.map(job, [(p, e, tank, n) for p in EVERY for e in EFFS for n in COFFEES]))
            print("  tank %2.0f C | " % tank + " | ".join("%s %.1f %.1f (%.1f)" % (name, a[:, 2 * i].mean(), a[:, 2 * i + 1].mean(),
                  a[:, 2 * i + 1].max()) for i, name in enumerate(CASES)) + " | m %+.0f, blanks %+.0f" % (a[:, -2].mean(), a[:, -1].mean()))
        print("\nBlank shot #207 x 12 boilers (eff 0.95 to 1.12) with the memory of coffees: drop, overshoot mean (worst)")
        for tank in (15.0, 22.0, 35.0):
            a = np.array(pool.map(blank_job, [(p, e, tank) for p in EVERY for e in (0.95, 1.05, 1.12)]))
            print("  tank %2.0f C | no memory %.1f %.1f (%.1f) | memory of coffees %.1f %.1f (%.1f)" % (
                tank, a[:, 0].mean(), a[:, 1].mean(), a[:, 1].max(), a[:, 2].mean(), a[:, 3].mean(), a[:, 3].max()))
