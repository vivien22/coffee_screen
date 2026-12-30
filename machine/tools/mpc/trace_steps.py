"""The boilers of plants_trace.py on the steps of the setpoint made after they were fitted (2026-12-30, hot, no water), then boilers fitted on these steps alone.

  python trace_steps.py
"""
from multiprocessing import Pool

import numpy as np

from data import DT, trace_record
from identify_trace import HOT, Piece, fit, rms, simulate
from plants_trace import NEW, OLD
import trace_loop
from trace_loop import IN_USE, SOFTER, again, gains_of

NAME = "trace_2026-12-30_132300"
FREE = ["C", "fh", "tau_h", "tau_p", "ks", "Cs"]


def steps():
    """The four pieces, from 40 s before each step to 280 s after it, and where the steps are"""
    r = trace_record(NAME)
    lines = [l.split(",") for l in open("records/%s.csv" % NAME) if l[0].isdigit()]
    at = [i for i in range(1, len(lines)) if lines[i][4] != lines[i - 1][4]]
    return r, at, [Piece("%s %d" % ("up" if k % 2 == 0 else "down", k // 2 + 1), r, i - 160, i + 1120, 0.1) for k, i in enumerate(at)]


def blind(job):
    name, p = job
    f = [fit([g], [], p, tries=1) for g in steps()[2]]
    return name, [rms(e) for q in f for e in q["errors"].values()], [q["start"][k][1] for q in f for k in q["start"]]


def fitted(job):
    label, du, train = job
    g = steps()[2]
    f = fit([g[i] for i in train], FREE, {**HOT, "C": 1300.0, "fh": 0.3, "tau_p": 10.0, "du": du}, tries=3)
    rest = [fit([g[i]], [], f["p"], tries=1) for i in range(4) if i not in train]
    return label, du, f, [rms(e) for q in rest for e in q["errors"].values()]


def follow(p, gains, r):
    """again() with the setpoint of the record at each step: the regulator of trace_loop.py has a constant one"""
    made = trace_loop.regulator

    def moving(g):
        c, sp = made(g), iter(r.extra["setpoint_c"])
        go = c.go

        def step(*a):
            c.sp = next(sp)
            return go(*a)
        c.go = step
        return c
    trace_loop.regulator = moving
    try:
        return again(p, gains, r)
    finally:
        trace_loop.regulator = made


if __name__ == "__main__":
    r, at, g = steps()
    boilers = {**OLD, **NEW}
    with Pool(6) as pool:
        print("Dynamics fixed, start fitted: rms C on up 1, down 1, up 2, down 2 (slow mass at the start, C from the block)")
        for name, e, slow in pool.imap(blind, boilers.items()):
            print("  %-22s %s  mean %.2f  (%s)" % (name, " ".join("%.2f" % x for x in e), np.sqrt(np.mean(np.square(e))), " ".join("%+.0f" % s for s in slow)))
        jobs = [("all four", float(du), (0, 1, 2, 3)) for du in (0, 2, 4, 6, 8, 10)] + [("series 1", 4.0, (0, 1)), ("series 2", 4.0, (2, 3)), ("ups", 4.0, (0, 2)), ("downs", 4.0, (1, 3))]
        print("Fitted on the steps")
        for label, du, f, e in pool.imap(fitted, jobs):
            print("  %-9s dead time %2.0f s cost %6.1f |" % (label, du, f["cost"]), " ".join("%s %.3g" % (k, f["p"][k]) for k in FREE), "| rms", " ".join("%.2f" % rms(x) for x in f["errors"].values()), "| unseen", " ".join("%.2f" % x for x in e))
    print("Computed again on the steps: overshoot of each, power sd over the last 200 s of each")
    y0 = np.interp(np.arange(len(r.duty)), r.t_obs, r.y)
    def line(T, U):
        n = len(r.duty)
        o = [((1 if k % 2 == 0 else -1) * (T[i:i + 1400] - (98 if k % 2 == 0 else 95))).max() for k, i in enumerate(at)]
        s = [1100 * U[i + 640:i + 1440][:(min(i + 1440, n) - i - 640) // 4 * 4].reshape(-1, 4).mean(1).std() for i in at]
        return " ".join("%.2f" % x for x in o) + " | " + " ".join("%.0f" % x for x in s)
    print("  measured              ", line(y0, r.duty))
    tried = {"present": IN_USE, "q 0.75": gains_of(SOFTER)}
    for n in ("no dead time", "dead time 4 s", "dead time 8.5 s"):
        for q in (1.3, 0.75, 0.4):
            tried["from %s, q %.2g" % (n, q)] = gains_of((n, 2.4e-5, q, 15.0))
    for n in ("no dead time", "dead time 8.5 s"):
        print("  on the boiler", n)
        for label, gains in tried.items():
            print("    %-30s" % label, line(*follow({**NEW[n], "eff": 0.95}, gains, r)))
