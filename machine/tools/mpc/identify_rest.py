"""The rest of the trace of 2026-12-30 (680 to 1640 s) with its disturbances: for a boiler, a Kalman filter whose noises are fitted by maximum
likelihood. A least squares fit in open loop is wrong there: the power answers to the disturbances, it is not independent of them.
The noises: a white power on the block (W/sqrt(Hz)), eddies = a temperature the probe sees and the block does not have (standard deviation of a
first order noise in C, its time constant and the one of a second lag in s), a random walk of the unknown power (W/sqrt(s)), the white noise of the measure (C, after the filter).
With eddies of the first order or white, the boilers with a slow probe need so much power on the block that the simulated loop moves 3 to 5 times
more than the machine.

  python identify_rest.py            the boilers of plants_trace.py, then the profiles
"""
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.linalg import solve_discrete_are
from scipy.optimize import minimize
from scipy.signal import lfilter

from data import DT, trace_record
from identify_trace import LIMITS, shifted
from model import FILTER_TAU
from plants_trace import HOT, NEW, OLD

FROM, TO, SETTLE = 680, 1640, 240           # s, s, steps the filter needs before its errors count


def rest():
    r = trace_record()
    a, b = np.searchsorted(r.extra["t"], (FROM, TO))
    return r.duty, r.y[a:b], a, b            # no step is missing before 1915 s: r.y is on the grid


def innovations(p, noises, data):
    """The errors of the prediction one step ahead, their variance"""
    duty, y, a, b = data
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g, ks = Ch / p["tau_h"], p["ks"]
    power, eddy, tau, lag, walk, measure = noises
    A = np.zeros((8, 8))                     # element, block, slow mass, probe, its filter, unknown power, eddies, the same after their lag
    A[0, :2] = -g / Ch, g / Ch
    A[1, [0, 1, 2, 5]] = g / Cb, -(g + p["loss"] + ks) / Cb, ks / Cb, 1 / Cb
    A[2, 1:3] = ks / p["Cs"], -ks / p["Cs"]
    A[3, [1, 3]] = 1 / p["tau_p"], -1 / p["tau_p"]
    A[4, [3, 4, 7]] = 1 / FILTER_TAU, -1 / FILTER_TAU, 1 / FILTER_TAU
    A[6, 6] = -1 / tau
    A[7, 6:] = 1 / lag, -1 / lag
    F, B = np.eye(8) + DT * A, np.array([DT * p["P"] / Ch] + [0] * 7)
    W = np.diag([1e-10, DT * (power / Cb) ** 2, 1e-10, 1e-10, 1e-12, DT * walk ** 2, 2 * DT / tau * eddy ** 2, 1e-12])
    H, V = np.eye(8)[4:5], np.array([[measure ** 2]])
    M = solve_discrete_are(F.T, H.T, W, V)
    S = (H @ M @ H.T + V)[0, 0]
    K = F @ M[:, 4] / S
    u = shifted(duty, p["du"] / DT, 0.0)[a:b] - p["loss"] * (95.0 - p["Troom"]) / p["P"]
    w, Q = np.linalg.eig(F - np.outer(K, H[0]))
    Qi = np.linalg.inv(Q)
    into = np.outer(u, Qi @ B) + np.outer(y - 95.0, Qi @ K)
    x4 = sum(Q[4, i] * lfilter([0, 1], [1, -w[i]], into[:, i]) for i in range(8)).real
    return (y - 95.0 - x4)[SETTLE:], S


def likeliest(job):
    """name, boiler, what is fitted besides the noises -> name, minus the log likelihood, boiler, noises, autocorrelation of the innovations"""
    name, p, free = job
    data = rest()
    lo = np.array([LIMITS[k][0] for k in free] + [-12.0, -12.0, 0.5, -0.5, -12.0, -12.0])
    hi = np.array([LIMITS[k][1] for k in free] + [8.0, 2.0, 5.0, 3.0, 5.0, 0.0])

    def cost(x):
        x = np.clip(x, lo + 1e-6, hi - 1e-6)
        try:
            e, S = innovations({**p, **dict(zip(free, x))}, np.exp(x[len(free):]), data)
        except (ValueError, np.linalg.LinAlgError):
            return 1e9
        v = 0.5 * np.sum(e ** 2 / S + np.log(S))
        return v if np.isfinite(v) else 1e9

    best = min((minimize(cost, [*[max(p[k], 0.5) for k in free], *s], method="Nelder-Mead",
                         options=dict(maxfev=5000, xatol=1e-3, fatol=1e-2, adaptive=True)) for s in ((3, -2, 2.5, 0.8, 0, -5.7), (0, -1.5, 3, 1, 0.5, -5.7), (4, -4, 1, 0.5, -2, -5.7))), key=lambda o: o.fun)
    x = np.clip(best.x, lo, hi)
    q, noises = {**p, **dict(zip(free, map(float, x)))}, tuple(map(float, np.exp(x[len(free):])))
    e, _ = innovations(q, noises, data)
    return name, best.fun, q, noises, [np.mean(e[i:] * e[:-i]) / np.mean(e * e) for i in (1, 2, 4, 20, 40)]


if __name__ == "__main__":
    jobs = [(n, p, []) for n, p in {**OLD, **NEW}.items()] + [("the power without effect", {**NEW["no dead time"], "P": 1e-3}, [])]
    start = {**HOT, "C": 1500.0, "fh": 0.1, "tau_h": 10.0, "tau_p": 9.0, "ks": 6.0, "Cs": 2300.0, "du": 0.0}
    for k, values, others in (("du", (0, 1, 2, 4, 6, 8, 10), ["C", "tau_h", "tau_p"]), ("C", (800, 1000, 1400, 1750, 2500), ["tau_h", "tau_p", "du"]),
                              ("tau_p", (2, 5, 9, 14), ["C", "tau_h", "du"])):
        jobs += [("%s = %g" % (k, v), {**start, k: float(v)}, others) for v in values]
    with ProcessPoolExecutor(6) as ex:
        for name, v, q, noises, acf in ex.map(likeliest, jobs):
            print("%-26s -log L %.1f" % (name, v), "power %.0f W/rtHz, eddies %.3f C %.1f s %.1f s, walk %.2f, measure %.4f" % noises,
                  "autocorrelation", np.round(acf, 2), {k: round(q[k], 1) for k in ("C", "tau_h", "tau_p", "du")}, flush=True)
