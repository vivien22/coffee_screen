"""First drop in the cup from the pressure and the flow sensors, without the scale: an offline study of the journal curves.

  py first_drop_analysis.py            # tables on stdout, figures in out/
  py first_drop_analysis.py --thr 0.2  # weight threshold of the true first drop (g)
  py first_drop_analysis.py --exclude 224 225 226 --no-figures   # without some coffees

Reads every curve of machine/tools/mpc/records/ (add new ones with mpc/import_journal.py). Needs numpy and matplotlib. The scale is ONLY the ground truth: no detector reads it.

The ideas (water through the puck = In - Out minus what the circuit stores, conductance g = flow / sqrt(P)) come from reading the
virtual scale of GaggiMate (CC BY-NC-SA): read for the idea only, no code taken from it.

Curves: one sample every 0.5 s. `in`, `out` (ml) and `weight` (g) are what came DURING the sample, `pressure` (bar) is the filtered
value at its END. A time t below is the end of the sample.
"""
import argparse
import glob
import os
import re

import numpy as np

PERIOD_S = 0.5
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
OUT_DIR = os.path.join(HERE, "out")

CSV_COLUMNS = {"in_ml": "in", "out_ml": "out", "pressure_bar": "pressure", "weight_g": "weight", "pump_pct": "pump",
               "pressure_setpoint_bar": "setpoint", "temp_c": "temp", "heat_pct": "heat"}

# Shots on the blind basket of the pressure regulation tuning (2026-12-12, notes of that day: #181 to #187 on the emptied blind basket,
# #188 "full basket"). Not written in the journal itself: the journal line only says USER, Adaptive. To be confirmed by the user.
BLIND_BASKET = (181, 182, 183, 184, 185, 186, 187)
# #188: "full basket" in the notes; at its 9 bar hold In = Out as on the blind basket, so read here as the blind basket FULL OF WATER
# (little air): the closest thing to the compliance of the circuit alone. Also to be confirmed by the user.
BLIND_FULL = (188,)

# Coffees with the pressure and the scale (all Adaptive, no pre-infusion). #194 lost its weight curve.
MIN_WEIGHT_G = 20.0

# PuckResistance.h, as in Config.h (2026-12-09)
PR_SETTLE_S = 2.0
PR_DROP_PERCENT = 80
PR_CONFIRM_S = 0.3
PR_MIN_PEAK = 1.0

# g is judged stable when it changes by less than this fraction from one sample to the next, this many samples in a row, once the
# pressure is over G_MIN_BAR (under it sqrt(P) is too small and the 0.1 bar steps make g jump).
G_TOL = 0.10
G_SAMPLES = 2
G_MIN_BAR = 2.0


# ---------------------------------------------------------------------------------------------------------------------- loading

def parse_summary(line):
    m = re.search(r"pre (\d+) wait (\d+)", line)
    p = re.search(r"profile (\S+)", line)
    return {"pre": int(m.group(1)) if m else None, "wait": int(m.group(2)) if m else None,
            "profile": p.group(1) if p else "?", "summary": line.strip()}


def load_csv(path):
    meta, rows, header = {}, [], None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line.startswith("# "):
                key, _, value = line[2:].partition(": ")
                meta[key] = value
            elif header is None:
                header = line.split(",")
            elif line:
                rows.append([float(x) for x in line.split(",")])
    data = np.array(rows)
    shot = parse_summary(meta["journal"])
    shot["meta"] = meta
    for i, name in enumerate(header[1:], start=1):
        shot[CSV_COLUMNS[name]] = data[:, i]
    return shot


def load_all(root=REPO):
    shots = {}
    for path in glob.glob(os.path.join(root, "machine", "tools", "mpc", "records", "curve_*.csv")):
        n = int(re.search(r"curve_(\d+)", path).group(1))
        shots[n] = load_csv(path)
    for n, s in shots.items():
        s["n"] = n
        s["t"] = (np.arange(len(s["in"])) + 1) * PERIOD_S
    return shots


