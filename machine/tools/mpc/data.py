"""Loads the boiler records of records/: the journal curves (0.5 C steps, 500 ms) and the 1 Hz logs of 2026-11-17 (0.01 C).

Every record becomes a Record on a DT grid: duty (0..1), net flow (ml/s) and the PROBE temperature (as the firmware sees it: after its
2 s filter). The conditions (hood, water of the tank) are the "# key: value" lines at the top of each file.
"""
import os
from dataclasses import dataclass, field

import numpy as np

DT = 0.25
HERE = os.path.dirname(os.path.abspath(__file__))
RECORDS = os.path.join(HERE, "records")
COLD_START = (200, 201, 202)    # one cold start in three curves: a start closes the curve before it and opens the next one
USUAL_TANK = 21.2                # when the tank was not measured
# the slow mass minus the block at the start, limits for the fit: at rest for #199 and #204, still cold for #203
SLOW_START = {199: (-5, 3), 203: (-40, 3), 204: (-5, 3)}
PROBE_OFFSET = 5.0              # displayed = probe - 5
OLD_IN_PULSES, NEW_IN_PULSES = 12.56, 11.81   # the 1 Hz logs were counted with the old calibration


@dataclass
class Record:
    name: str
    duty: np.ndarray            # on the DT grid
    flow: np.ndarray            # ml/s, on the DT grid
    t_obs: np.ndarray           # index on the grid of each measure
    y: np.ndarray               # measured probe temperature
    sigma: float                # standard deviation expected of the measure
    extra: dict = field(default_factory=dict)


def read_csv(name):
    """(conditions, columns) of a file of records/"""
    with open(os.path.join(RECORDS, name), encoding="utf-8") as f:
        lines = f.read().splitlines()
    about = dict(x[2:].split(": ", 1) for x in lines if x.startswith("# ") and ": " in x)
    names, *rows = [x.split(",") for x in lines if not x.startswith("#")]
    return about, dict(zip(names, np.array(rows, dtype=float).T))


def journal_curve(number):
    return read_csv("curve_%d.csv" % number)[1]


def journal_record(number):
    about, c = read_csv("curve_%d.csv" % number)
    rep = int(round(0.5 / DT))
    duty = np.repeat(c["heat_pct"] / 100.0, rep)
    flow = np.repeat(np.maximum(c["in_ml"] - c["out_ml"], 0) / 0.5, rep)
    t_obs = np.arange(len(c["temp_c"])) * rep + rep - 1
    y = c["temp_c"]
    keep = y > 20.5                                  # clipped under 20.5, 0 = no reading
    return Record("#%d" % number, duty, flow, t_obs[keep], y[keep] + PROBE_OFFSET, 0.2,
                  {"curve": c, "Tin": USUAL_TANK if about["tank_c"] == "unknown" else float(about["tank_c"]),
                   "slow": SLOW_START.get(number, (-15, 3))})


def joined_record(numbers, name):
    """Curves that follow each other without a gap, put end to end"""
    parts = [journal_record(n) for n in numbers]
    begin = np.cumsum([0] + [len(r.duty) for r in parts[:-1]])
    return Record(name, np.concatenate([r.duty for r in parts]), np.concatenate([r.flow for r in parts]),
                  np.concatenate([r.t_obs + b for r, b in zip(parts, begin)]), np.concatenate([r.y for r in parts]), 0.2)


def tuning_record(name):
    """A 1 Hz log: ms,probe,setpoint,pid_ms,ff_ms,on_ms,heater,pump,flow_in,vol_in,vol_out"""
    a = np.genfromtxt(os.path.join(RECORDS, name + ".csv"), delimiter=",", invalid_raise=False)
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
    return Record(name[11:].split("_")[0], duty, flow, t_obs, a[:, 1], 0.1, {"log": a, "time": t})


def runs(record, before=15.0, after=110.0):
    """One Record per pump run of a 1 Hz log: the thermal drift between runs (minutes) is not what a run has to explain."""
    pump = record.flow > 0.5
    starts = [i for i in np.flatnonzero(pump[1:] & ~pump[:-1]) + 1 if not pump[max(0, i - int(20 / DT)):i].any()]
    out = []
    for j, s in enumerate(starts):
        a = max(0, s - int(before / DT))
        b = min(len(record.duty), s + int(after / DT), *(starts[j + 1:j + 2] or [10 ** 9]))
        keep = (record.t_obs >= a) & (record.t_obs < b)
        out.append(Record("%s/%d" % (record.name, j + 1), record.duty[a:b], record.flow[a:b], record.t_obs[keep] - a, record.y[keep],
                          record.sigma))
    return out


def trace_record(name="trace_2026-12-30_121239"):
    """A trace of the regulator (fetch_trace.py): 4 Hz, 0.01 C, on the grid of the steps. extra holds every column on that grid, "known"
    (False: the step is not in the trace) and "t", the seconds from the first heat. In a gap the measures are left out, the power really
    applied is not known: the one asked is taken instead."""
    about, c = read_csv(name + ".csv")
    at = np.round((c["ms"] - c["ms"][0]) / 1000.0 / DT).astype(int)
    n = at[-1] + 1
    row = np.searchsorted(at, np.arange(n))             # a line stands for the steps that end with it
    lines = {k: v[row] for k, v in c.items()}
    known = np.arange(n) > at[row] - np.maximum(c["steps"][row], 1)
    before = np.searchsorted(at, np.arange(n), side="right") - 1
    duty = np.where(known, lines["applied"], c["asked"][before])
    lines.update(known=known, t=(np.arange(n) - np.argmax(duty > 0)) * DT, asked_before=c["asked"][before])
    return Record(name, duty, np.where(known, lines["flow_ml_s"], 0.0), at, c["probe_c"], 0.05,
                  {**lines, "Tin": USUAL_TANK if about["tank_c"] == "unknown" else float(about["tank_c"])})
