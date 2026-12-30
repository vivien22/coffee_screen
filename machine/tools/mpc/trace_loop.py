"""The closed loop on the boilers of plants_trace.py, against the trace of 2026-12-30: 960 s of rest, the warm up and the coffee #11 with their
measured flows, the disturbances of identify_rest.py; then the cold start, the margins, and other gains. Simulation, but for the line "machine".

  python trace_loop.py replay        the observer of the firmware over the trace, against what the machine said of it
  python trace_loop.py check         the gains in use: does the simulation give back what the machine did?
  python trace_loop.py grid          other models and other weights
  python trace_loop.py final         a few of them on everything
  python trace_loop.py header FILE   the BoilerModel.h of the proposal (never the one of the firmware)
"""
import sys
from concurrent.futures import ProcessPoolExecutor

import numpy as np
from scipy.signal import lfilter, welch

from control import DT, FirmwareControl
from data import trace_record
from identify_rest import likeliest
from identify_trace import fit, pieces, rms
from model import CP, FILTER_TAU
from plants import NOMINAL
from plants_trace import COLD, NEW, OLD
from simple_fix import MPC

H, N, WINDOW, SP = 0.05, 5, 20, 95.0
FROM, TO = 680.0, 2110.0
IN_USE = dict(p=NOMINAL, **MPC)
EVENTS = {"warm up": (1644.0, 1659.0, 1876.0), "coffee": (1878.0, 1909.0, 2110.0)}


def regulator(gains):
    g = dict(gains)
    return FirmwareControl(SP, g.pop("p"), **g)


def session(p, gains, noises, eff, seed=0, noise=True):
    """The trace from 680 s, closed loop. eff: of the warm up and of the coffee. Returns the probe, the power applied (0..1), the changes of the relay"""
    x = trace_record().extra
    a, b = np.searchsorted(x["t"], (FROM, TO))
    flow, heat = np.where(x["known"], x["flow_ml_s"], 0.0)[a:b], x["heat_water"][a:b]
    take = np.where(x["t"][a:b] < 1800, eff[0], eff[1]) * CP
    n = b - a
    rng = np.random.default_rng(seed)
    power, eddies, tau, lag, walk, _ = noises if noise else (0.0, 0.0, 1.0, 1.0, 0.0, 0.0)
    push = (power / np.sqrt(H) * rng.normal(size=n * N)).tolist()
    a_ = np.exp(-DT / tau)
    eddy = lfilter([1.0], [1.0, -a_], eddies * np.sqrt(1 - a_ ** 2) * rng.normal(size=n))
    eddy = lfilter([0.0, DT / lag], [1.0, DT / lag - 1.0], eddy).tolist()
    drift = np.cumsum(walk * np.sqrt(DT) * rng.normal(size=n)).tolist()
    read = ((0.011 if noise else 0.0) * rng.normal(size=n)).tolist()        # 0.003 C after the filter
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    hold = p["loss"] * (SP - p["Troom"])
    Th, Tb, Ts, Tp, y = SP + hold / g, SP, SP, SP, SP
    c = regulator(gains)
    c.start(SP, hold / p["P"])
    if not noise:                                                          # something to answer to
        Tb += 0.3
    relay = [hold / p["P"]] * (int(round(p["du"] / H)) + 1)
    late = int(round(p["dw"] / DT))
    T, U, B, changes, on_steps, last = np.empty(n), np.empty(n), np.empty(n), 0, 0, False
    kh, kb, ks = H / Ch, H / Cb, p["ks"]
    for i in range(n):
        y += (Tp + eddy[i] + read[i] - y) * DT / (FILTER_TAU + DT)
        duty = c.go(y, flow[i], on_steps / N, bool(heat[i]))
        w = flow[i - late] * take[i - late] if i >= late else 0.0
        on_steps = 0
        for k in range(i * N, i * N + N):
            on = min(max((duty - (k % WINDOW) * H) / H, 0.0), 1.0)          # part of these 50 ms
            changes += (on > 0) != last
            last = on > 0
            on_steps += on
            relay.append(on)
            q, z = (Th - Tb) * g, ks * (Tb - Ts)
            Th += kh * (p["P"] * relay.pop(0) - q)
            Tb += kb * (q - w * (Tb - p["Tin"]) - z - p["loss"] * (Tb - p["Troom"]) + push[k] + drift[i])
            Ts += H * z / (p["Cs"] or 1.0)
            Tp += H / p["tau_p"] * (Tb - Tp)
        T[i], U[i], B[i] = y, on_steps / N, Tb
    return T, U, B, changes