def weighed_coffees(shots):
    return sorted(n for n, s in shots.items()
                  if "pressure" in s and "weight" in s and np.max(np.cumsum(s["weight"])) >= MIN_WEIGHT_G and "TARGET" in s["summary"])


# ---------------------------------------------------------------------------------------------------------------- ground truth

def true_first_drop(shot, threshold_g, hold_s=3.0):
    """Index of the first sample whose cumulated weight is >= threshold and stays so for hold_s (the cup is lifted at the end)."""
    w = np.cumsum(shot["weight"])
    hold = int(round(hold_s / PERIOD_S))
    for i in range(len(w)):
        if w[i] >= threshold_g and np.all(w[i:i + hold + 1] >= threshold_g):
            return i
    return None


# ------------------------------------------------------------------------------------------------------------------ compliance

def pumping_rise(shot):
    """Indices of the first rise of the pressure with the pump on: from the start to the first sample at 8.8 bar or more."""
    p = shot["pressure"]
    top = np.argmax(p >= 8.8) if np.any(p >= 8.8) else len(p) - 1
    return [i for i in range(top + 1) if shot["pump"][i] > 0]


def hold_bias(shots, numbers):
    """Out / In at the 9 bar hold of the blind basket, where the true In equals the true Out (no water through a blind basket)."""
    s_in = s_out = 0.0
    for n in numbers:
        s = shots[n]
        p = s["pressure"]
        for i in range(2, len(p)):
            if s["pump"][i] > 0 and p[i] >= 8.8 and abs(p[i] - p[i - 2]) <= 0.15:
                s_in += s["in"][i]
                s_out += s["out"][i]
    return s_out / s_in if s_in else 1.0


def fit_compliance(shots, numbers, k_in):
    """Volume stored in the circuit at a pressure P: V(P) = a * P + V0 * P / (1 + P).

    a * P = the elastic part (hoses, seals), V0 * P / (1 + P) = air at the atmosphere compressed to P + 1 bar absolute. One V0 and one
    offset per shot (the air left in the grouphead changes from shot to shot), one a for all. Least squares on the rise of each shot.
    """
    rows, ys, per = [], [], []
    for j, n in enumerate(numbers):
        s = shots[n]
        net = np.cumsum(k_in * s["in"] - s["out"])
        for i in pumping_rise(s):
            P = s["pressure"][i]
            if P < 0.2:
                continue
            row = np.zeros(1 + 2 * len(numbers))
            row[0] = P
            row[1 + 2 * j] = P / (1 + P)
            row[2 + 2 * j] = 1.0
            rows.append(row)
            ys.append(net[i])
            per.append(n)
    A, y = np.array(rows), np.array(ys)
    x, *_ = np.linalg.lstsq(A, y, rcond=None)
    residual = y - A @ x
    a = x[0]
    v0 = {n: x[1 + 2 * j] for j, n in enumerate(numbers)}
    offset = {n: x[2 + 2 * j] for j, n in enumerate(numbers)}
    return {"a": a, "v0": v0, "offset": offset, "rms": float(np.sqrt(np.mean(residual ** 2)))}


def stored_volume(P, a, v0):
    P = np.maximum(P, 0.0)
    return a * P + v0 * P / (1 + P)


# --------------------------------------------------------------------------------------------------------------- derived curves

def derive(shot, a, v0, k_in):
    """Net volume, volume into the puck, flow through the puck and conductances, all causal (sample i uses samples <= i)."""
    P = shot["pressure"]
    net = np.cumsum(k_in * shot["in"] - shot["out"])                  # ml pumped and kept since the start
    puck = net - stored_volume(P, a, v0)                              # ml that went into (or through) the puck
    q = np.full_like(net, np.nan)                                     # ml/s through the puck, over the last 1 s
    q[2:] = (puck[2:] - puck[:-2]) / (2 * PERIOD_S)
    with np.errstate(divide="ignore", invalid="ignore"):
        g_sqrt = np.where(P >= 0.5, q / np.sqrt(P), np.nan)
        g_lin = np.where(P >= 0.5, q / P, np.nan)
    return {"net": net, "puck": puck, "q": q, "g": g_sqrt, "g_lin": g_lin}


