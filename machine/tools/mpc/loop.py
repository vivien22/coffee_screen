"""Closed loop: a boiler (model.py equations, any parameters) driven by a controller (control.py)."""
import numpy as np

from model import CP, FILTER_TAU

DT = 0.25
FLOW_TAU = 0.5        # smoothing of the measured flow


def run(p, controller, flow, T0, cold=False, preview=None, seconds=None, noise=0.0, seed=0, slow=0.0):
    """flow: ml/s on the DT grid. preview: the flow told to the
    controller at each step in place of the measured one (the model of the LQG still follows the measured one).
    slow: the slow mass minus the block at the start (not at rest: the minutes after a heat-up)."""
    n = len(flow) if seconds is None else int(seconds / DT)
    flow = np.concatenate([flow, np.zeros(max(0, n - len(flow)))])[:n]
    Ch, Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
    g = Ch / p["tau_h"]
    rest = 0.0 if cold else p["loss"] * (T0 - p["Troom"]) - p["ks"] * slow
    Th, Tb, Ts, Tp, Tf = T0 + rest / g, T0, T0 + slow, T0, T0
    nu, nw = int(round(p["du"] / DT)), int(round(p["dw"] / DT))
    us, w_meas = [rest / p["P"]] * (nu + 1), 0.0
    if not cold:
        controller.start(T0, rest / p["P"])
    rng = np.random.default_rng(seed)
    cs = p["Cs"] or 1.0
    T, B, U = np.empty(n), np.empty(n), np.empty(n)
    for i in range(n):
        w_meas += (flow[i] - w_meas) * DT / FLOW_TAU
        told = None if preview is None else (preview[i] if i < len(preview) else 0.0)
        y = Tf + (rng.normal(0, noise) if noise else 0.0)
        u = controller(y, w_meas, told)
        us = us[1:] + [u]
        w = flow[i - nw] if i >= nw else 0.0
        q = (Th - Tb) * g
        z = p["ks"] * (Tb - Ts)
        Th += DT * (p["P"] * us[0] - q) / Ch
        Tb += DT * (q - p["eff"] * CP * w * (Tb - p["Tin"]) - z - p["loss"] * (Tb - p["Troom"])) / Cb
        Ts += DT * z / cs
        Tp += DT / p["tau_p"] * (Tb - Tp)
        Tf += DT / FILTER_TAU * (Tp - Tf)
        T[i], B[i], U[i] = Tf, Tb, u
    return T, B, U


def score(T, setpoint, flow_end, band=0.5):
    """(drop, overshoot after the minimum, time after the end of the water to stay within the band), probe"""
    low = int(np.argmin(T))
    out = np.flatnonzero(np.abs(T - setpoint) > band)
    back = (out[-1] + 1) * DT - flow_end if len(out) and out[-1] + 1 < len(T) else (np.inf if len(out) else 0.0)
    return setpoint - T.min(), max(0.0, T[low:].max() - setpoint), back
