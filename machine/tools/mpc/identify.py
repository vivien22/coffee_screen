"""Least squares fit of the model (model.py) on records (data.py): open loop, inputs = the duty and the net flow measured."""
import numpy as np
from scipy.optimize import least_squares

from data import DT
from model import DEFAULT, simulate

BOUNDS = dict(C=(400, 3000), fh=(0.03, 0.9), tau_h=(1.5, 60), tau_p=(0.6, 40), du=(0, 15), dw=(0, 12), eff=(0.3, 1.3), split=(0, 1),
              loss=(0.05, 4), Cs=(50, 6000), ks=(0, 60), Tin=(8, 30))
STATE_BOUNDS = ((-25, 60), (-40, 20))     # Th - Tb and Ts - Tb at the start


def fit(records, free, fixed=None, per=(), start=None, slow=True, tries=1, seed=0):
    """free: shared parameters; per: parameters of each record. The start of each record is free too (block, element, slow mass)."""
    base = {**DEFAULT, **(fixed or {})}
    x0, lo, hi = [], [], []

    def add(value, low, high):
        x0.append(min(max(value, low + 1e-6), high - 1e-6)); lo.append(low); hi.append(high)

    for k in free:
        add((start or {}).get(k, base[k]), *BOUNDS[k])
    for r in records:
        little = r.flow.sum() * DT < 15           # a start of 1 s: eff would only absorb the errors of the rest of the model
        for k in per:
            v = (start or {}).get(k, base[k])
            add(v, *((v - 1e-3, v + 1e-3) if little else BOUNDS[k]))
        cold = r.y[0] < 40
        add(21.0 if cold else r.y[0], 8 if cold else r.y[0] - 5, 35 if cold else r.y[0] + 5)
        add(0.0, *((-1, 1) if cold else STATE_BOUNDS[0]))
        add(0.0, *((-1, 1) if cold or not slow else STATE_BOUNDS[1]))
    size = len(per) + 3

    def unpack(x, i):
        o = x[len(free) + i * size:len(free) + (i + 1) * size]
        p = {**base, **dict(zip(free, x)), **dict(zip(per, o))}
        T, dh, ds = o[len(per):]
        return p, [T + dh, T, T + ds, T, T]

    def error(x, i):
        r = records[i]
        p, s = unpack(x, i)
        return simulate(p, r.duty, r.flow, s, DT)[r.t_obs] - r.y

    def residuals(x):
        return np.concatenate([np.clip(error(x, i), -50, 50) / r.sigma / np.sqrt(len(r.y)) * 10 for i, r in enumerate(records)])

    rng = np.random.default_rng(seed)
    best = None
    lo, hi, x0 = map(np.array, (lo, hi, x0))
    for t in range(tries):
        x = x0.copy()
        if t:
            m = len(free)
            x[:m] = np.clip(x[:m] * np.exp(rng.normal(0, 0.6, m)) + (x[:m] == 0) * rng.uniform(0, 0.5, m) * hi[:m], lo[:m] + 1e-6, hi[:m] - 1e-6)
        s = least_squares(residuals, x, bounds=(lo, hi), x_scale=np.maximum((hi - lo) / 10, 1e-3), max_nfev=60, loss="linear")
        if best is None or s.cost < best.cost:
            best = s
    out = []
    for i in range(len(records)):
        e = error(best.x, i)
        out.append((unpack(best.x, i), float(np.sqrt(np.mean(e ** 2))), float(np.max(np.abs(e)))))
    try:
        cov = np.linalg.inv(best.jac.T @ best.jac) * 2 * best.cost / max(1, len(best.fun) - len(best.x))
        sd = dict(zip(free, np.sqrt(np.diag(cov))[:len(free)]))
    except np.linalg.LinAlgError:
        sd = {}
    return dict(zip(free, best.x[:len(free)])), sd, out, best.cost
