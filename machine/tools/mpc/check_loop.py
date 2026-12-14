"""Step 2: the simulated current regulator against the curves measured (cold starts, blank shots, coffee), and the figure of the comparison."""
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

from control import DT, CurrentPid, ModelControl
from data import COLD_START, joined_record, journal_record
from loop import run
from plants import AFTER_HEATUP, NOMINAL
from simple_fix import MPC, SECONDS, cut, flow_of


class LateStart(CurrentPid):
    """#195: the heater was off during the first 4.5 s of the record"""
    calls = 0

    def __call__(self, *a):
        self.calls += 1
        return 0.0 if self.calls <= 18 else super().__call__(*a)


# eff: 0.85 = a typical run; the shots have the value fitted on the curve itself (the strength of the water is not measured)
CASES = ((195, 0.85), (COLD_START, 0.85), (196, 0.84), (197, 0.97), (204, 0.95), (203, 1.06), (198, 0.89))
fig, ax = plt.subplots(2, len(CASES), figsize=(5 * len(CASES), 8), sharex="col")
for k, (n, eff) in enumerate(CASES):
    r = joined_record(n, "#%d-#%d" % (n[0], n[-1])) if isinstance(n, tuple) else journal_record(n)
    cold = r.y[0] < 40
    p = {**NOMINAL, "eff": eff, "Tin": r.extra.get("Tin", NOMINAL["Tin"])}
    T0 = r.y[:3].mean()
    T, _, U = run(p, (LateStart if n == 195 else CurrentPid)(95.0), r.flow, 21.0 if n == 195 else T0, cold=cold,
                  slow=AFTER_HEATUP if n == 203 else 0.0)
    e = T[r.t_obs] - r.y
    print("%s rms %.2f max %.2f | lowest %.1f (measured %.1f) | highest after %.1f (%.1f) | heat %.1f kJ (%.1f)" % (
        r.name, np.sqrt(np.mean(e ** 2)), np.abs(e).max(), T.min() - 5, r.y.min() - 5, T[T.argmin():].max() - 5, r.y[r.y.argmin():].max() - 5,
        U.sum() * DT * 1.1, r.duty.sum() * DT * 1.1))
    t = np.arange(len(T)) * DT
    ax[0, k].plot(r.t_obs * DT, r.y - 5, "k", label="measured")
    ax[0, k].plot(t, T - 5, "r", label="simulated")
    ax[1, k].plot(t, r.duty * 100, "k", lw=0.8)
    ax[1, k].plot(t, U * 100, "r")
    ax[0, k].set_title("%s, current regulator" % r.name)
    ax[0, k].grid(); ax[1, k].grid()
ax[0, 0].set_ylabel("displayed, C"); ax[1, 0].set_ylabel("heat, %"); ax[0, 0].legend()
fig.tight_layout()
out = sys.argv[1] if len(sys.argv) > 1 else "."
fig.savefig(os.path.join(out, "closed_loop_check.png"), dpi=60)

f = flow_of(198)
fig, ax = plt.subplots(2, 1, figsize=(10, 8), sharex=True)
for name, make, early in (("current", lambda: CurrentPid(95.0), None), ("current, heat cut 6 s before the end", lambda: CurrentPid(95.0), 6),
                          ("MPC", lambda: ModelControl(95.0, NOMINAL, **MPC), None),
                          ("MPC, cut 6 s", lambda: ModelControl(95.0, NOMINAL, **MPC), 6)):
    T, _, U = run(NOMINAL, make(), f, 95.0, seconds=SECONDS, preview=None if early is None else cut(f, early))
    t = np.arange(len(T)) * DT
    ax[0].plot(t, T - 5, label=name); ax[1].plot(t, U * 100)
ax[0].set_title("Simulation on the flow of the coffee #198"); ax[0].legend(); ax[0].set_ylabel("displayed, C"); ax[1].set_ylabel("heat, %")
ax[1].set_xlabel("s"); ax[0].grid(); ax[1].grid()
fig.tight_layout()
fig.savefig(os.path.join(out, "comparison_coffee.png"), dpi=70)
