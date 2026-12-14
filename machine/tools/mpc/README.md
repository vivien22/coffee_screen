# Boiler model and simulated MPC (2026-12-14)

PC only: nothing here runs on the machine. Simulation results, not measures, unless said otherwise.

## Run
Needs Python with numpy, scipy and matplotlib. The journals are in `logs/` at the root of the repository (not in git; `MPC_LOGS` gives
another folder); the 1 Hz logs of 2026-11-17 are read from the branch `pid-tuning` with `git show`.

| Script | What it does |
|---|---|
| `identify_boiler.py` | fits the model in open loop, then validates it on runs it has not seen |
| `check_loop.py [folder]` | simulated current regulator against #195 to #198, and the two figures |
| `compare.py` | current regulator, PID tuned again, light MPC, anticipation, robustness, cold start |
| `simple_fix.py` | small changes of the current regulator against the MPC |

`model.py` is the boiler, `control.py` the controllers, `loop.py` the closed loop, `plants.py` the fitted parameters.

## Model
Element, block, probe, with a dead time for the heat and one for the water. C 1149 J/K, 33 % of it in the element, element to block
11 s, block to probe 13.5 s, dead times 1.9 s (heat) and 4.2 s (water), losses about 0.7 W/K.

- Validation (dynamics fixed, only the cooling by the water `eff` fitted on each run): rms 0.3 to 0.9 C, worst error 0.6 to 1.8 C.
- `eff` moves from 0.68 to 0.96 between runs. It cannot be told apart from the inlet temperature, which is not measured.
- The time constants are not unique: a model with a slow mass fits about as well (`OTHERS` in `plants.py`, used as other boilers).
- Closed loop against the measures: lowest temperature within 0.5 C, highest within 0.7 C, heat within 2 % for #196 to #198 (`eff` of
  #197 and #198 fitted on the curve itself). The cold start #195 is worse: rms 2.9 C, 3 C too high at 120 s.

![check](closed_loop_check.png)

## Results
7 measured coffee flows x 24 boilers (4 sets of dynamics, `eff` 0.70 / 0.85 / 1.0, inlet 16 / 22 C). Mean, worst case in brackets.
"Back" = median time after the end of the water to stay within 0.5 C; "never" = not within the 300 s simulated.

| Regulator | Drop | Overshoot | Back | Never |
|---|---|---|---|---|
| current | 3.7 (5.8) | 2.7 (4.9) | 247 s | 76/168 |
| current, heat cut 6 s before the end | 3.7 (5.7) | 1.0 (2.6) | 108 s | 2/168 |
| MPC | 3.4 (5.4) | 1.3 (2.6) | 76 s | 0/168 |
| MPC, cut 3 s before | 3.4 (5.3) | 0.6 (1.5) | 50 s | 0/168 |
| MPC, cut 6 s before | 3.4 (5.3) | 0.4 (1.5) | 39 s | 0/168 |

The cut removes the feedforward only (the PID or the state feedback goes on), and assumes the end of the water is known exactly.

Cold start from 16 C, time to stay within 1 C of the setpoint, on the 4 boilers: current 170 to 258 s (up to 2.3 C over), MPC 129 to
159 s (0.2 C over at most).

- The overshoot after a coffee is mostly the heat stored in the element when the water stops: no regulator takes it back. Cutting early
  does more for it than the MPC.
- The drop hardly depends on the regulator: the heater is already at 100 % when the water starts. Only heating before the water changes
  it: pump delayed by 3 s, drop 2.0 C; by 5 s, 1.1 C (current regulator, nominal boiler).
- On the blank shots the cut makes the drop of the current regulator worse (5.0 to 5.9 C): it suits a low flow at the end.
- A PID tuned again on the simulation removes the overshoot but with Ki near 0: it stays up to 2 C under the setpoint on the boilers
  with a slow mass. Holding the integral while the water runs helps little and slows the cold start. Both rejected.

![coffee](comparison_coffee.png)

## Limits
- The relay window, the jitter of the PID period and the steps of the probe are not simulated.
- The model is the one the MPC was tuned on; the other boilers are fitted on the same machine, so they are not independent.

## Records that would help
1. Machine hot and at rest for 15 to 20 min, started and stopped after 1 s: the losses and the slow mass.
2. A cold start recorded until it is stable (the record stops at 120 s, before the top).
3. The temperature of the water in the tank, by hand, at each record: it separates `eff` from the inlet temperature.
