"""Fit of the boiler near its setpoint, on the trace of 2026-12-30 (4 Hz, 0.01 C) and on the records of 2026-11-17 and 2026-12-14.

The cold start is left out: no linear model gives it back together with the rest (README.md, "Identified again on a trace"). Every record is
cut into pieces of at most 320 s, each with its own temperature and slow mass at the start, and its own eff when water runs. All the pieces
are simulated at once, so a fit takes seconds.

  python identify_trace.py            the structures compared, the profiles, the validation
"""
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.optimize import least_squares

from data import DT, journal_record, runs, trace_record, tuning_record
from model import CP, FILTER_TAU
from plants import NOMINAL

REST_W = 62.5                    # measured on the trace, 900 to 1640 s
LOSS = REST_W / (95.0 - 21.0)
LIMITS = dict(C=(300, 3000), fh=(0.03, 0.9), tau_h=(1, 80), tau_p=(0.6, 40), du=(0, 15), te=(0, 20), dw=(0, 15), ks=(0, 60), Cs=(50, 5000))
TRAIN_WATER, UNSEEN_WATER = (196, 199, 204, 206, 208, 210), (197, 198, 207, 209, 211)
LONG = 1280                      # steps of a piece


class Piece:
    def __init__(self, name, r, a=0, b=None, sigma=0.3):
        b = min(b or len(r.duty), a + LONG, len(r.duty))
        k = (r.t_obs >= a) & (r.t_obs < b)
        self.name, self.duty, self.flow, self.sigma = name, r.duty[a:b], r.flow[a:b], sigma
        self.y = np.interp(np.arange(b - a), r.t_obs[k] - a, r.y[k])
        self.seen = np.zeros(b - a, bool)
        self.seen[r.t_obs[k] - a] = True
        self.Tin = r.extra.get("Tin", 21.2)
        self.water = self.flow.sum() * DT > 15
        self.T0 = self.y[:8].mean()


def pieces():
    """(training, unseen)"""
    r = trace_record()
    at = lambda s: int(np.searchsorted(r.extra["t"], s))
    trace = [Piece("rest %d" % s, r, at(s), at(s + 320), 0.1) for s in (680, 1000, 1320)]
    warm, coffee = Piece("warm up", r, at(1635), at(1870), 0.2), Piece("coffee #11", r, at(1865), at(2115), 0.2)
    last = Piece("rest 2121", r, at(2121.5), None, 0.1)
    ff, pid = runs(tuning_record("2026-11-17_ff_series")), runs(tuning_record("2026-11-17_pid_series"))
    log = lambda rs: [Piece(x.name, x) for x in rs]
    return trace + [warm] + log(ff) + [Piece("#%d" % n, journal_record(n)) for n in TRAIN_WATER], \
        [coffee, last] + log(pid) + [Piece("#%d" % n, journal_record(n)) for n in UNSEEN_WATER]


def shifted(x, steps, lag):
    """x (one row) after a dead time (steps, may be a fraction) and a first order lag (s), the first value held before the start"""
    n = np.arange(len(x))
    y = np.interp(n - steps, n, x) if steps > 0 else x
    if lag > 0.02:
        from scipy.signal import lfilter
        a = DT / (lag + DT)
        y = lfilter([a], [1, a - 1], y, zi=[(1 - a) * y[0]])[0]
    return y


def simulate(ps, group, start):
    """ps: a parameter set per row, group: the piece of each row, start: T, slow, eff per row. The probe, rows x steps"""
    n = max(len(g.duty) for g in group)
    u, w = np.zeros((n, len(ps))), np.zeros((n, len(ps)))
    cache = {}
    for j, (p, g) in enumerate(zip(ps, group)):
        key = (id(g), p["du"], p.get("te", 0.0), p["dw"])
        if key not in cache:
            cache[key] = shifted(g.duty, p["du"] / DT, p.get("te", 0.0)), shifted(g.flow, p["dw"] / DT, 0.0)
        u[:len(g.duty), j], w[:len(g.duty), j] = cache[key]
    v = {k: np.array([p[k] for p in ps]) for k in ("C", "fh", "tau_h", "tau_p", "ks", "Cs", "loss", "Troom", "P")}
    Tin = np.array([g.Tin for g in group])
    T, slow, eff = np.array(start).T
    Ch, Cb = v["C"] * v["fh"], v["C"] * (1 - v["fh"])
    g = Ch / v["tau_h"]
    Tb, Ts, Tp, Tf = T.copy(), T + slow, T.copy(), T.copy()
    Th = T + (v["loss"] * (T - v["Troom"]) - v["ks"] * slow) / g
    u, w = u * v["P"] * DT / Ch, w * CP * eff * DT / Cb
    ah, ab, al, a1, a2, ap, af = DT * g / Ch, DT * g / Cb, DT * v["loss"] / Cb, DT * v["ks"] / Cb, DT * v["ks"] / v["Cs"], DT / v["tau_p"], DT / FILTER_TAU
    out = np.empty((n, len(ps)))
    for i in range(n):
        q, z = Th - Tb, Tb - Ts
        Th = Th + u[i] - ah * q
        Tb = Tb + ab * q - w[i] * (Tb - Tin) - a1 * z - al * (Tb - v["Troom"])
        Ts = Ts + a2 * z
        Tp = Tp + ap * (Tb - Tp)
        Tf = Tf + af * (Tp - Tf)
        out[i] = Tf
    return out.T


