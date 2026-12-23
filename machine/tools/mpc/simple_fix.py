"""What the smallest changes of the current regulator give, against the LQG: the integral held while the water runs, the heat of the
feedforward cut a few seconds before the end of the water (the machine knows its target). Same boilers for all."""
import numpy as np

from compare import SP, SECONDS, flow_end, flow_of
from control import DT, CurrentPid, ModelControl
from loop import run, score
from plants import AFTER_HEATUP, NOMINAL, OTHERS

MPC = dict(r=2.4e-05, q_disturbance=1.3)           # tuned by compare.py


def cut(flow, seconds):
    out = flow.copy()
    out[max(0, int((flow_end(flow) - seconds) / DT)):] = 0
    return out


CASES = {
    "current": (lambda: CurrentPid(SP), None),
    "current, cut 6 s": (lambda: CurrentPid(SP), 6),
    "integral held": (lambda: CurrentPid(SP, integral_band=2.0), None),
    "integral held, ff 0.85": (lambda: CurrentPid(SP, ff=0.85, integral_band=2.0), None),
    "integral held, cut 3 s": (lambda: CurrentPid(SP, integral_band=2.0), 3),
    "integral held, cut 6 s": (lambda: CurrentPid(SP, integral_band=2.0), 6),
    "integral held, cut 9 s": (lambda: CurrentPid(SP, integral_band=2.0), 9),
    "LQG": (lambda: ModelControl(SP, NOMINAL, **MPC), None),
    "LQG, cut 3 s": (lambda: ModelControl(SP, NOMINAL, **MPC), 3),
    "LQG, cut 6 s": (lambda: ModelControl(SP, NOMINAL, **MPC), 6),
}

if __name__ == "__main__":
    spread = [{**p, "eff": e, "Tin": t} for p in [NOMINAL, *OTHERS.values()] for e in (0.70, 0.85, 1.0) for t in (16.0, 22.0)]
    groups = {"7 coffees, nominal boiler": ([NOMINAL], (198, 189, 190, 191, 192, 193, 194), 0.0),
              "3 blank shots, nominal boiler": ([NOMINAL], (196, 197, 204), 0.0),
              "7 coffees x 24 boilers": (spread, (198, 189, 190, 191, 192, 193, 194), 0.0),
              "the same right after the heat-up": (spread, (198, 189, 190, 191, 192, 193, 194), AFTER_HEATUP)}
    for title, (plants, numbers, slow) in groups.items():
        print("\n" + title)
        for name, (make, early) in CASES.items():
            rows = []
            for p in plants:
                for n in numbers:
                    f = flow_of(n)
                    T, _, _ = run(p, make(), f, SP, seconds=SECONDS, preview=None if early is None else cut(f, early), noise=0.02,
                                  slow=slow)
                    rows.append(score(T, SP, flow_end(f)))
            a = np.array(rows)
            print("  %-23s drop %.1f (%.1f) | overshoot %.1f (%.1f) | back %3.0f s, never %d/%d" % (
                name, a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 1].max(), np.median(a[:, 2]), np.isinf(a[:, 2]).sum(), len(a)))
    print("\nCold start from 21 C: time to stay within 1 C, overshoot")
    for name in ("current", "integral held", "LQG"):
        out = []
        for p in (NOMINAL, *OTHERS.values()):
            T, _, _ = run({**p, "Troom": 21.0}, CASES[name][0](), np.zeros(1), 21.0, cold=True, seconds=900)
            out.append("%3.0f s +%.1f" % ((np.flatnonzero(np.abs(T - SP) > 1.0)[-1] + 1) * DT, max(0, T.max() - SP)))
        print("  %-23s" % name, " | ".join(out))
