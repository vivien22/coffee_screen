"""The fitted parameters (identify_boiler.py prints them again). eff is the value of a typical run: it moves between 0.69 and 1.14."""
from model import DEFAULT

# fitted on the training runs of identify_boiler.py (one eff per run). The MPC is given this one, but its model has no slow mass: its
# integral action takes the difference
NOMINAL = {**DEFAULT, "C": 1001.0, "fh": 0.49, "tau_h": 12.7, "tau_p": 18.0, "du": 0.0, "dw": 4.1, "ks": 2.40, "Cs": 609.0, "eff": 0.85}
# other plausible boilers, which fit nearly as well: used as the REAL boiler in the robustness tests
OTHERS = {
    "all runs": {**NOMINAL, "C": 1009.0, "fh": 0.55, "tau_h": 9.65, "tau_p": 17.7, "du": 2.9, "dw": 4.5, "ks": 2.78, "Cs": 558.0},
    "small element": {**NOMINAL, "C": 1056.0, "fh": 0.20, "tau_h": 11.5, "tau_p": 13.6, "du": 0.0, "dw": 3.35, "ks": 1.85, "Cs": 698.0},
    "large slow mass": {**NOMINAL, "C": 1064.0, "fh": 0.35, "tau_h": 12.0, "tau_p": 15.0, "du": 0.0, "dw": 3.75, "ks": 1.53, "Cs": 1200.0},
}
AFTER_HEATUP = -20.0      # the slow mass minus the block at the end of the cold start #200-#202 (-15 to -43 on these boilers)
