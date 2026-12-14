"""The fitted parameters (identify_boiler.py prints them again). eff is the value of a typical run: it moves between 0.68 and 0.96."""
from model import DEFAULT

# dynamics fitted on the feedforward series, #195 and #196 (one eff per run): the model the MPC is given
NOMINAL = {**DEFAULT, "C": 1149.0, "fh": 0.33, "tau_h": 11.0, "tau_p": 13.5, "du": 1.9, "dw": 4.2, "eff": 0.85}
# other plausible boilers, fitted on other data or with a slow mass: used as the REAL boiler in the robustness tests
OTHERS = {
    "all runs": {**NOMINAL, "C": 1167.0, "fh": 0.32, "tau_h": 9.2, "tau_p": 13.1, "du": 2.9, "dw": 3.8},
    "slow mass": {**NOMINAL, "C": 1031.0, "fh": 0.29, "tau_h": 7.4, "tau_p": 13.9, "du": 2.9, "dw": 4.6, "Cs": 1500.0, "ks": 2.14},
    "slow mass, all": {**NOMINAL, "C": 995.0, "fh": 0.58, "tau_h": 5.9, "tau_p": 16.1, "du": 6.3, "dw": 5.4, "Cs": 1500.0, "ks": 2.87},
}