def judge(T, U):
    """Rest: sd of the power (mean of 1 s) and of the probe; then for each water: drop, highest after, seconds to be back within 1 C"""
    t = FROM + np.arange(len(T)) * DT
    rest = (t > 780) & (t < 1640)
    P = 1100 * U[rest][:rest.sum() // 4 * 4].reshape(-1, 4).mean(1)
    out = [P.std(), T[rest].std()]
    for begin, end, stop in EVENTS.values():
        k = (t >= begin) & (t < stop)
        y, s = T[k], t[k]
        low = int(np.argmin(y))
        again = np.flatnonzero(y[low:] > SP - 1.0)
        out += [SP - y[low], y[low:].max() - SP, s[low + again[0]] - end if len(again) else np.inf]
    return out


def spectrum(T, U):
    """Share (%) of the variance of the power at rest per band of periods: over 60 s, 60-20 s, 20-10 s, under 10 s; its main period (s)"""
    t = FROM + np.arange(len(T)) * DT
    P = U[(t > 780) & (t < 1640)]
    P = P[:len(P) // 4 * 4].reshape(-1, 4).mean(1)
    f, S = welch(P, 1.0, nperseg=256)
    bands = [S[(f > a) & (f <= b)].sum() for a, b in ((0, 1 / 60), (1 / 60, 1 / 20), (1 / 20, 1 / 10), (1 / 10, 1))]
    return [100 * b / S[1:].sum() for b in bands] + [1 / (np.sum(f[1:] * S[1:]) / S[1:].sum())]


NAMES = ("power sd W", "probe sd C", "warm: drop", "over", "back s", "coffee: drop", "over", "back s", "relay /min", "power % >60 s", "60-20", "20-10", "<10", "mean period s", "block sd C")


def again(p, gains, r=None):
    """The measure computed again with other gains: the trace + what the boiler p says of the difference of power. The disturbances and the
    defects of the model stay those of the machine. Returns the probe and the power asked (no relay window) from -9 s to the end.
    r: another record, already running: the observer starts from its probe and its d."""
    running, r = r is not None, r or trace_record()
    x = r.extra
    n = len(r.duty)
    y0 = np.interp(np.arange(n), r.t_obs, r.y)
    # the relay lets through what was asked in the second before: the mean of a window, else its 0 and 1 would stay in the difference
    was = np.convolve(r.duty, np.ones(4) / 4, "full")[:n]
    w = np.where(x["t"] < 1800, p["eff"], p["eff2"]) * CP * r.flow if "eff2" in p else p["eff"] * CP * r.flow
    late = int(round(p["dw"] / DT))
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    Th = Tb = Ts = Tp = Tf = 0.0
    queue = [0.0] * (int(round(p["du"] / DT)) + 1)
    c = regulator(gains)
    T, U, u, sent = np.empty(n), np.empty(n), 0.0, [0.0] * 4
    if running:
        c.start(y0[0], 0.0)
        c.d = x["d_w"][0]
    for i in range(n):
        y = y0[i] + Tf
        u = c.go(y, r.flow[i], sent[-1], bool(x["heat_water"][i]))
        if not running and x["t"][i] < 0:                                                  # the heat was not allowed yet
            u = 0.0
        T[i], U[i] = y, u
        sent = sent[1:] + [u]
        queue.append(sum(sent) / 4 - (was[i + 1] if i + 1 < n else was[i]))
        q, z = (Th - Tb) * g, p["ks"] * (Tb - Ts)
        water = w[i - late] if i >= late else 0.0
        Th += DT * (p["P"] * queue.pop(0) - q) / Ch
        Tb += DT * (q - z - (water + p["loss"]) * Tb) / Cb
        Ts += DT * z / (p["Cs"] or 1.0)
        Tp += DT * (Tb - Tp) / p["tau_p"]
        Tf += DT * (Tp - Tf) / FILTER_TAU
    return T, U


def judge_again(T, U):
    """judge() on the part from 680 s, then the cold start: highest before 400 s, when it enters 1 C for good (before 1600 s)"""
    t = trace_record().extra["t"]
    a, b = np.searchsorted(t, (FROM, TO))
    cold = T[(t >= 0) & (t < 1600)]
    out = np.flatnonzero(np.abs(cold - SP) > 1.0)
    early = T[(t >= 0) & (t < 400)]
    top = int(np.argmax(early))
    return judge(T[a:b], U[a:b]) + [early.max() - SP, early[top:].min() - SP, (out[-1] + 1) * DT]


AGAIN = ("power sd W", "probe sd C", "warm: drop", "over", "back s", "coffee: drop", "over", "back s", "cold: over", "then", "in 1 C s")


def cold_start(gains, seconds=400, p=COLD, T0=32.4):
    """The boiler of the cold start alone, no noise, no relay window: highest - setpoint, when it enters 1 C for good"""
    c = regulator(gains)
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    Th = Tb = Ts = Tp = y = T0
    us, T, u = [0.0] * (int(round(p["du"] / DT)) + 1), [], 0.0
    for _ in range(int(seconds / DT)):
        y += (Tp - y) * DT / (FILTER_TAU + DT)
        u = c.go(y, 0.0, u)
        us = us[1:] + [u]
        for _ in range(N):
            q, z = (Th - Tb) * g, p["ks"] * (Tb - Ts)
            Th += H * (p["P"] * us[0] - q) / Ch
            Tb += H * (q - z - p["loss"] * (Tb - p["Troom"])) / Cb
            Ts += H * z / p["Cs"]
            Tp += H / p["tau_p"] * (Tb - Tp)
        T.append(y)
    T = np.array(T)
    out = np.flatnonzero(np.abs(T - SP) > 1.0)
    return T.max() - SP, (out[-1] + 1) * DT


def margins(p, gains, relay_s=0.375):
    """The loop cut at the input of the boiler, without water: gain margins (up, down), delay margin (s), phase margin (degrees), highest |S|.
    relay_s: the mean delay of the relay window."""
    c = regulator(gains)
    n = 5 + c.nu                                      # element, block, probe, filter, unknown power, duties (W) on their way
    F, By = np.zeros((n, n)), np.zeros(n)
    into, C, Bu = c.Ad.copy(), np.zeros(n), np.zeros(n)
    # one step of the observer, as linear maps of (state, probe); the duty of the last step is already in the queue (or is the input)
    X, Xy, Xu = np.zeros((4, n)), np.zeros(4), np.zeros(4)
    X[:, :4] = into
    X[1, 4] = DT / c.Cb
    if c.nu:
        X[0, 5] = DT / c.Ch
    else:
        Xu[0] = DT / c.Ch
    e, ey, eu = -X[3].copy(), 1.0, -Xu[3]
    X, Xy, Xu = X + np.outer(c.L[:4], e), Xy + c.L[:4] * ey, Xu + c.L[:4] * eu
    d, dy, du = np.eye(n)[4] + c.L[4] * e, c.L[4] * ey, c.L[4] * eu
    queue = [np.eye(n)[5 + k] for k in range(c.nu)] + [None]             # None: the input u
    Z, Zy, Zu = X.copy(), Xy.copy(), Xu.copy()
    for k in range(1, c.nu + 1):
        Z, Zy, Zu = c.Ad @ Z, c.Ad @ Zy, c.Ad @ Zu
        Z[1] += DT / c.Cb * d; Zy[1] += DT / c.Cb * dy; Zu[1] += DT / c.Cb * du
        if queue[k] is None:
            Zu[0] += DT / c.Ch
        else:
            Z[0] += DT / c.Ch * queue[k]
    F[:4], By[:4], Bu[:4] = X, Xy, Xu
    F[4], By[4], Bu[4] = d, dy, du
    for k in range(c.nu):
        if queue[k + 1] is None:
            Bu[5 + k] = 1.0
        else:
            F[5 + k] = queue[k + 1]
    k0 = 1 + c.K[0] / c.g
    C, Dy, Du = -k0 * d - c.K @ Z, -k0 * dy - c.K @ Zy, -k0 * du - c.K @ Zu
    # u(k) = C s(k) + Dy y(k) + Du u(k-1), s(k+1) = F s(k) + By y(k) + Bu u(k-1)
    w = np.geomspace(1e-3, 6.0, 1500)
    z = np.exp(1j * w * DT)
    s = 1j * w
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    slow = p["ks"] * p["Cs"] * s / (p["Cs"] * s + p["ks"]) if p["ks"] else 0.0
    heat = 1 / (1 + Ch / g * s)                          # element to block
    G = heat / (Cb * s + p["loss"] + slow + Ch * s * heat) / (1 + p["tau_p"] * s) / (1 + FILTER_TAU * s)
    G = G * np.exp(-s * (p["du"] + relay_s))
    I = np.eye(n)
    R = np.empty(len(z), complex)
    for i, zi in enumerate(z):
        inv = np.linalg.solve(zi * I - F, np.array([By, Bu / zi]).T)
        R[i] = (C @ inv[:, 0] + Dy) / (1 - (C @ inv[:, 1] + Du / zi))
    L = -R * G
    phase = np.unwrap(np.angle(L))
    phase -= 2 * np.pi * np.round((phase[0] + np.pi / 2) / (2 * np.pi))
    cross = np.flatnonzero(np.diff(np.sign(np.sin(phase))) * (np.cos(phase[:-1]) < 0))
    gains_ = 1 / np.abs(L[cross])
    at = np.flatnonzero(np.diff(np.sign(np.abs(L) - 1)))
    pm = [(np.mod(phase[i], 2 * np.pi) - np.pi) if np.mod(phase[i], 2 * np.pi) >= np.pi else np.mod(phase[i], 2 * np.pi) + np.pi for i in at]
    delay = min([m / w[i] for m, i in zip(pm, at)], default=np.inf)
    up = min([v for v in gains_ if v > 1], default=np.inf)
    return up, delay, np.degrees(min(pm, default=np.inf)), np.abs(1 / (1 + L)).max(), w[at[-1]] if len(at) else 0.0


def prepare(job):
    """name, boiler -> the noises of the rest, eff of the warm up and of the coffee"""
    name, p = job
    train, unseen = pieces()
    group = [g for g in train + unseen if g.name in ("warm up", "coffee #11")]
    f = fit(group, [], p, tries=1)
    return name, p, likeliest((name, p, []))[3], (float(f["start"]["warm up"][2]), float(f["start"]["coffee #11"][2]))


def one(job):
    key, p, gains, noises, eff, seed = job
    T, U, B, changes = session(p, gains, noises, eff, seed)
    return key, judge(T, U) + [changes / (TO - FROM) * 60] + spectrum(T, U) + [B[400:3840].std()]


def waters(job):
    """machine_loop.py (7 coffees with the end predicted, 3 blank shots without) for one boiler: drop, overshoot, time back within 0.5 C"""
    from loop import score
    from machine_loop import BLANKS, COFFEES, Water, run
    key, p = job
    out = {}
    for kind, numbers, cut in (("coffees", COFFEES, "predicted"), ("blank shots", BLANKS, None)):
        out[kind] = []
        for n in numbers:
            w = Water.of_curve(n)
            for eff in (0.85, 1.0, 1.12):
                out[kind].append(score(run({**p, "eff": eff}, regulator(gains_of(key)), w, cut=cut)[0], SP, w.stop))
    return out


def replay():
    x = trace_record().extra
    duty, n, c = trace_record().duty, len(x["t"]), regulator(IN_USE)
    a = np.empty((n, 3))
    for i in range(n):
        asked = c.go(x["probe_c"][i], x["flow_ml_s"][i] if x["known"][i] else 0.0, duty[i], bool(x["heat_water"][i]), bool(x["cooldown"][i]))
        a[i] = asked, c.d, c.m
    e = a - np.array([x["asked"], x["d_w"], x["m_w_per_ml_s"]]).T
    for title, begin, end in (("0 to 30 s", 0, 30), ("30 to 1915 s", 30, 1915), ("the 3 min after the first gap", 1918, 2100), ("after the second", 2125, 9999)):
        k = x["known"] & (x["t"] >= begin) & (x["t"] < end)
        print("%-30s asked rms %.4f, d rms %.2f max %.2f W, m max %.2f" % (title, rms(e[k, 0]), rms(e[k, 1]), np.abs(e[k, 1]).max(), np.abs(e[k, 2]).max()))


def machine():
    x = trace_record()
    a, b = np.searchsorted(x.extra["t"], (FROM, TO))
    T, U = np.interp(np.arange(a, b), x.t_obs, x.y), x.duty[a:b]
    return judge(T, U) + [np.nan] + spectrum(T, U) + [np.nan]


WITHOUT_SLOW = {k: {**NEW[k], "eff": 0.95} for k in ("no dead time", "dead time 4 s", "dead time 8.5 s")}
MODELS = {"in use": NOMINAL, "in use, losses and eff": {**NOMINAL, "loss": NEW["no dead time"]["loss"], "eff": 0.95}, **WITHOUT_SLOW}
SOFTER = ("in use", 2.4e-5, 0.75, 15.0)         # the trial that costs nothing here: the boiler in use, a slower unknown power
TESTED = ("in use", "old, all runs", "no dead time", "dead time 4 s", "dead time 8.5 s", "light, dead time", "2026-12-30 alone", "from the rest")
COLDS = {"cold boiler": COLD, "no dead time": NEW["no dead time"]}


def grid():
    for m in MODELS:
        for r in (8e-6, 2.4e-5, 7e-5, 2e-4):
            for q in (0.4, 0.75, 1.3, 2.5):
                for power in (5.0, 15.0, 50.0):
                    yield m, r, q, power


def gains_of(key):
    m, r, q, power = key
    return dict(p=MODELS[m], r=r, q_disturbance=q, q_power=power)


def weigh(job):
    """One set of gains on every boiler: mean and worst of judge_again(), worst margins"""
    key, ready = job
    a = np.array([judge_again(*again({**p, "eff": e[0], "eff2": e[1]}, gains_of(key))) for _, p, _, e in ready])
    c = np.array([judge_again(*again(p, gains_of(key)))[-3:] for p in COLDS.values()])
    m = np.array([margins(p, gains_of(key)) for _, p, _, _ in ready])
    return key, a, c, m


def line(v):
    return " ".join("%7.2f" % x if abs(x) < 10 else "%7.1f" % x for x in v)


if __name__ == "__main__":
    what = sys.argv[1] if len(sys.argv) > 1 else "check"
    if what == "replay":
        replay()
        sys.exit()
    with ProcessPoolExecutor(6) as ex:
        ready = list(ex.map(prepare, {**OLD, **NEW}.items()))
        if what == "check":
            print("%-22s" % "", " ".join(NAMES))
            print("%-22s" % "machine (measured)", line(machine()))
            seeds = range(6)
            got = {}
            for k, v in ex.map(one, [(n, p, IN_USE, z, e, s) for n, p, z, e in ready for s in seeds]):
                got.setdefault(k, []).append(v)
            for n, p, z, e in ready:
                quiet = judge(*session(p, IN_USE, z, e, noise=False)[:2])
                print("%-22s" % n, line(np.mean(got[n], 0)), "| min..max of the power sd %.0f..%.0f" % (np.min(got[n], 0)[0], np.max(got[n], 0)[0]),
                      "| without noise", line(quiet), "| eff %.2f %.2f" % e)
            print("Margins, gains in use: gain up, delay s, phase, highest |S|, bandwidth rad/s")
            for n, p, _, _ in ready:
                print("%-22s" % n, line(margins(p, IN_USE)))
            print("The measure computed again, gains in use:", " ".join(AGAIN))
            for n, p, _, e in ready:
                print("%-22s" % n, line(judge_again(*again({**p, "eff": e[0], "eff2": e[1]}, IN_USE))))
            print("Cold start (boiler COLD): %+.1f C, within 1 C at %.0f s" % cold_start(IN_USE))
        if what == "grid":
            ready = [q for q in ready if q[0] in TESTED]
            rows = []
            for key, a, c, m in ex.map(weigh, [(k, ready) for k in grid()], chunksize=4):
                rows.append((key, [a[:, 0].mean(), a[:, 0].max(), a[:, 1].mean(), a[:, 2].max(), a[:, 3].mean(), a[:, 3].max(), a[:, 4].mean(), a[:, 5].max(),
                                   a[:, 6].mean(), a[:, 6].max(), a[:, 7].mean(), c[:, 0].max(), c[:, 1].min(), c[:, 2].max(), m[:, 0].min(), m[:, 1].min(), m[:, 3].max()]))
            print("%-50s" % "model, r, q, power", "P sd (worst) T sd | warm: drop over (worst) back | coffee: drop over (worst) back | cold: over then in 1 C | gain, delay, |S|")
            for key, v in sorted(rows, key=lambda k: (list(MODELS).index(k[0][0]), k[0][1:])):
                print("%-50s" % (key,), line(v))
        if what == "final":
            ready = [q for q in ready if q[0] in TESTED]
            keys = [("in use", 2.4e-5, 1.3, 15.0), SOFTER, ("in use", 2.4e-5, 0.4, 15.0), ("in use", 7e-5, 0.75, 15.0), ("no dead time", 7e-5, 0.4, 15.0), ("dead time 4 s", 7e-5, 0.75, 50.0)]
            for key in keys:
                _, a, c, m = weigh((key, ready))
                print(key, "\n  computed again, mean ", line(a.mean(0)[:8]), "| worst", line(a.max(0)[:8]))
                for name, v in zip(COLDS, c):
                    print("  cold start on %-13s" % name, line(v))
                got = {}
                for k, v in ex.map(one, [(n, p, gains_of(key), z, e, s) for n, p, z, e in ready for s in range(6)]):
                    got.setdefault(k, []).append(v)
                all_ = list(ex.map(waters, [(key, p) for _, p, _, _ in ready]))
                for kind in all_[0]:
                    w = np.array([row for o in all_ for row in o[kind]])
                    print("  simulated, %-11s drop %.1f (%.1f) | overshoot %.2f (%.1f) | back %.0f s, never %d/%d" % (
                        kind, w[:, 0].mean(), w[:, 0].max(), w[:, 1].mean(), w[:, 1].max(), np.median(w[:, 2]), np.isinf(w[:, 2]).sum(), len(w)))
                v = np.array([np.mean(q, 0) for q in got.values()])
                print("  simulated, mean      ", line(v.mean(0)[:9]), "block sd %.2f" % v[:, -1].mean(), "| worst", line(v.max(0)[:9]), "block sd %.2f" % v[:, -1].max())
                for (n, *_), q, w in zip(ready, m, v):
                    print("    %-20s margins" % n, line(q), "| simulated P sd %.0f probe %.2f block %.2f" % (w[0], w[1], w[-1]), flush=True)
    if what == "header":
        import export_firmware
        export_firmware.MPC = {k: v for k, v in gains_of(SOFTER).items() if k != "p"}
        with open(sys.argv[2], "w", encoding="utf-8", newline="\n") as f:
            f.write(export_firmware.header(MODELS[SOFTER[0]]))
