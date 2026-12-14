"""Current regulator / PID set again / light MPC, in simulation, on the flows measured. Tuned on the coffee #198 alone, tested elsewhere."""
import itertools

import numpy as np
from scipy.optimize import minimize

from control import DT, CurrentPid, ModelControl
from data import journal_curve
from loop import run, score
from plants import NOMINAL, OTHERS

SP = 95.0
SECONDS = 300


def flow_of(number):
    c = journal_curve(number)
    return np.repeat(np.maximum(c["in_ml"] - c["out_ml"], 0) / 0.5, 2)


def flow_end(flow):
    return (np.flatnonzero(flow > 0.3)[-1] + 1) * DT


def cost(make):
    """The tuning set, the same for every controller: coffee #198 with three strengths of the water, blank #196, the cold start"""
    total = 0.0
    for eff, n in ((0.70, 198), (0.85, 198), (1.0, 198), (0.85, 196)):
        T, _, U = run({**NOMINAL, "eff": eff}, make(), flow_of(n), SP, seconds=SECONDS, noise=0.02)
        total += np.mean((T - SP) ** 2) + 2 * np.mean(np.maximum(T - SP, 0) ** 2) + 2 * np.mean(np.abs(np.diff(U)))
    T, _, U = run({**NOMINAL, "Troom": 21.0}, make(), np.zeros(1), 21.0, cold=True, seconds=500, noise=0.02)
    late = T[int(90 / DT):] - SP
    return total + np.mean(np.minimum(np.abs(late), 10) ** 2) + 2 * np.mean(np.maximum(late, 0) ** 2)


def tune():
    pid = min((minimize(lambda v: cost(lambda: CurrentPid(SP, *np.exp(v[:3]), ff=np.exp(v[3]))), np.log(s), method="Nelder-Mead",
                        options=dict(maxiter=160)) for s in ((40, .3, 500, 1.0), (30, .1, 1000, .8), (80, .1, 1500, .8))), key=lambda s: s.fun)
    mpc = min((minimize(lambda v: cost(lambda: ModelControl(SP, NOMINAL, r=np.exp(v[0]), q_disturbance=np.exp(v[1]))), np.log(s),
                        method="Nelder-Mead", options=dict(maxiter=50)) for s in ((3e-6, 2.0), (1e-4, 5.0))), key=lambda s: s.fun)
    print("cost: current %.2f, PID set again %.2f, MPC %.2f" % (cost(lambda: CurrentPid(SP)), pid.fun, mpc.fun))
    return np.exp(pid.x), np.exp(mpc.x)


def table(title, makers, plants, flows, previews=None, wait=0.0):
    print("\n" + title)
    for name, make in makers.items():
        rows = []
        for p, f in itertools.product(plants, flows):
            late = np.concatenate([np.zeros(int(wait / DT)), f])          # the pump starts `wait` seconds after the push
            T, B, U = run(p, make(), late, SP, seconds=SECONDS, preview=previews(late) if previews else None, noise=0.02)
            rows.append(score(T, SP, flow_end(late)) + (SP - B.min(), max(0, B[np.argmin(B):].max() - SP)))
        a = np.array(rows)
        never = int(np.isinf(a[:, 2]).sum())
        print("  %-14s drop %.1f (worst %.1f) | overshoot %.1f (worst %.1f) | back in 0.5 C %3.0f s (%d/%d never) | block: drop %.1f over %.1f"
              % (name, a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 1].max(), np.median(a[:, 2]), never, len(a), a[:, 3].mean(),
                 a[:, 4].mean()))


if __name__ == "__main__":
    pid, mpc = tune()
    print("PID set again: Kp %.1f Ki %.3f Kd %.0f ff %.2f" % tuple(pid), "| MPC r %.2g q_d %.2g" % tuple(mpc))
    makers = {"current": lambda: CurrentPid(SP),
              "PID set again": lambda: CurrentPid(SP, pid[0], pid[1], pid[2], ff=pid[3]),
              "MPC": lambda: ModelControl(SP, NOMINAL, r=mpc[0], q_disturbance=mpc[1])}
    coffee, others = [flow_of(198)], [flow_of(n) for n in (189, 190, 191, 192, 193, 194)]
    blank = [flow_of(196), flow_of(197)]
    table("Coffee #198, nominal boiler (the tuning case)", makers, [NOMINAL], coffee)
    table("Six other coffees #189-#194, nominal boiler", makers, [NOMINAL], others)
    table("Blank shots, nominal boiler", makers, [NOMINAL], blank)
    spread = [{**p, "eff": e, "Tin": t} for p in [NOMINAL, *OTHERS.values()] for e in (0.70, 0.85, 1.0) for t in (16.0, 22.0)]
    table("Robustness: 7 coffees x 4 boilers x eff 0.70/0.85/1.0 x inlet 16/22 C", makers, spread, coffee + others)
    wrong = [{**NOMINAL, k: NOMINAL[k] * s} for k in ("C", "tau_h", "tau_p", "du", "dw", "P") for s in (0.7, 1.3)]
    table("Robustness: one parameter of the boiler off by 30 %, 7 coffees", makers, wrong, coffee + others)
    print("\nAnticipation, 7 coffees, nominal boiler (the flow known from the profile)")
    two = {k: makers[k] for k in ("current", "MPC")}

    def early(start, stop):
        """from the push: the flow of `start` s later if it is larger; 0 from `stop` s before the end of the water"""
        def f(flow):
            ahead = np.concatenate([flow[int(start / DT):], np.zeros(int(start / DT))])
            out = np.maximum(flow, ahead)
            out[max(0, int((flow_end(flow) - stop) / DT)):] = 0
            return out
        return f
    for start, stop, wait in ((2, 0, 0), (0, 3, 0), (0, 6, 0), (0, 9, 0), (2, 6, 0), (4, 0, 3), (4, 6, 3), (6, 6, 5), (11, 6, 10)):
        table("heats %d s ahead, cuts %d s before the end, pump delayed by %d s" % (start, stop, wait), two, [NOMINAL], coffee + others,
              early(start, stop), wait)
    print("\nCold start from 21 C (probe), time to stay within 1 C of the setpoint and overshoot")
    for bname, p in {"nominal": NOMINAL, **OTHERS}.items():
        for name, make in makers.items():
            T, _, _ = run({**p, "Troom": 21.0}, make(), np.zeros(1), 21.0, cold=True, seconds=900)
            out = np.flatnonzero(np.abs(T - SP) > 1.0)
            print("  %-15s %-14s reaches 94 C at %3.0f s, stays after %3.0f s, max +%.1f C" % (bname, name, np.argmax(T > 94) * DT, out[-1] * DT, T.max() - SP))