# ---------------------------------------------------------------------------------------------------------------------- detectors
# Each returns the index of a sample, or None. They see only the samples up to that index (causal), never the weight.

def g_stable_index(shot, g, tol=G_TOL, samples=G_SAMPLES, min_bar=G_MIN_BAR):
    P = shot["pressure"]
    run = 0
    for i in range(1, len(g)):
        if P[i] < min_bar or P[i - 1] < min_bar or not np.isfinite(g[i]) or not np.isfinite(g[i - 1]) or g[i] <= 0:
            run = 0
            continue
        run = run + 1 if abs(g[i] - g[i - 1]) <= tol * abs(g[i]) else 0
        if run >= samples:
            return i
    return None


def crossing_index(values, threshold):
    hit = np.nonzero(values >= threshold)[0]
    return int(hit[0]) if len(hit) else None


def pressure_index(shot, bar):
    return crossing_index(shot["pressure"], bar)


def puck_resistance_index(shot, k_in=1.0):
    """PuckResistance.h replayed on the 0.5 s samples: In - Out (ml/s) under 80 % of its peak for 0.3 s, after 2 s."""
    flow = (k_in * shot["in"] - shot["out"]) / PERIOD_S
    peak, low_since = 0.0, None
    for i, t in enumerate(shot["t"]):
        if t < PR_SETTLE_S:
            continue
        peak = max(peak, flow[i])
        if peak < PR_MIN_PEAK or flow[i] > peak * PR_DROP_PERCENT / 100.0:
            low_since = None
            continue
        if low_since is None:
            low_since = t
        if t - low_since >= PR_CONFIRM_S - 1e-9:
            return i
    return None


def at(series, index_float):
    """Value of a cumulated series at a fractional sample index (linear between samples)."""
    i0 = int(np.floor(index_float))
    i1 = min(i0 + 1, len(series) - 1)
    f = index_float - i0
    return series[i0] * (1 - f) + series[i1] * f


# ----------------------------------------------------------------------------------------------------------- leave-one-out study

def evaluate(numbers, truth, features):
    """features[name] = function(n, params) -> detected index (float), params learned on the OTHER shots by `learn`.

    Returns {name: [(n, detected_index, true_index)]}."""
    results = {}
    for name, (learn, detect) in features.items():
        rows = []
        for n in numbers:
            others = [m for m in numbers if m != n]
            params = learn(others)
            d = detect(n, params)
            rows.append((n, d, truth[n]))
        results[name] = rows
    return results


def stats(errors):
    e = np.array([x for x in errors if x is not None and np.isfinite(x)])
    if len(e) == 0:
        return "n/a"
    worst = e[np.argmax(np.abs(e))]
    return "median %+5.2f  sd %4.2f  worst %+5.2f  (n %d)" % (np.median(e), np.std(e, ddof=1) if len(e) > 1 else 0.0, worst, len(e))


# ------------------------------------------------------------------------------------------------------ the cup, at the end of the shot