def fit(group, free, base, tries=2, slow_sd=5.0, pinned=False):
    """Least squares on the pieces: `free` for all, T, slow and eff for each (pinned: T is the measured one, for a start at rest). Returns a dictionary."""
    m, n = len(free), len(group)
    x0 = np.r_[[base[k] for k in free], np.ravel([[g.T0, 0.0, 0.85] for g in group])]
    lo = np.r_[[LIMITS[k][0] for k in free], np.tile([20, -40, 0.3], n)]
    hi = np.r_[[LIMITS[k][1] for k in free], np.tile([120, 20, 1.6], n)]
    if pinned:
        lo[m::3], hi[m::3] = x0[m::3] - 0.05, x0[m::3] + 0.05
    step = np.r_[[max(0.01 * abs(base[k]), 0.02) for k in free], np.tile([0.05, 0.5, 0.01], n)]
    rows = [g.seen / g.sigma / np.sqrt(g.seen.sum()) * 10 for g in group]

    eff_sd = np.array([0.5 if g.water else 0.02 for g in group])

    def split(x):
        return {**base, **dict(zip(free, x[:m]))}, x[m:].reshape(n, 3)

    def score(Y, i):
        g = group[i]
        return np.where(g.seen, (Y[:len(g.duty)] - g.y) * rows[i], 0.0)

    def prior(s):
        return np.ravel(np.c_[s[:, 1] / slow_sd, (s[:, 2] - 0.9) / eff_sd])

    def residuals(x):
        p, s = split(x)
        Y = simulate([p] * n, group, s)
        return np.concatenate([score(Y[i], i) for i in range(n)] + [prior(s)])

    def jacobian(x):
        p, s = split(x)
        ps, gs, ss = [p] * n, list(group), list(s)
        signs = np.where(x[:m] + step[:m] > hi[:m], -1, 1) * step[:m]
        for k, name in enumerate(free):
            ps, gs, ss = ps + [{**p, name: x[k] + signs[k]}] * n, gs + list(group), ss + list(s)
        for c in range(3):
            ps, gs, ss = ps + [p] * n, gs + list(group), ss + [q + step[m + c] * np.eye(3)[c] for q in s]
        Y = simulate(ps, gs, ss)
        at = np.cumsum([0] + [len(g.duty) for g in group])
        J = np.zeros((at[-1] + 2 * n, len(x)))
        for i in range(n):
            r0 = score(Y[i], i)
            for k in range(m):
                J[at[i]:at[i + 1], k] = (score(Y[(k + 1) * n + i], i) - r0) / signs[k]
            for c in range(3):
                J[at[i]:at[i + 1], m + 3 * i + c] = (score(Y[(m + 1 + c) * n + i], i) - r0) / step[m + c]
            J[at[-1] + 2 * i, m + 3 * i + 1], J[at[-1] + 2 * i + 1, m + 3 * i + 2] = 1 / slow_sd, 1 / eff_sd[i]
        return J

    best = None
    for t in range(tries):
        x = x0.copy()
        if t:
            x[:m] *= np.exp(np.random.default_rng(t).normal(0, 0.5, m))
        s = least_squares(residuals, np.clip(x, lo + 1e-3, hi - 1e-3), jacobian, bounds=(lo, hi), x_scale=np.maximum(np.abs(x0), 1.0), max_nfev=60)
        if best is None or s.cost < best.cost:
            best = s
    p, s = split(best.x)
    Y = simulate([p] * n, group, s)
    errors = {g.name: (Y[i, :len(g.duty)] - g.y)[g.seen] for i, g in enumerate(group)}
    return dict(p={k: float(v) for k, v in p.items()}, cost=float(best.cost), start={g.name: q for g, q in zip(group, s)}, errors=errors, free=free)


def rms(e):
    return float(np.sqrt(np.mean(np.square(e))))


def summary(errors):
    """rms of the pieces by kind"""
    kinds = {"rest": lambda n: n.startswith("rest"), "trace, water": lambda n: n in ("warm up", "coffee #11"),
             "11-17": lambda n: "/" in n, "12-14": lambda n: n[0] == "#"}
    return {k: round(float(np.mean([rms(e) for n, e in errors.items() if f(n)])), 2) for k, f in kinds.items() if any(map(f, errors))}


