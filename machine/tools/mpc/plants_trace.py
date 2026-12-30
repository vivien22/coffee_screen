"""The boilers fitted near the setpoint on 2026-12-30 (identify_trace.py, identify_rest.py) and the gains studied with them (trace_loop.py).
NOT in use: the firmware is made from plants.py. No value here is the "true" one: they are boilers the records do not tell apart."""
from plants import NOMINAL, OTHERS

LOSS = 62.5 / (95.0 - 21.0)      # W/K, rest of the trace, 900 to 1640 s

HOT = {**NOMINAL, "loss": LOSS}
NEW = {
    "no dead time": {**HOT, "C": 1428.0, "fh": 0.16, "tau_h": 14.9, "tau_p": 8.9, "du": 0.0, "dw": 2.9, "ks": 3.9, "Cs": 2174.0},
    "dead time 4 s": {**HOT, "C": 1532.0, "fh": 0.03, "tau_h": 10.5, "tau_p": 8.5, "du": 4.0, "dw": 3.3, "ks": 5.4, "Cs": 1769.0},
    "dead time 8.5 s": {**HOT, "C": 1750.0, "fh": 0.03, "tau_h": 6.3, "tau_p": 9.5, "du": 8.5, "dw": 3.1, "ks": 8.7, "Cs": 2264.0},
    "light, dead time": {**HOT, "C": 1250.0, "fh": 0.16, "tau_h": 5.35, "tau_p": 14.0, "du": 7.2, "dw": 3.1, "ks": 6.0, "Cs": 1405.0},
    "2026-12-30 alone": {**HOT, "C": 1576.0, "fh": 0.58, "tau_h": 14.0, "tau_p": 15.9, "du": 4.2, "dw": 4.2, "ks": 4.8, "Cs": 5000.0},
    "from the rest": {**HOT, "C": 1622.0, "fh": 0.10, "tau_h": 13.0, "tau_p": 2.3, "du": 0.0, "dw": 3.1, "ks": 6.0, "Cs": 2300.0},
}
# the cold start alone, first 310 s: this boiler is wrong near the setpoint, the ones above are wrong in a cold start
COLD = {**HOT, "C": 1040.0, "fh": 0.87, "tau_h": 1.0, "tau_p": 23.9, "du": 7.3, "ks": 2.45, "Cs": 5000.0}
OLD = {"in use": NOMINAL, **{"old, " + k: v for k, v in OTHERS.items()}}
