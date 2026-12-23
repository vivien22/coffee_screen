"""The controllers, called every 250 ms with the filtered probe temperature and the measured net flow; they return the duty (0..1)."""
import numpy as np
from scipy.linalg import solve_discrete_are

from model import CP, FILTER_TAU

DT = 0.25


class CurrentPid:
    """HeaterController::update() + PID_v1 1.2.1 (P_ON_E): full power when far, else PID around the feedforward"""

    def __init__(self, setpoint, kp=40.0, ki=0.3, kd=500.0, ff=1.0, working_range=20.0, integral_band=None):
        """integral_band: None = as the firmware; else the integral only moves without water and within this many degrees"""
        self.band = integral_band
        self.sp, self.kp, self.ki, self.kd, self.ff, self.range = setpoint, kp, ki * DT, kd / DT, ff, working_range
        self.sum, self.last, self.manual = 0.0, None, False

    def start(self, temperature, duty):
        self.sum, self.last = duty * 1000.0, temperature

    def __call__(self, temperature, flow, preview=None):
        if self.sp - temperature > self.range:
            self.manual = True
            return 1.0
        if self.manual or self.last is None:             # PID::Initialize(): the output starts again from 0
            self.sum, self.last, self.manual = 0.0, temperature, False
        w = flow if preview is None else preview
        ff = min(max(w * CP * (self.sp - 22.0) * self.ff / 1100.0 * 1000.0, 0.0), 1000.0)
        e, d = self.sp - temperature, temperature - self.last
        if self.band is None or (flow < 0.3 and abs(e) < self.band):
            self.sum += self.ki * e
        self.sum = min(max(self.sum, -ff), 1000.0 - ff)
        out = min(max(self.kp * e + self.sum - self.kd * d, -ff), 1000.0 - ff)
        self.last = temperature
        return min(max(out + ff, 0.0), 1000.0) / 1000.0


class ModelControl:
    """LQG regulator: the model runs along (observer), a Kalman gain corrects it with the probe, an unknown power d (W) gives the integral
    action. Law: the power that holds the setpoint (losses, water, d) + an LQ gain on the state predicted at the end of the dead time.
    The gains are computed here once (offline); a step is a few dozen products.
    """

    def __init__(self, setpoint, p, r=3e-6, q_disturbance=2.0, noise=0.05, q_power=15.0):
        self.sp, self.p = setpoint, p
        self.Ch, self.Cb = p["C"] * p["fh"], p["C"] * (1 - p["fh"])
        g = self.Ch / p["tau_h"]
        self.g = g
        A = np.zeros((4, 4))                               # Th Tb Tp Tf
        A[0, :2] = -g / self.Ch, g / self.Ch
        A[1, :2] = g / self.Cb, -(g + p["loss"]) / self.Cb
        A[2, 1:3] = 1 / p["tau_p"], -1 / p["tau_p"]
        A[3, 2:4] = 1 / FILTER_TAU, -1 / FILTER_TAU
        self.Ad = np.eye(4) + DT * A
        B = np.array([[DT / self.Ch], [0], [0], [0]])      # per W
        Q = np.diag([0.0, 1.0, 0.0, 0.0])                   # the block is what heats the water
        S = solve_discrete_are(self.Ad, B, Q, np.array([[r]]))
        self.K = np.linalg.solve(r + B.T @ S @ B, B.T @ S @ self.Ad)[0]
        F = np.zeros((5, 5))                               # + d, a power on the block
        F[:4, :4] = self.Ad
        F[1, 4] = DT / self.Cb
        F[4, 4] = 1.0
        H = np.array([[0, 0, 0, 1.0, 0]])
        W = np.diag([(q_power * DT / self.Ch) ** 2, (q_power * DT / self.Cb) ** 2, 1e-8, 1e-8, (q_disturbance * DT) ** 2])
        V = np.array([[noise ** 2]])
        M = solve_discrete_are(F.T, H.T, W, V)
        self.L = (M @ H.T / (H @ M @ H.T + V))[:, 0]
        self.nu, self.nw = int(round(p["du"] / DT)), int(round(p["dw"] / DT))
        self.x = None

    def start(self, temperature, duty):
        q = duty * self.p["P"]
        T = temperature
        self.x = np.array([T + q / self.g, T, T, T])
        self.d = self.p["loss"] * (T - self.p["Troom"]) - q
        self.us, self.ws = [duty] * (self.nu + 1), [0.0] * (self.nw + 1)

    def step(self, x, u, w):
        p = self.p
        x = self.Ad @ x
        x[0] += DT * p["P"] * u / self.Ch
        x[1] += DT * (p["loss"] * p["Troom"] + self.d - p["eff"] * CP * w * (x[1] - p["Tin"])) / self.Cb
        return x

    def __call__(self, temperature, flow, preview=None):
        if self.x is None:
            self.start(temperature, 0.0)
            self.d = 0.0
        p = self.p
        self.ws = self.ws[1:] + [flow]
        # self.us: the duties not yet arrived, oldest first
        self.x = self.step(self.x, self.us[0], self.ws[0])
        e = temperature - self.x[3]
        self.x = self.x + self.L[:4] * e
        self.d = min(max(self.d + self.L[4] * e, -400.0), 400.0)
        # the state at the end of the dead time of the element, the flow on its way included
        x = self.x
        for k in range(self.nu):
            x = self.step(x, self.us[k + 1] if k + 1 < len(self.us) else self.us[-1], self.ws[min(k + 1, self.nw)])
        w = flow if preview is None else preview
        hold = p["loss"] * (self.sp - p["Troom"]) - self.d + p["eff"] * CP * w * (self.sp - p["Tin"])
        target = np.array([self.sp + min(hold, p["P"]) / self.g, self.sp, self.sp, self.sp])
        u = (hold + float(self.K @ (target - x))) / p["P"]
        u = min(max(u, 0.0), 1.0)
        self.us = self.us[1:] + [u]
        return u