HOT = {**NOMINAL, "loss": LOSS, "te": 0.0}
SHARED = ["C", "fh", "tau_h", "tau_p", "dw", "ks", "Cs"]
STRUCTURES = {
    "in use, nothing fitted": ([], {}),
    "same structure": (SHARED, {}),
    "+ dead time of the heat": (SHARED + ["du"], {"du": 2.0}),
    "+ lag of the heat": (SHARED + ["te"], {"te": 2.0}),
    "no slow mass": (["C", "fh", "tau_h", "tau_p", "dw"], {"ks": 0.0}),
    "no slow mass, + dead time": (["C", "fh", "tau_h", "tau_p", "dw", "du"], {"ks": 0.0, "du": 2.0}),
}
PROFILES = {"fh": (0.05, 0.2, 0.4, 0.6, 0.8), "Cs": (300, 600, 1200, 2500, 5000), "C": (1000, 1250, 1500, 1750, 2000, 2500), "du": (0, 2, 4, 6, 8, 10),
            "tau_p": (5, 8, 11, 14, 18)}
wet = lambda ps: [p for p in ps if not p.name.startswith("rest")]


def one(job):
    """title, free, fixed, "train" / "all" / the start of the names wanted / a seed (bootstrap: the pieces drawn again)"""
    title, free, fixed, which = job
    train, unseen = map(wet, pieces())
    group = train if which == "train" else train + unseen
    if isinstance(which, int):
        group = [group[i] for i in np.random.default_rng(which).integers(0, len(group), len(group))]
        for i, g in enumerate(group):
            g.name += "+%d" % i
    elif which not in ("train", "all"):
        group = [g for g in group if g.name.startswith(tuple(which.split("|")))]
    f = fit(group, free, {**HOT, **fixed}, tries=1 if isinstance(which, int) else 3)
    f["title"], f["which"], f["fixed"] = title, which, fixed
    f["unseen"] = fit(unseen, [], f["p"], tries=1) if which == "train" else None
    return f


def cold_fit(job):
    """The cold start alone (first 310 s of the trace), every mass at the same temperature at the start: another boiler than the hot one"""
    title, free, fixed, seconds = job
    r = trace_record()
    a = int(np.searchsorted(r.extra["t"], -9.0))
    f = fit([Piece("cold", r, a, a + int((seconds + 9) / DT), 0.3)], free, {**HOT, "ks": 3.0, "Cs": 600.0, **fixed}, tries=4, slow_sd=1.0, pinned=True)
    f["title"] = title
    return f


def show(f):
    p = f["p"]
    print("%-28s cost %6.0f" % (f["title"], f["cost"]), {k: round(p[k], 2) for k in f["free"]})
    if f.get("unseen"):
        print("      rms", summary(f["errors"]), "| unseen", summary(f["unseen"]["errors"]), flush=True)


if __name__ == "__main__":
    BOTH = {"same structure": [], "+ dead time": ["du"]}
    jobs = [(k, free, fixed, "train") for k, (free, fixed) in STRUCTURES.items()]
    jobs += [("%s, %s" % (k, n), SHARED + e, {"du": 2.0 * len(e)}, w) for k, e in BOTH.items()
             for n, w in (("every run", "all"), ("2026-11-17", "ff|pid"), ("2026-12-14", "#"), ("2026-12-30", "warm|coffee"))]
    profiles = [("%s = %g" % (k, v), [q for q in SHARED + ["du"] if q != k], {"du": 2.0, k: float(v)}, "all") for k, vs in PROFILES.items() for v in vs]
    draws = [(k, SHARED + e, {"du": 2.0 * len(e)}, seed) for k, e in BOTH.items() for seed in range(30)]
    with ProcessPoolExecutor(6) as ex:
        for f in ex.map(one, jobs):
            show(f)
            if f["unseen"]:
                e, q = {**f["errors"], **f["unseen"]["errors"]}, {**f["start"], **f["unseen"]["start"]}
                print("      ", " ".join("%s %.2f/%.1f(%.2f)" % (n, rms(e[n]), np.abs(e[n]).max(), q[n][2]) for n in e))
        print("Profiles (every run, dead time free): cost, the others")
        for f in ex.map(one, profiles):
            show(f)
        out = {}
        for f in ex.map(one, draws):
            out.setdefault(f["title"], []).append([f["p"][k] for k in f["free"]])
        for k, v in out.items():
            print("Pieces drawn again, %s: 10 / 50 / 90 %%" % k, {n: tuple(np.round(q, 2).tolist()) for n, q in zip(SHARED + ["du"], np.percentile(v, (10, 50, 90), axis=0).T)})
        print("The cold start alone")
        c = ["C", "fh", "tau_h", "tau_p", "ks", "Cs"]
        for f in ex.map(cold_fit, [("the boiler in use", [], NOMINAL, 310), ("same structure, 310 s", c, {}, 310), ("+ dead time, 310 s", c + ["du"], {"du": 3.0}, 310),
                                   ("same, first 80 s", c[:4], {"ks": 0.0}, 80), ("+ dead time, first 80 s", c[:4] + ["du"], {"ks": 0.0, "du": 3.0}, 80),
                                   ("the hot one, no dead time", [], dict(C=1428.0, fh=0.16, tau_h=14.9, tau_p=8.9, ks=3.9, Cs=2174.0), 310)]):
            show(f)
            print("      rms %.2f max %.2f" % (rms(f["errors"]["cold"]), np.abs(f["errors"]["cold"]).max()))
