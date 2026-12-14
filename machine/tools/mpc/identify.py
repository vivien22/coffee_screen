"""Least squares fit of the model (model.py) on records (data.py): open loop, inputs = the duty and the net flow measured."""
import numpy as np
from scipy.optimize import least_squares

from data import DT
from model import DEFAULT, simulate

BOUNDS = dict(C=(400, 3000), fh=(0.03, 0.9), tau_h=(1.5, 60), tau_p=(0.6, 40), du=(0, 15), dw=(0, 12), eff=(0.3, 1.3), split=(0, 1),
              loss=(0.05, 4), Cs=(50, 6000), ks=(0, 60), Tin=(8, 30))
SLOW_BOUNDS = (-15, 3)                    # Ts - Tb at the start, unless the record says otherwise


def balance(p, T, slow=0.0):
    """The state of a boiler held at T, the slow mass `slow` away from the block: the element gives what the losses and the slow mass
    take. A free element start fits better but gives impossible states (an element colder than the block while it heats)."""
    q = p["loss"] * (T - p["Troom"]) - p["ks"] * slow
    return [T + q * p["tau_h"] / (p["C"] * p["fh"]), T, T + slow, T, T]


def fit(records, free, fixed=None, per=(), start=None, slow=True, tries=1, seed=0):
    """free: shared parameters; per: parameters of each record. The temperature and the slow mass at the start of each
    record are free too; the element starts at the balance, or with everything at the same temperature when cold."""
    base = {**DEFAULT, **(fixed or {})}
    x0, lo, hi, index = [], [], [], []

    def add(value, low, high):
        x0.append(min(max(value, low + 1e-6), high - 1e-6)); lo.append(low); hi.append(high)
        return len(x0) - 1

    for k in free:
        add((start or {}).get(k, base[k]), *BOUNDS[k])
    # what does not move stays out of x: the solver cuts every step at the nearest bound, so a narrow interval stops it early
    for r in records:
        little = r.flow.sum() * DT < 15           # a start of 1 s: eff would only absorb the errors of the rest of the model
        cold = r.y[0] < 40
        where = {} if little else {k: add((start or {}).get(k, base[k]), *BOUNDS[k]) for k in per}
        where["T"] = add(21.0 if cold else r.y[0], 8 if cold else r.y[0] - 5, 35 if cold else r.y[0] + 5)
        if slow and not cold:
            where["slow"] = add(-1.0, *r.extra.get("slow", SLOW_BOUNDS))
        index.append(where)

    def unpack(x, i):
        o = {k: x[n] for k, n in index[i].items()}
        T, ds = o.pop("T"), o.pop("slow", 0.0)
        p = {**base, **dict(zip(free, x)), **o}
        p["Tin"] = records[i].extra.get("Tin", p["Tin"])
        return p, [T] * 5 if records[i].y[0] < 40 else balance(p, T, ds)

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
        s = least_squares(residuals, x, bounds=(lo, hi), x_scale=np.maximum((hi - lo) / 10, 1e-3), max_nfev=200, loss="linear")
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
