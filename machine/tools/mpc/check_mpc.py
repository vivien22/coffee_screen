"""The records made with the LQG in the firmware (from #205) against the same shots made with the PID, the model alone (measured heat and
flow) and the simulated loop. Prints the tables of "Measured with the LQG" in README.md and writes measured_*.png."""
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from scipy.optimize import minimize_scalar

from data import journal_curve, journal_record
from identify import balance
from functools import partial

from machine_loop import Pid, Water, run
from machine_loop import mpc as firmware_mpc
from model import simulate
from plants import NOMINAL, OTHERS

DT, SP = 0.25, 95.0
PID_BLANKS, MPC_BLANKS, COLD = (196, 197, 203, 204), (206, 207, 208, 210, 211), 205
PID_COFFEE, MPC_COFFEES = 198, (209,)


def mpc_of(n):
    """The regulator the machine had for the record n: 4fe860d up to #209, 7f26d2d after"""
    return partial(firmware_mpc, share=n > 209)


def water_end(c):
    on = np.flatnonzero(c["pump_pct"] > 0)
    return c["t_s"][on[-1]]


def seen_flow(r):
    """The flow the regulator was given: 0 as soon as the pump stops (ExtractionController::inflowMlPerSec()). The journal goes on counting
    the water of the stop (about 3 ml)."""
    if "curve" not in r.extra:            # several curves end to end: 1 s of pump each
        return r.flow
    c = r.extra["curve"]
    flow = r.flow.copy()
    flow[int(round(water_end(c) / DT)):] = 0.0
    return flow


def fit_eff(p, r, slow):
    """The model alone: measured heat and flow, only eff is fitted. Returns eff, rms, the error (simulated - measured)"""
    q = {**p, "Tin": r.extra["Tin"]}

    def error(eff):
        return simulate({**q, "eff": eff}, r.duty, r.flow, balance(q, r.y[:3].mean(), slow), DT)[r.t_obs] - r.y
    eff = minimize_scalar(lambda e: np.mean(error(e) ** 2), bounds=(0.4, 1.5), method="bounded").x
    e = error(eff)
    return eff, np.sqrt(np.mean(e ** 2)), e


def measured(n):
    c = journal_curve(n)
    T, t, end = c["temp_c"], c["t_s"], water_end(c)
    low = int(np.argmin(T))
    out = np.flatnonzero(np.abs(T - 90) > 0.5)
    back = "%.0f s" % (t[out[-1] + 1] - end) if out[-1] + 1 < len(T) else "not in the curve"
    heat = c["heat_pct"]
    after = heat[t > end].sum() * 0.5 * 11 / 1000
    return dict(start=T[0], low=T[low], high=T[low:].max(), last=T[-1], at60=T[t == 60][0], back=back, end=end,
                net=(c["in_ml"] - c["out_ml"]).sum(), kj=heat.sum() * 0.5 * 11 / 1000, after=after,
                during=heat[(t > 10) & (t <= 23)].mean(), zero=t[np.flatnonzero((t > end) & (heat < 50))[0]] - end)


def replay(r, n):
    """The regulator of the firmware on what was measured (no cut): the duty it should have asked. The observer is given heat_pct, the
    real time of the relay is not recorded."""
    t = (np.arange(len(r.duty)) + 1) * DT
    T = np.interp(t, (r.t_obs + 1) * DT, r.y)
    c, flow = mpc_of(n)(), seen_flow(r)
    c.start(T[0], NOMINAL["loss"] * (T[0] - NOMINAL["Troom"]) / NOMINAL["P"])
    c.smooth = 0.0
    return np.array([c.go(T[i], flow[i], r.duty[max(i - 1, 0)]) for i in range(len(t))])