def cup_study(shots, coffees, truth):
    """The weight of the cup predicted from the flow sensors at the end, each coffee with the values learned on the others.

    now:        In - Out since 1 bar, less barloss (FlowVolume.h before the first drop)
    first drop: the same, plus (typical water from 1 bar to the drop) - (this coffee's), the drop = 1 bar + learned delay (FirstDrop.h)
    oracle:     In - Out since the TRUE drop less a learned residual (what no detector can beat)"""
    rows = {}
    for n in coffees:
        s = shots[n]
        net = np.cumsum(s["in"] - s["out"])
        p1 = pressure_index(s, 1.0)
        total = float(re.search(r"net (\S+)", s["summary"]).group(1))   # with the water of the settle, as the firmware
        rows[n] = {"net": net, "p1": p1, "at1": net[p1], "total": total, "weight": float(np.max(np.cumsum(s["weight"])))}

    med = lambda values: float(np.median(values))
    vdet = lambda m, lag: at(rows[m]["net"], rows[m]["p1"] + lag) - rows[m]["at1"]

    def learn_now(others):
        return med([rows[m]["total"] - rows[m]["at1"] - rows[m]["weight"] for m in others])

    def learn_drop(others):
        lag = med([truth[m] - rows[m]["p1"] for m in others])
        return lag, learn_now(others), med([vdet(m, lag) for m in others])

    def learn_oracle(others):
        return med([rows[m]["total"] - rows[m]["net"][truth[m]] - rows[m]["weight"] for m in others])

    methods = {
        "now (from 1 bar - barloss)": (learn_now, lambda n, bl: rows[n]["total"] - rows[n]["at1"] - bl),
        "first drop (FirstDrop.h)": (learn_drop, lambda n, p: rows[n]["total"] - rows[n]["at1"] - p[1] + (p[2] - vdet(n, p[0]))),
        "oracle (true drop)": (learn_oracle, lambda n, r: rows[n]["total"] - rows[n]["net"][truth[n]] - r),
    }
    for subset, label in ((coffees, "all %d" % len(coffees)), ([n for n in coffees if n < 223], "without #223-226 (Out anomaly)")):
        print("\n== Cup at the end, leave-one-out, %s; error = predicted - weight (g)" % label)
        for name, (learn, predict) in methods.items():
            errors = [predict(n, learn([m for m in subset if m != n])) - rows[n]["weight"] for n in subset]
            print("   %-28s %s   %s" % (name, stats(errors), " ".join("%+.1f" % e for e in errors)))


# ------------------------------------------------------------------------------------------------------------------------ figures

BLUE, ORANGE, AQUA, YELLOW = "#257de0", "#f47230", "#00b894", "#f2a600"
INK, INK2, GRID = "#191919", "#666666", "#e6e6e6"


