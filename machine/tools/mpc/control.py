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
    """Light MPC: the model runs along (observer), a Kalman gain corrects it with the probe, an unknown power d (W) gives the integral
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


class FirmwareControl(ModelControl):
    """ModelControl with what the machine adds, as written in src/heating/BoilerControl.cpp: the sensor flow is smoothed here, the
    observer is given the power the relay REALLY let through since the last step, and it always starts from the probe alone."""

    def restart(self):
        self.x = None

    def go(self, temperature, flow, applied, heat_water=True):
        """One step of 250 ms. applied: the part of the last step the relay was on. heat_water: False = the water is about to stop"""
        if self.x is None:
            self.start(temperature, 0.0)
            self.d, self.smooth = 0.0, 0.0
        self.smooth += (flow - self.smooth) * DT / FLOW_TAU
        self.us[-1] = applied
        return self(temperature, self.smooth, None if heat_water else 0.0)
