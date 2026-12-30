"""The boilers of plants_trace.py on two records made after they were fitted: a flush, a warm up, the coffee #12. Nothing of the dynamics is fitted.

  python trace_unseen.py predict      what the boilers say, before the comparison: the probe at the start, the power and the flow are all they get
  python trace_unseen.py              against the measures, the rest, and the present gains against q 0.75
"""
import sys

import numpy as np

from data import DT, Record, trace_record
from identify_trace import Piece, fit, rms, simulate
from plants_trace import NEW, OLD
from trace_loop import IN_USE, SOFTER, again, gains_of, line, prepare, spectrum

BOILERS = {"in use": OLD["in use"], "no dead time": NEW["no dead time"], "dead time 8.5 s": NEW["dead time 8.5 s"]}
A, B = "trace_2026-12-30_122739", "trace_2026-12-30_123356"
# record, start of the piece, water from, to, end of the piece (ms), and which eff of the first trace predicts it (0 warm up, 1 coffee #11)
EVENTS = {"flush": (A, 3141000, 3155950, 3165700, 3460000, 0), "warm up": (A, 3585000, 3599700, 3615450, 3644443, 0),
          "coffee #12": (B, 166000, 180950, 232700, 384444, 1)}
SP = 95.0


def part(name, begin, end):
    r = trace_record(name)
    ms = r.extra["ms"]
    a, b = np.searchsorted(ms, (begin, end))
    k = (r.t_obs >= a) & (r.t_obs < b)
    extra = {key: v[a:b] if isinstance(v, np.ndarray) else v for key, v in r.extra.items()}
    return Record(name, r.duty[a:b], r.flow[a:b], r.t_obs[k] - a, r.y[k], r.sigma, extra)


def marks(y, begin, end):
    """drop, highest after the lowest - setpoint, seconds from the end of the water to be back within 1 C"""
    k = int(begin / DT)
    low = k + int(np.argmin(y[k:]))
    again_ = np.flatnonzero(y[low:] > SP - 1.0)
    return SP - y[low], y[low:].max() - SP, (low + again_[0]) * DT - end if len(again_) else np.inf


def rest(r):
    P = 1100 * r.duty[:len(r.duty) // 4 * 4].reshape(-1, 4).mean(1)
    blocks = P[:len(P) // 50 * 50].reshape(-1, 50).mean(1)
    y = np.interp(np.arange(len(r.duty)), r.t_obs, r.y)
    stored = 1500 * (y[-40:].mean() - y[:40].mean()) / (len(y) * DT)
    s = spectrum(np.r_[np.full(int(100 / DT) + 1, y[0]), y], np.r_[np.zeros(int(100 / DT) + 1), r.duty])
    print("  %4.0f s: %.1f W +- %.1f (heat stored, 1500 J/K: %+.1f W), power sd %.1f W, probe %.2f C mean, sd %.2f, 60-20 s %.0f %%, mean period %.0f s" % (
        len(y) * DT, P.mean(), blocks.std(ddof=1) / np.sqrt(len(blocks)), stored, P.std(), y.mean(), y.std(), s[1], s[4]))


if __name__ == "__main__":
    only = sys.argv[1:] == ["predict"]
    effs = {n: prepare((n, p))[3] for n, p in BOILERS.items()}
    print("%-12s %-16s %5s | rms, worst | drop, over, back" % ("", "", "eff"))
    for title, (name, a, w0, w1, b, which) in EVENTS.items():
        r = part(name, a, b)
        g = Piece(title, r, sigma=0.2)
        at = ((w0 - a) / 1000, (w1 - a) / 1000)
        if not only:
            print("%-12s %-16s %5s | %s | %s" % (title, "measured", "", " " * 15, line(marks(g.y, *at))))
        for n, p in BOILERS.items():
            eff = effs[n][which]
            y = simulate([p], [g], [(g.T0, 0.0, eff)])[0]
            e = (y - g.y)[g.seen]
            print("%-12s %-16s %5.2f | %s | %s" % (title, n, eff, " " * 15 if only else line((rms(e), np.abs(e).max())), line(marks(y, *at))))
            if not only:
                f = fit([g], [], p, tries=1)
                T, slow, eff = f["start"][title]
                y = simulate([p], [g], [(T, slow, eff)])[0]
                e = f["errors"][title]
                print("%-12s %-16s %5.2f | %s | %s  start %+.1f C, slow mass %+.1f C" % ("", "  start and eff fitted", eff, line((rms(e), np.abs(e).max())), line(marks(y, *at)), T - g.T0, slow))
    if only:
        sys.exit()
    print("Rest (measured)")
    for title, a, b in (("before the flush", 2810000, 3155000), ("after the flush, from the end of the water", 3166000, 3599000), ("the same from 60 s after it", 3226000, 3599000),
                        ("the same from 120 s after it", 3286000, 3599000)):
        print(" " + title)
        rest(part(A, a, b))
    print("Computed again: drop, over, back | power sd of the rest before the flush")
    for title, name, a, b in (("flush", A, 2810000, 3585000), ("coffee #12", B, 23194, 384444)):
        r = part(name, a, b)
        y0 = np.interp(np.arange(len(r.duty)), r.t_obs, r.y)
        i = int((EVENTS[title][1] - a) / 1000 / DT)
        at = [(q - EVENTS[title][1]) / 1000 for q in EVENTS[title][2:4]]
        sd = lambda u: 1100 * u[240:i][:(i - 240) // 4 * 4].reshape(-1, 4).mean(1).std()
        print("%-12s %-18s %s | %.0f W" % (title, "measured", line(marks(y0[i:], *at)), sd(r.duty)))
        for label, gains in (("present", IN_USE), ("q 0.75", gains_of(SOFTER))):
            for n, p in BOILERS.items():
                T, U = again({**p, "eff": effs[n][EVENTS[title][5]]}, gains, r)
                print("%-12s %-18s %s | %.0f W" % ("", label + ", " + n, line(marks(T[i:], *at)), sd(U)))
