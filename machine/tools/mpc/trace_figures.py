"""The two figures of "Identified again on a trace" in README.md: trace_fit.png and trace_rest.png (python trace_figures.py [folder])"""
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from scipy.signal import welch

from data import DT, trace_record
from identify_trace import Piece, fit, pieces
from plants import NOMINAL
from plants_trace import COLD, NEW
from trace_loop import FROM, IN_USE, SOFTER, again, gains_of, prepare, session

BOILERS = (("in use", NOMINAL, "tab:red"), ("no dead time", NEW["no dead time"], "tab:blue"), ("dead time 8.5 s", NEW["dead time 8.5 s"], "tab:green"))


def fits(path):
    r = trace_record()
    a = int(np.searchsorted(r.extra["t"], -9.0))
    train, unseen = pieces()
    shown = [("Cold start", Piece("cold", r, a, a + int(319 / DT))), ("Warm up (fitted)", next(g for g in train if g.name == "warm up")),
             ("Coffee #11 (not fitted)", next(g for g in unseen if g.name == "coffee #11")), ("Blank shot #207 (not fitted)", next(g for g in unseen if g.name == "#207"))]
    fig, ax = plt.subplots(2, 4, figsize=(20, 8), sharex="col")
    for k, (title, g) in enumerate(shown):
        t = np.arange(len(g.duty)) * DT - (9 if k == 0 else 0)
        ax[0, k].plot(t, g.y, "k", lw=2, label="measured")
        for name, p, colour in BOILERS + ((("fitted on this cold start", COLD, "tab:orange"),) if k == 0 else ()):
            e = fit([g], [], p, tries=1, slow_sd=1.0 if k == 0 else 5.0, pinned=k == 0)["errors"][g.name]
            ax[0, k].plot(t[g.seen], g.y[g.seen] + e, colour, lw=1, label=name)
            ax[1, k].plot(t[g.seen], e, colour, lw=1)
        ax[0, k].set_title(title); ax[0, k].grid(); ax[1, k].grid(); ax[1, k].set_xlabel("s")
        ax[0, k].legend(fontsize=8)
    ax[0, 0].set_ylabel("probe, C"); ax[1, 0].set_ylabel("model - measured, C")
    fig.tight_layout()
    fig.savefig(path, dpi=60)


def rest(path):
    r = trace_record()
    t = r.extra["t"]
    a, b = np.searchsorted(t, (780, 1640))
    _, p, noises, eff = prepare(("no dead time", NEW["no dead time"]))
    s = int((780 - FROM) / DT)
    T, U, _, _ = session(p, IN_USE, noises, eff, 0)
    T0, U0, _, _ = session(p, IN_USE, noises, eff, 0, noise=False)
    T2, U2 = again({**p, "eff": eff[0], "eff2": eff[1]}, gains_of(SOFTER))
    rows = (("measured", r.y[a:b], r.duty[a:b], "k"), ("simulated, disturbances of the trace fitted", T[s:s + b - a], U[s:s + b - a], "tab:blue"),
            ("simulated, no disturbance", T0[s:s + b - a], U0[s:s + b - a], "tab:red"), ("the measure computed again, q 0.75", T2[a:b], U2[a:b], "tab:green"))
    fig, ax = plt.subplots(1, 3, figsize=(20, 5))
    for name, y, u, colour in rows:
        P = 1100 * u[:len(u) // 4 * 4].reshape(-1, 4).mean(1)
        x = 780 + np.arange(len(P))
        ax[0].plot(x[:300], P[:300], colour, lw=1, label=name)
        ax[1].plot(780 + np.arange(1200) * DT, y[:1200], colour, lw=1)
        if name != "simulated, no disturbance":
            f, S = welch(P, 1.0, nperseg=256)
            ax[2].semilogx(1 / f[1:], np.sqrt(S[1:]), colour, label=name)
    ax[0].set_ylabel("power, W (mean of 1 s)"); ax[1].set_ylabel("probe, C"); ax[2].set_ylabel("power, W/sqrt(Hz)")
    ax[0].set_xlabel("s after the switch-on"); ax[1].set_xlabel("s after the switch-on"); ax[2].set_xlabel("period, s")
    ax[0].legend(fontsize=8); ax[2].legend(fontsize=8)
    for q in ax:
        q.grid()
    fig.tight_layout()
    fig.savefig(path, dpi=60)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    fits(os.path.join(out, "trace_fit.png"))
    rest(os.path.join(out, "trace_rest.png"))
