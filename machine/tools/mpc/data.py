"""Loads the boiler records: the journal curves (0.5 C steps, 500 ms) and the 1 Hz logs of the pid-tuning branch (0.01 C).

Every record becomes a Record on a DT grid: duty (0..1), net flow (ml/s) and the PROBE temperature (as the firmware sees it: after its
2 s filter). The logs/ folder is not in git: give its path with MPC_LOGS when the script runs from another worktree.
"""
import io
import os
import re
import subprocess
from dataclasses import dataclass, field

import numpy as np

DT = 0.25
HERE = os.path.dirname(os.path.abspath(__file__))
LOGS = os.environ.get("MPC_LOGS", os.path.join(HERE, "..", "..", "..", "logs"))
# the first one has #196 to #198 only: #195 is in the other two
JOURNALS = ("journal_blank_and_coffee_2026-12-14.txt", "journal_cold_start_2026-12-14.txt", "journal_blank_shot_2026-12-14.txt",
            "journal_hot_rest_2026-12-14.txt", "journal_full_cold_start_2026-12-14.txt",
            "journal_blank_after_heatup_2026-12-14.txt", "journal_blank_after_rest_2026-12-14.txt")
COLD_START = (200, 201, 202)    # one cold start in three curves: a start closes the curve before it and opens the next one
TANK = {203: 22.4, 204: 22.4}   # water of the tank, measured; 21.2 C for the other curves of 2026-12-14
# the slow mass minus the block at the start, limits for the fit: at rest for #199 and #204, still cold for #203
SLOW_START = {199: (-5, 3), 203: (-40, 3), 204: (-5, 3)}
PROBE_OFFSET = 5.0              # displayed = probe - 5
OLD_IN_PULSES, NEW_IN_PULSES = 12.56, 11.81   # the pid-tuning logs were counted with the old calibration


@dataclass
class Record:
    name: str
    duty: np.ndarray            # on the DT grid
    flow: np.ndarray            # ml/s, on the DT grid
    t_obs: np.ndarray           # index on the grid of each measure
    y: np.ndarray               # measured probe temperature
    sigma: float                # standard deviation expected of the measure
    extra: dict = field(default_factory=dict)


def journal_curve(number):
    for name in JOURNALS:
        with open(os.path.join(LOGS, name)) as f:
            for line in f:
                if line.startswith("CURVE #%d " % number):
                    parts = line.strip().split(" | ")[1:]
                    return {p.split()[0]: np.array([float(x) for x in p.split()[1].split(",")]) for p in parts}
    raise KeyError(number)


def journal_record(number):
    c = journal_curve(number)
    rep = int(round(0.5 / DT))
    duty = np.repeat(c["heat"] / 100.0, rep)
    flow = np.repeat(np.maximum(c["in"] - c["out"], 0) / 10.0 / 0.5, rep)
    t_obs = np.arange(len(c["temp"])) * rep + rep - 1
    y = c["temp"] / 10.0
    keep = y > 20.5                                  # clipped under 20.5, 0 = no reading
    return Record("#%d" % number, duty, flow, t_obs[keep], y[keep] + PROBE_OFFSET, 0.2,
                  {"curve": c, "Tin": TANK.get(number, 21.2), "slow": SLOW_START.get(number, (-15, 3))})


def joined_record(numbers, name):
    """Curves that follow each other without a gap, put end to end"""
    parts = [journal_record(n) for n in numbers]
    begin = np.cumsum([0] + [len(r.duty) for r in parts[:-1]])
    return Record(name, np.concatenate([r.duty for r in parts]), np.concatenate([r.flow for r in parts]),
                  np.concatenate([r.t_obs + b for r, b in zip(parts, begin)]), np.concatenate([r.y for r in parts]), 0.2)


def tuning_record(name):
    """A log of the pid-tuning branch, 1 Hz: ms,probe,setpoint,pid_ms,ff_ms,on_ms,heater,pump,flow_in,vol_in,vol_out"""
    raw = subprocess.run(["git", "show", "pid-tuning:tuning/data/%s.csv" % name], cwd=HERE, check=True, capture_output=True).stdout
    a = np.genfromtxt(io.BytesIO(raw), delimiter=",", invalid_raise=False)
    back = np.flatnonzero(np.diff(a[:, 0]) < 0)
    if len(back):
        a = a[back[-1] + 1:]                          # the board was reset: keep the last part
    t = (a[:, 0] - a[0, 0]) / 1000.0
    grid = np.arange(0, t[-1], DT)
    duty = np.interp(grid, t, a[:, 5]) / 1000.0
    vol = a[:, 9].copy()
    step = np.diff(vol, prepend=vol[0])
    step[step < 0] = 0                                # the volume is reset at each run
    total = np.interp(grid, t, np.cumsum(step)) * OLD_IN_PULSES / NEW_IN_PULSES
    flow = np.diff(total, append=total[-1]) / DT
    t_obs = np.minimum(np.round(t / DT).astype(int), len(grid) - 1)
    return Record(name, duty, flow, t_obs, a[:, 1], 0.1, {"log": a, "time": t})


def runs(record, before=15.0, after=110.0):
    """One Record per pump run of a pid-tuning log: the thermal drift between runs (minutes) is not what a run has to explain."""
    pump = record.flow > 0.5
    starts = [i for i in np.flatnonzero(pump[1:] & ~pump[:-1]) + 1 if not pump[max(0, i - int(20 / DT)):i].any()]
    out = []
    for j, s in enumerate(starts):
        a = max(0, s - int(before / DT))
        b = min(len(record.duty), s + int(after / DT), *(starts[j + 1:j + 2] or [10 ** 9]))
        keep = (record.t_obs >= a) & (record.t_obs < b)
        out.append(Record("%s/%d" % (record.name[:3], j + 1), record.duty[a:b], record.flow[a:b], record.t_obs[keep] - a, record.y[keep],
                          record.sigma))
    return out
