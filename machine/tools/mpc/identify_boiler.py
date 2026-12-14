"""Step 1: the dynamics on the feedforward series (7 runs), #195 and #196, one eff per run; then the validation on the runs it has not
seen (PID series, #197, #198): started at the balance, only eff is fitted. The last fit uses every run."""
import numpy as np
from scipy.optimize import minimize_scalar

from data import DT, journal_record, runs, tuning_record
from identify import fit
from model import DEFAULT, simulate

DYNAMICS = ["C", "fh", "tau_h", "tau_p", "du", "dw"]


def balance(p, T):
    return [T + p["loss"] * (T - p["Troom"]) * p["tau_h"] / (p["C"] * p["fh"]), T, T, T, T]


def validate(p, r):
    def error(eff):
        return simulate({**p, "eff": eff}, r.duty, r.flow, balance(p, r.y[:3].mean()), DT)[r.t_obs] - r.y
    eff = minimize_scalar(lambda e: np.mean(error(e) ** 2), bounds=(0.4, 1.3), method="bounded").x
    e = error(eff)
    print("  %-6s eff %.2f rms %.2f max %.2f" % (r.name, eff, np.sqrt(np.mean(e ** 2)), np.abs(e).max()))


if __name__ == "__main__":
    ff, pid = runs(tuning_record("ff_series_live")), runs(tuning_record("pid_series_live"))
    j = {n: journal_record(n) for n in (195, 196, 197, 198)}
    training, unseen = ff + [j[195], j[196]], pid + [j[197], j[198]]
    for title, records, extra, fixed, slow in (("training runs", training, [], {}, False),
                                               ("training runs, slow mass", training, ["ks"], {"Cs": 1500.0}, True),
                                               ("every run", training + unseen, [], {}, False),
                                               ("every run, slow mass", training + unseen, ["ks"], {"Cs": 1500.0}, True)):
        p, _, out, _ = fit(records, DYNAMICS + extra, fixed=fixed, per=("eff",), slow=slow, tries=2)
        print(title, {k: round(float(v), 2) for k, v in p.items()})
        print("  fit rms", {r.name: round(o[1], 2) for r, o in zip(records, out)})
        if records is training:
            print("  validation on the unseen runs")
            for r in unseen:
                validate({**DEFAULT, **fixed, **p}, r)