def style(ax):
    ax.grid(True, color=GRID, linewidth=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color(INK2)
    ax.tick_params(colors=INK2, labelsize=8)
    ax.yaxis.label.set_color(INK)
    ax.yaxis.label.set_size(9)


def plot_shot(plt, shot, d, truth_i, marks, path, thr):
    """Pressure, g, volumes, weight: four panels on the same time axis, the true first drop as a vertical line."""
    t = shot["t"]
    w = np.cumsum(shot["weight"])
    end = min(len(t), (truth_i or 40) + 24)
    fig, axes = plt.subplots(4, 1, figsize=(8, 9), sharex=True, gridspec_kw={"hspace": 0.12})
    a0, a1, a2, a3 = axes
    a0.plot(t[:end], shot["pressure"][:end], color=BLUE, linewidth=2)
    a0.set_ylabel("pressure (bar)")
    a1.plot(t[:end], d["g"][:end], color=BLUE, linewidth=2)
    a1.set_ylabel("g = Q puck / sqrt(P)\n(ml/s/sqrt(bar))")
    top = np.nanpercentile(d["g"][:end], 90) if np.any(np.isfinite(d["g"][:end])) else 1
    a1.set_ylim(min(0, np.nanmin(d["g"][:end]) if np.any(np.isfinite(d["g"][:end])) else 0), max(1.0, 1.6 * top))
    a2.plot(t[:end], d["net"][:end], color=INK2, linewidth=2, label="In - Out (kept in the machine)")
    a2.plot(t[:end], d["puck"][:end], color=BLUE, linewidth=2, label="into the puck (minus the elastic circuit)")
    a2.set_ylabel("volume (ml)")
    a2.legend(loc="upper left", fontsize=8, frameon=False)
    a3.plot(t[:end], w[:end], color=BLUE, linewidth=2)
    a3.axhline(thr, color=INK2, linewidth=1, linestyle=":")
    a3.set_ylabel("weight (g)")
    a3.set_ylim(-1, max(5, w[min(end, len(w)) - 1] * 1.1))
    a3.set_xlabel("time since the start (s), end of each 0.5 s sample", color=INK, fontsize=9)
    for ax in axes:
        style(ax)
        if truth_i is not None:
            ax.axvline(t[truth_i], color=INK, linewidth=1.2, linestyle="--")
        for (label, i, color) in marks:
            if i is not None:
                ax.axvline(t[0] + i * PERIOD_S, color=color, linewidth=1.5, alpha=0.9)
    handles = [plt.Line2D([], [], color=INK, linestyle="--", label="true first drop (scale >= %.1f g)" % thr)]
    handles += [plt.Line2D([], [], color=c, linewidth=1.5, label=l) for (l, i, c) in marks]
    a0.legend(handles=handles, loc="upper left", fontsize=8, frameon=False)
    fig.suptitle("%s" % shot["summary"].split("|")[0].strip(), fontsize=10, color=INK, x=0.06, ha="left")
    fig.savefig(path, dpi=110, bbox_inches="tight")
    plt.close(fig)


def plot_pv(plt, shots, blind, coffees, truth, fit, k_in, path):
    """Volume kept in the machine against the pressure: blind basket (the circuit alone) and coffees (circuit + puck)."""
    fig, ax = plt.subplots(figsize=(8, 5.5))
    for n in blind:
        s = shots[n]
        idx = [i for i in pumping_rise(s) if s["pressure"][i] >= 0.2]
        net = np.cumsum(k_in * s["in"] - s["out"])
        ax.plot(s["pressure"][idx], net[idx] - fit["offset"][n], color=INK2, linewidth=1.2, alpha=0.8)
    P = np.linspace(0, 9.5, 60)
    v0m = float(np.median(list(fit["v0"].values())))
    ax.plot(P, stored_volume(P, fit["a"], v0m), color=INK, linewidth=2, linestyle="--")
    for n in coffees:
        s = shots[n]
        i_end = truth[n] + 4 if truth[n] is not None else len(s["t"])
        net = np.cumsum(k_in * s["in"] - s["out"])
        ax.plot(s["pressure"][:i_end], net[:i_end], color=BLUE, linewidth=1.5, alpha=0.85)
        if truth[n] is not None:
            ax.plot(s["pressure"][truth[n]], net[truth[n]], "o", color=ORANGE, markersize=8, markeredgecolor="white")
    ax.set_xlabel("pressure (bar)", color=INK, fontsize=9)
    ax.set_ylabel("In - Out since the start (ml)")
    style(ax)
    handles = [plt.Line2D([], [], color=INK2, label="blind basket #%d-#%d, rise (offset removed)" % (blind[0], blind[-1])),
               plt.Line2D([], [], color=INK, linestyle="--", label="fit: %.2f ml/bar x P + %.1f ml x P/(1+P)" % (fit["a"], v0m)),
               plt.Line2D([], [], color=BLUE, label="coffees, up to 2 s after the first drop"),
               plt.Line2D([], [], color=ORANGE, marker="o", linestyle="", label="true first drop")]
    ax.legend(handles=handles, loc="upper left", fontsize=8, frameon=False)
    ax.set_title("What the circuit stores against what the puck takes", fontsize=10, color=INK, loc="left")
    fig.savefig(path, dpi=110, bbox_inches="tight")
    plt.close(fig)


def plot_errors(plt, table, path, unit, key):
    """One row per detector, one dot per shot: detected minus true."""
    names = list(table.keys())
    fig, ax = plt.subplots(figsize=(8, 0.5 * len(names) + 1.5))
    for row, name in enumerate(names):
        e = [x for x in table[name][key] if x is not None]
        ax.scatter(e, [row] * len(e), s=40, color=BLUE, edgecolor="white", linewidth=1, zorder=3)
        if e:
            ax.plot([np.median(e)] * 2, [row - 0.3, row + 0.3], color=INK, linewidth=2)
    ax.axvline(0, color=INK2, linewidth=1)
    ax.set_yticks(range(len(names)))
    ax.set_yticklabels(names, fontsize=8, color=INK)
    ax.invert_yaxis()
    ax.set_xlabel("detected minus true (%s); bar = median; leave-one-out" % unit, color=INK, fontsize=9)
    style(ax)
    fig.savefig(path, dpi=110, bbox_inches="tight")
    plt.close(fig)


# ---------------------------------------------------------------------------------------------------------------------------- main

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--thr", type=float, default=0.2, help="weight threshold of the true first drop (g)")
    ap.add_argument("--no-figures", action="store_true")
    ap.add_argument("--exclude", type=int, nargs="*", default=[], help="coffees left out (numbers)")
    o = ap.parse_args()

    shots = load_all()
    coffees = [n for n in weighed_coffees(shots) if n not in o.exclude]
    blind = [n for n in BLIND_BASKET if n in shots]

    print("== Inventory")
    for n in sorted(shots):
        s = shots[n]
        kind = "coffee+scale" if n in coffees else ("blind basket" if n in blind else "")
        cols = " ".join(c for c in ("pressure", "weight", "pump", "setpoint", "temp") if c in s)
        print("#%d %-11s pre %-3s %5.1f s  %-34s %s" % (n, s["profile"], s["pre"], len(s["t"]) * PERIOD_S, cols, kind))

    # The sensors at the blind basket hold: true In = true Out there
    k_in = hold_bias(shots, blind)
    print("\n== Flow sensors at the 9 bar hold of the blind basket: Out / In = %.3f (1.000 if both agreed)" % k_in)

    variants = {}
    for label, k in (("raw", 1.0), ("In x %.2f" % k_in, k_in)):
        fit = fit_compliance(shots, blind, k)
        variants[label] = (k, fit)
        print("\n== Compliance fit (%s): a = %.3f ml/bar, rms %.2f ml" % (label, fit["a"], fit["rms"]))
        for n in blind:
            print("   #%d  V0 (air at 1 bar abs) %5.1f ml" % (n, fit["v0"][n]))
        P = np.array([1.0, 3.0, 6.0, 9.0])
        v0m = float(np.median(list(fit["v0"].values())))
        c = fit["a"] + v0m / (1 + P) ** 2
        print("   C(P) = dV/dP with the median V0 %.1f ml: " % v0m + ", ".join("%.2f ml/bar at %g bar" % (ci, Pi) for ci, Pi in zip(c, P)))
        print("   stored up to 9 bar: %.1f ml (median V0), %.1f ml (elastic part alone)" % (stored_volume(9.0, fit["a"], v0m), fit["a"] * 9))
        full = [n for n in BLIND_FULL if n in shots]
        if full:
            ff = fit_compliance(shots, full, k)
            n = full[0]
            s = shots[n]
            idx = [i for i in pumping_rise(s) if s["pressure"][i] >= 1.0]
            net = np.cumsum(k * s["in"] - s["out"])
            dv, dp = net[idx[-1]] - net[idx[0]], s["pressure"][idx[-1]] - s["pressure"][idx[0]]
            print("   #%d (blind basket full of water?): a %.2f ml/bar, V0 %.1f ml, rms %.2f ml; %.1f ml from %.1f to %.1f bar = %.2f ml/bar"
                  % (n, ff["a"], ff["v0"][n], ff["rms"], dv, s["pressure"][idx[0]], s["pressure"][idx[-1]], dv / dp))

    truth = {n: true_first_drop(shots[n], o.thr) for n in coffees}
    print("\n== True first drop (scale >= %.1f g, staying above for 3 s)" % o.thr)
    for thr in (0.1, 0.2, 0.3, 0.5):
        print("   thr %.1f g: " % thr + "  ".join("#%d %.1f s" % (n, shots[n]["t"][true_first_drop(shots[n], thr)]) for n in coffees))

    results_all = {}
    for vlabel, (k, fit) in variants.items():
        v0m = float(np.median(list(fit["v0"].values())))
        for clabel, v0 in (("air+elastic", v0m), ("elastic only", 0.0)):
            derived = {n: derive(shots[n], fit["a"], v0, k) for n in coffees}
            print("\n== Coffees, sensors %s, circuit %s" % (vlabel, clabel))
            print("   #n   t_true  P     net_ml  puck_ml  t(P>=1)  t(g stable)  t(PR)")
            for n in coffees:
                s, d, i = shots[n], derived[n], truth[n]
                ip, ig, ipr = pressure_index(s, 1.0), g_stable_index(s, d["g"]), puck_resistance_index(s)
                print("   #%d  %5.1f  %4.1f  %6.1f  %6.1f   %5s    %5s       %5s" % (
                    n, s["t"][i], s["pressure"][i], d["net"][i], d["puck"][i],
                    "%.1f" % s["t"][ip] if ip is not None else "-", "%.1f" % s["t"][ig] if ig is not None else "-",
                    "%.1f" % s["t"][ipr] if ipr is not None else "-"))
            results_all[(vlabel, clabel)] = (k, fit, v0, derived)

    # ------------------------------------------------------------------------------------- detectors, parameters learned leave-one-out
    # The chosen variant for the detectors: the corrected sensors and the air + elastic circuit are reported, the others for comparison.
    tables = {}
    for key, (k, fit, v0, derived) in results_all.items():
        def med(values):
            values = [v for v in values if v is not None]
            return float(np.median(values)) if values else None

        def lag_learner(index_fn):
            return lambda others: med([truth[m] - index_fn(m) for m in others if index_fn(m) is not None])

        def lag_detector(index_fn):
            def detect(n, lag):
                i = index_fn(n)
                return None if i is None or lag is None else i + lag
            return detect

        def volume_learner(series):
            return lambda others: med([series[m][truth[m]] for m in others])

        def volume_detector(series):
            def detect(n, threshold):
                return crossing_index(series[n], threshold)
            return detect

        start = lambda n: 0
        p1 = lambda n: pressure_index(shots[n], 1.0)
        p8 = lambda n: pressure_index(shots[n], 8.0)
        gs = lambda n: g_stable_index(shots[n], derived[n]["g"])
        gl = lambda n: g_stable_index(shots[n], derived[n]["g_lin"])
        pr = lambda n: puck_resistance_index(shots[n], k)
        puck = {n: derived[n]["puck"] for n in coffees}
        net = {n: derived[n]["net"] for n in coffees}

        # The volume pumped and kept since 1 bar (what the firmware counts from, FlowVolume::watchPressure()): the first drop when it
        # reaches V, learned on the others
        since_p1 = {n: (net[n] - net[n][p1(n)]) if p1(n) is not None else np.full_like(net[n], -1.0) for n in coffees}
        for n in coffees:
            since_p1[n][: (p1(n) or 0)] = -1.0

        def combined_learn(others):
            return (lag_learner(gs)(others), volume_learner(puck)(others))

        def combined_detect(n, params):
            ia, ib = lag_detector(gs)(n, params[0]), volume_detector(puck)(n, params[1])
            return None if ia is None or ib is None else max(ia, ib)

        def mean_detect(n, params):
            ia, ib = lag_detector(gs)(n, params[0]), volume_detector(puck)(n, params[1])
            return None if ia is None or ib is None else 0.5 * (ia + ib)

        features = {
            "fixed time from the start": (lag_learner(start), lag_detector(start)),
            "P >= 1 bar + delay": (lag_learner(p1), lag_detector(p1)),
            "P >= 1 bar + volume since": (volume_learner(since_p1), volume_detector(since_p1)),
            "P >= 8 bar + delay": (lag_learner(p8), lag_detector(p8)),
            "PuckResistance + delay": (lag_learner(pr), lag_detector(pr)),
            "(a) g stable + delay": (lag_learner(gs), lag_detector(gs)),
            "(a) g stable + 2 s (fixed)": (lambda others: 2.0 / PERIOD_S, lag_detector(gs)),
            "(a') g linear stable + delay": (lag_learner(gl), lag_detector(gl)),
            "(b) puck volume >= V": (volume_learner(puck), volume_detector(puck)),
            "(b') In - Out >= V (no circuit)": (volume_learner(net), volume_detector(net)),
            "(c) later of (a) and (b)": (combined_learn, combined_detect),
            "(c') mean of (a) and (b)": (combined_learn, mean_detect),
        }
        res = evaluate(coffees, truth, features)
        table = {}
        for name, rows in res.items():
            es = [None if d is None else (d - i) * PERIOD_S for (n, d, i) in rows]
            ems = [None if d is None else at(net[n], d) - net[n][i] for (n, d, i) in rows]
            table[name] = {"s": es, "ml": ems, "rows": rows}
        tables[key] = table

    for key, table in tables.items():
        print("\n== Detectors (sensors %s, circuit %s), leave-one-out on %d coffees; error = detected - true" % (key[0], key[1], len(coffees)))
        for name, r in table.items():
            print("   %-32s s:  %s" % (name, stats(r["s"])))
            print("   %-32s ml: %s" % ("", stats(r["ml"])))

    cup_study(shots, coffees, truth)

    # The 0.5 s grid: the truth is only known to the sample
    print("\n== Resolution: the true first drop is somewhere in the 0.5 s before its sample (+ the delay of the scale);"
          " a perfect detector on these curves still shows sd ~ %.2f s" % (PERIOD_S / np.sqrt(12)))

    # PuckResistance on the shots that really ran it (Auto pre-infusion, scale, no pressure)
    print("\n== PuckResistance where it ran (Auto pre-infusion, weighed, no pressure curve)")
    for n in sorted(shots):
        s = shots[n]
        if s["pre"] == 51 and "weight" in s and np.max(np.cumsum(s["weight"])) >= MIN_WEIGHT_G:
            i_true = true_first_drop(s, o.thr)
            i_pr = puck_resistance_index(s)
            print("   #%d %s: PuckResistance at %s s, first drop at %s s" % (
                n, s["profile"], "%.1f" % s["t"][i_pr] if i_pr is not None else "-",
                "%.1f" % s["t"][i_true] if i_true is not None else "-"))

    if o.no_figures:
        return
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    os.makedirs(OUT_DIR, exist_ok=True)
    # Figures: In corrected by the blind basket hold, circuit = elastic part only (a coffee has no basket full of air: the headspace
    # is small and its air leaves through the dry puck)
    key = ("In x %.2f" % k_in, "elastic only")
    k, fit, v0, derived = results_all[key]
    plot_pv(plt, shots, blind, coffees, truth, fit, k, os.path.join(OUT_DIR, "pressure_volume.png"))
    table = tables[key]
    for n in coffees:
        def mark(name):
            row = [r for r in table[name]["rows"] if r[0] == n][0]
            return row[1]
        marks = [("(a) g stable + delay", mark("(a) g stable + delay"), ORANGE),
                 ("(b) puck volume >= V", mark("(b) puck volume >= V"), AQUA),
                 ("P >= 1 bar + delay", mark("P >= 1 bar + delay"), YELLOW)]
        plot_shot(plt, shots[n], derived[n], truth[n], marks, os.path.join(OUT_DIR, "shot_%d.png" % n), o.thr)
    plot_errors(plt, table, os.path.join(OUT_DIR, "errors_seconds.png"), "s", "s")
    plot_errors(plt, table, os.path.join(OUT_DIR, "errors_ml.png"), "ml of In - Out", "ml")
    print("\nFigures in out/")


if __name__ == "__main__":
    main()
