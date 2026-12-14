"""The fitted parameters (identify_boiler.py prints them again). eff is the value of a typical run: it moves between 0.68 and 0.96."""
from model import DEFAULT

# dynamics fitted on the feedforward series, #195 and #196 (one eff per run): the model the MPC is given
NOMINAL = {**DEFAULT, "C": 1158.0, "fh": 0.29, "tau_h": 10.1, "tau_p": 12.8, "du": 2.2, "dw": 4.2, "eff": 0.85}
# other plausible boilers, fitted on other data or with a slow mass: used as the REAL boiler in the robustness tests
OTHERS = {
    "all runs": {**NOMINAL, "C": 1170.0, "fh": 0.31, "tau_h": 8.3, "tau_p": 12.7, "du": 3.4, "dw": 3.9},
    "slow mass": {**NOMINAL, "C": 1029.0, "fh": 0.29, "tau_h": 7.4, "tau_p": 13.9, "du": 2.95, "dw": 4.6, "Cs": 1500.0, "ks": 2.26},
    "slow mass, all": {**NOMINAL, "C": 1011.0, "fh": 0.54, "tau_h": 5.7, "tau_p": 15.6, "du": 6.3, "dw": 5.2, "Cs": 1500.0, "ks": 2.74},
}