FLOW_TAU = 0.5        # smoothing of the flow given by the sensors: one pulse of In in 250 ms is already 0.34 ml/s


# The error of the observer while water runs (README.md, "Less overshoot after a lot of water")
WATER_SHARE = dict(FLOWING=0.3,       # ml/s: water runs
                   LEARN_FLOW=0.5,    # ml/s reaching the block: under it nothing is learned of the heat the water takes
                   NEW_WATER_S=20.0,  # without water for this long, the next water is a new one: nothing is kept of the one before
                   SLOW_FROM_ML=10.0, SLOW_FOR_S=90.0, SLOW=0.4,      # from this much water until this long after it, the learning is slower
                   MAX=90.0)          # limit of the share, W per ml/s


class FirmwareControl(ModelControl):
    """ModelControl with what the machine adds, as written in src/core/boiler/BoilerControl.cpp: the sensor flow is smoothed here, the
    observer is given the power the relay REALLY let through since the last step, and it always starts from the probe alone.
    While water runs the error goes to the heat the water takes (m, W per ml/s) and not to d: it leaves with the water.
    share=False: the firmware 4fe860d, where d took everything (the records #205 to #209)."""

    def __init__(self, *a, share=True, **k):
        super().__init__(*a, **k)
        self.share = share

    def restart(self):
        self.x = None

    def start(self, temperature, duty):
        super().start(temperature, duty)
        self.smooth, self.m, self.got, self.since, self.sharing = 0.0, 0.0, 0.0, 1e6, False

    def go(self, temperature, flow, applied, heat_water=True, cooldown=False):
        """One step of 250 ms. applied: the part of the last step the relay was on. heat_water: False = the water is about to stop.
        cooldown: its water does not count, d takes the error (until the next water that is not the one of a cooldown)"""
        if self.x is None:
            self.start(temperature, 0.0)
            self.d = 0.0
        p, c = self.p, WATER_SHARE
        self.smooth += (flow - self.smooth) * DT / FLOW_TAU
        self.us[-1] = applied
        if not self.share:
            return self(temperature, self.smooth, None if heat_water else 0.0)
        self.ws = self.ws[1:] + [self.smooth]
        w = self.ws[0]                                       # the water that reaches the block now
        if cooldown:
            self.sharing, self.m, self.got = False, 0.0, 0.0
        elif flow > c["FLOWING"]:
            if self.since >= c["NEW_WATER_S"] or not self.sharing:
                self.m = self.got = 0.0
            self.sharing = True
            self.got += flow * DT
            self.since = 0.0
        elif self.since < 1e6:
            self.since += DT
        slow = self.sharing and self.got >= c["SLOW_FROM_ML"] and self.since < c["SLOW_FOR_S"]
        d = self.d
        self.d += self.m * w
        self.x = self.step(self.x, self.us[0], w)
        e = temperature - self.x[3]
        self.x = self.x + self.L[:4] * e
        self.d = d
        learned = self.L[4] * (c["SLOW"] if slow else 1.0) * e
        if not self.sharing or max(w, self.smooth) <= c["FLOWING"]:
            self.d = min(max(d + learned, -400.0), 400.0)
        elif w > c["LEARN_FLOW"]:
            self.m = min(max(self.m + learned / max(w, 1.0), -c["MAX"]), c["MAX"])
        # the state at the end of the dead time of the element, the flow on its way included
        x = self.x
        for k in range(1, self.nu + 1):
            late = self.ws[min(k, self.nw)]
            d_now = self.d
            self.d = d_now + self.m * late
            x = self.step(x, self.us[k], late)
            self.d = d_now
        hold = p["loss"] * (self.sp - p["Troom"]) - self.d
        if heat_water:
            hold += (p["eff"] * CP * (self.sp - p["Tin"]) - self.m) * self.smooth
        target = np.array([self.sp + min(hold, p["P"]) / self.g, self.sp, self.sp, self.sp])
        u = min(max((hold + float(self.K @ (target - x))) / p["P"], 0.0), 1.0)
        self.us = self.us[1:] + [u]
        return u
