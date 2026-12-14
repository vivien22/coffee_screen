"""Thermal model of the boiler: element -> block -> probe, plus a slow mass hung on the block.

  Ch dTh/dt = P u(t - du) - (Th - Tb) Ch / tau_h - split Q
  Cb dTb/dt = (Th - Tb) Ch / tau_h - (1 - split) Q - ks (Tb - Ts) - loss (Tb - Troom)
  Cs dTs/dt = ks (Tb - Ts)
  tau_p dTp/dt = Tb - Tp                        (block to probe), then the 2 s filter of the firmware
  Q = eff w cp (Tx - Tin), Tx = split Th + (1 - split) Tb, w = the net flow delayed by dw

P is the rated power (1100 W): without water only the ratios P / C can be identified. eff is the share of (probe - inlet) that the water
really takes: eff and Tin cannot be told apart.
"""
import numpy as np

CP = 4.186
FILTER_TAU = 2.0

DEFAULT = dict(P=1100.0, C=1100.0, fh=0.3, tau_h=8.0, tau_p=6.0, du=1.0, dw=3.0, eff=0.85, split=0.0, loss=0.62, Cs=0.0, ks=0.0,
               Tin=21.2, Troom=21.0)
STATES = ("Th", "Tb", "Ts", "Tp", "Tf")


def delayed(x, seconds, dt):
    """x shifted by a dead time that is not a whole number of samples"""
    grid = np.arange(len(x))
    return np.interp(grid - seconds / dt, grid, x, left=x[0])


def simulate(p, duty, flow, state, dt, full=False):
    """state = [Th, Tb, Ts, Tp, Tf] at the start. Returns the filtered probe temperature on the grid (or every state with full)."""
    n = len(duty)
    Ch = p["C"] * p["fh"]
    Cb = p["C"] - Ch
    g = Ch / p["tau_h"]
    u = delayed(duty, p["du"], dt).tolist()
    w = delayed(flow, p["dw"], dt).tolist()
    Th, Tb, Ts, Tp, Tf = (float(x) for x in state)
    ap, af = dt / p["tau_p"], dt / FILTER_TAU
    P, k, loss, Tin, Tr, s = p["P"], p["eff"] * CP, p["loss"], p["Tin"], p["Troom"], p["split"]
    ks, Cs = p["ks"], p["Cs"] or 1.0
    out = np.empty((n, 5)) if full else np.empty(n)
    for i in range(n):
        q = (Th - Tb) * g
        Q = k * w[i] * (s * Th + (1 - s) * Tb - Tin)
        z = ks * (Tb - Ts)
        Th += dt * (P * u[i] - q - s * Q) / Ch
        Tb += dt * (q - (1 - s) * Q - z - loss * (Tb - Tr)) / Cb
        Ts += dt * z / Cs
        Tp += ap * (Tb - Tp)
        Tf += af * (Tp - Tf)
        out[i] = (Th, Tb, Ts, Tp, Tf) if full else Tf
    return out
