"""Step 1: the dynamics on the feedforward series (7 runs), the cold starts (#195, #200-#202 joined), the rest #199 and the blank shots
#196 and #204, one eff per run; then the validation on the runs it has not seen (PID series, #197, #198, #203): started at the balance,
only eff is fitted. The last fit uses every run. `identify_boiler.py N` runs the fit N alone (a few minutes each)."""
import sys

import numpy as np
from scipy.optimize import minimize_scalar

from data import COLD_START, DT, joined_record, journal_record, runs, tuning_record
from identify import balance, fit
from model import DEFAULT, simulate

DYNAMICS = ["C", "fh", "tau_h", "tau_p", "du", "dw"]
SLOW = ["ks", "Cs"]


def validate(p, r, slow=0.0):
    q = {**p, "Tin": r.extra.get("Tin", p["Tin"])}

    def error(eff):
        return simulate({**q, "eff": eff}, r.duty, r.flow, balance(q, r.y[:3].mean(), slow), DT)[r.t_obs] - r.y
    eff = minimize_scalar(lambda e: np.mean(error(e) ** 2), bounds=(0.4, 1.5), method="bounded").x
    e = error(eff)
    print("  %-6s slow mass %3.0f: eff %.2f rms %.2f max %.2f" % (r.name, slow, eff, np.sqrt(np.mean(e ** 2)), np.abs(e).max()))


def after_heatup(p, cold):
    """The slow mass minus the block at the end of the cold start: #203 was made right after it"""
    s = simulate(p, cold.duty, cold.flow, [cold.y[0]] * 5, DT, full=True)[-1]
    return s[2] - s[1]


if __name__ == "__main__":
    ff, pid = runs(tuning_record("2026-11-17_ff_series")), runs(tuning_record("2026-11-17_pid_series"))
    j = {n: journal_record(n) for n in (195, 196, 197, 198, 199, 203, 204)}
    cold = joined_record(COLD_START, "cold")
    training, unseen = ff + [j[195], j[196], j[199], j[204], cold], pid + [j[197], j[198]]
    start = {"ks": 2.0, "Cs": 600.0}
    cases = (("training runs, no slow mass", training, [], {}),
             ("training runs, slow mass", training, SLOW, {}),
             ("every run, slow mass", training + unseen + [j[203]], SLOW, {}),
             # what the records hardly tell: the same fit with one value forced
             ("training runs, element 20 %", training, SLOW, {"fh": 0.2}),
             ("training runs, slow mass 1200 J/K", training, ["ks"], {"Cs": 1200.0}),
             ("training runs, slow mass 300 J/K", training, ["ks"], {"Cs": 300.0}))
    for title, records, extra, fixed in (cases if len(sys.argv) < 2 else [cases[int(sys.argv[1])]]):
        free = [k for k in DYNAMICS + extra if k not in fixed]
        p, _, out, cost = fit(records, free, fixed=fixed, per=("eff",), slow=bool(extra), tries=2, start={**start, **fixed})
        print("%s: cost %.0f" % (title, cost), {k: round(float(v), 2) for k, v in p.items()})
        print("  fit rms", {r.name: round(o[1], 2) for r, o in zip(records, out)})
        print("  eff", {r.name: round(float(o[0][0]["eff"]), 2) for r, o in zip(records, out)})
        p = {**DEFAULT, **fixed, **p}
        if records is training:
            print("  validation on the unseen runs")
            for r in unseen:
                validate(p, r)
            for slow in (0.0, after_heatup(p, cold)) if extra else (0.0,):
                validate(p, j[203], slow)