if __name__ == "__main__":
    print("Measured")
    for n in PID_BLANKS + MPC_BLANKS + (PID_COFFEE,) + MPC_COFFEES:
        print("  #%d %s" % (n, "LQG" if n > 204 else "PID"), {k: v if isinstance(v, str) else round(float(v), 1) for k, v in measured(n).items()})
    print("Model alone: eff, rms, worst, error at the end")
    effs = {}
    for n in PID_BLANKS + MPC_BLANKS + (PID_COFFEE,) + MPC_COFFEES:
        r = journal_record(n)
        for name, p in (("nominal", NOMINAL), *OTHERS.items()):
            for slow in ((0.0, -10.0, -20.0) if name == "nominal" else (0.0,)):
                eff, rms, e = fit_eff(p, r, slow)
                if name == "nominal":
                    effs[n, slow] = eff
                print("  #%d %-15s slow %3.0f: eff %.2f rms %.2f worst %.2f end %+.1f" % (n, name, slow, eff, rms, np.abs(e).max(), e[-1]))
    print("Simulated loop (nominal boiler, eff of the record)")
    fig, ax = plt.subplots(2, len(MPC_BLANKS), figsize=(6 * len(MPC_BLANKS), 7), sharex=True)
    for k, n in enumerate(MPC_BLANKS):
        r, c = journal_record(n), journal_curve(n)
        t = np.arange(480) * DT
        ax[0, k].plot(c["t_s"], c["temp_c"], "k", label="measured")
        ax[1, k].plot(c["t_s"], c["heat_pct"], "k")
        again = replay(r, n)
        ax[1, k].plot(t, again * 100, "C1--", label="regulator replayed on the measures")
        print("  #%d replayed on the measures, heat asked - recorded: rms %.0f %%, worst %.0f %%" % (
            n, 100 * np.sqrt(np.mean((again - r.duty) ** 2)), 100 * np.abs(again - r.duty).max()))
        for name, make, cut, color in (("LQG, end predicted", mpc_of(n), "predicted", "C0"), ("LQG, no cut", mpc_of(n), None, "C3"), ("PID", Pid, None, "0.6")):
            p = {**NOMINAL, "eff": effs[n, 0.0], "Tin": r.extra["Tin"]}
            T, U, _ = run(p, make(), Water.of_curve(n), T0=r.y[0], seconds=300, cut=cut)
            low = int(T[:480].argmin())
            print("  #%d %-18s low %.1f high in 120 s %.1f, later %.1f, at 120 s %.1f, heat %.1f kJ" % (
                n, name, T.min() - 5, T[low:480].max() - 5, T[low:].max() - 5, T[479] - 5, U[:480].sum() * DT * 1.1))
            ax[0, k].plot(t, T[:480] - 5, color, label="simulated " + name)
            ax[1, k].plot(t, U[:480] * 100, color)
        for a in ax[:, k]:
            a.axvline(water_end(c), color="b", ls=":"); a.grid()
        ax[0, k].set_title("#%d, blank shot, eff %.2f" % (n, effs[n, 0.0]))
    ax[0, 0].legend(); ax[1, 0].legend(); ax[0, 0].set_ylabel("displayed, C"); ax[1, 0].set_ylabel("heat, %")
    fig.tight_layout(); fig.savefig("measured_blank.png", dpi=70)

    numbers = (PID_COFFEE,) + MPC_COFFEES
    fig, ax = plt.subplots(2, len(numbers), figsize=(7 * len(numbers), 7), sharex=True, sharey="row")
    for k, n in enumerate(numbers):
        r, c = journal_record(n), journal_curve(n)
        ax[0, k].plot(c["t_s"], c["temp_c"], "k", label="measured")
        ax[1, k].plot(c["t_s"], c["heat_pct"], "k", label="measured")
        if n > 204:
            again = replay(r, n)
            ax[1, k].plot(np.arange(480) * DT, again * 100, "C1--", label="regulator replayed on the measures, no cut")
            t, end = c["t_s"], water_end(c)
            late = np.flatnonzero((c["heat_pct"] >= 5) & (t <= end))[-1]
            print("  #%d heat off %.1f s before the end of the water; replayed without the cut: %.0f %% over these seconds" % (
                n, end - t[late], 100 * again[int(t[late] / DT):int(end / DT)].mean()))
        p = {**NOMINAL, "eff": effs[n, 0.0], "Tin": r.extra["Tin"]}
        for name, make, cut, color in (("LQG, end predicted", mpc_of(n), "predicted", "C0"), ("LQG, no cut", mpc_of(n), None, "C3"), ("PID", Pid, None, "0.6")):
            T, U, _ = run(p, make(), Water.of_curve(n), T0=r.y[0], seconds=300, cut=cut)
            low, out = int(T.argmin()), np.flatnonzero(np.abs(T - SP) > 0.5)
            print("  #%d %-18s low %.1f high %.1f, at 120 s %.1f, back %.0f s after the water, heat %.1f kJ (%.1f)" % (
                n, name, T.min() - 5, T[low:].max() - 5, T[479] - 5, (out[-1] + 1) * DT - water_end(c), U[:480].sum() * DT * 1.1,
                r.duty.sum() * DT * 1.1))
            ax[0, k].plot(np.arange(480) * DT, T[:480] - 5, color, label="simulated " + name)
            ax[1, k].plot(np.arange(480) * DT, U[:480] * 100, color)
        for a in ax[:, k]:
            a.axvline(water_end(c), color="b", ls=":"); a.grid()
        ax[0, k].set_title("#%d, coffee, %s, eff %.2f" % (n, "LQG" if n > 204 else "PID", effs[n, 0.0]))
    ax[0, -1].legend(); ax[1, -1].legend(); ax[0, 0].set_ylabel("displayed, C"); ax[1, 0].set_ylabel("heat, %")
    fig.tight_layout(); fig.savefig("measured_coffee.png", dpi=70)

    r, c = journal_record(COLD), journal_curve(COLD)
    fig, ax = plt.subplots(2, 1, figsize=(9, 7), sharex=True)
    ax[0].plot(c["t_s"], c["temp_c"], "k", label="measured"); ax[1].plot(c["t_s"], c["heat_pct"], "k")
    for other, start in ((195, 21.0), (200, None)):          # the same error on the cold starts made with the PID
        o = journal_record(other)
        e = simulate(NOMINAL, o.duty, o.flow, [start or o.y[0]] * 5, DT)[o.t_obs] - o.y
        print("  #%d model alone rms %.2f worst %.2f" % (other, np.sqrt(np.mean(e ** 2)), np.abs(e).max()))
    for name, p in (("nominal", NOMINAL), *OTHERS.items()):
        T = simulate(p, r.duty, r.flow, [r.y[0]] * 5, DT)
        e = T[r.t_obs] - r.y
        L, U, _ = run(p, mpc_of(COLD)(), T0=r.y[0], cold=True, seconds=600, allowed=lambda t: t >= 1.0)
        out = np.flatnonzero(np.abs(L - SP) > 1)
        print("  #205 %-15s model alone rms %.2f worst %.2f end %+.1f | loop: at 120 s %.1f (measured %.1f), in 1 C at %.0f s, high %.1f, heat %.1f kJ (%.1f)" % (
            name, np.sqrt(np.mean(e ** 2)), np.abs(e).max(), e[-1], L[479] - 5, c["temp_c"][-1], (out[-1] + 1) * DT, L.max() - 5,
            U[:480].sum() * DT * 1.1, r.duty.sum() * DT * 1.1))
        if name == "nominal":
            ax[0].plot(np.arange(480) * DT, T - 5, "C2", label="model with the measured heat")
            ax[0].plot(np.arange(480) * DT, L[:480] - 5, "C3", label="simulated loop"); ax[1].plot(np.arange(480) * DT, U[:480] * 100, "C3")
    ax[0].set_title("#205, heat-up from 35 C"); ax[0].legend(); ax[0].set_ylabel("displayed, C"); ax[1].set_ylabel("heat, %")
    for a in ax:
        a.grid()
    fig.tight_layout(); fig.savefig("measured_cold.png", dpi=70)
