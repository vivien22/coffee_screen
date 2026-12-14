# Boiler model and simulated MPC (2026-12-14)

PC only: nothing here runs on the machine. Simulation results, not measures, unless said otherwise.

## Run
Needs Python with numpy, scipy and matplotlib. Every record used is in `records/`: nothing else is read.

| Script | What it does |
|---|---|
| `identify_boiler.py [n]` | fits the model in open loop, then validates it on runs it has not seen (n: that fit alone) |
| `check_loop.py [folder]` | simulated current regulator against the cold starts, the blank shots and the coffee #198, and the two figures |
| `compare.py` | current regulator, PID tuned again, light MPC, anticipation, robustness, cold start |
| `simple_fix.py` | small changes of the current regulator against the MPC |

`model.py` is the boiler, `control.py` the controllers, `loop.py` the closed loop, `plants.py` the fitted parameters.

## Records
**Every record of 2026-12-14 (#195 to #204) was made with the hood of the machine OPEN.** The results below hold for that state: the
behaviour with the hood closed is still to be checked (the losses and the slow mass are the values most likely to change).

One CSV per journal curve, `records/curve_N.csv`: lines `# key: value` first (line of the journal, date, hood, water of the tank, note), then
one line per 0.5 s. `t_s` is the end of the sample; `in_ml`, `out_ml` and `weight_g` are what came during it; `temp_c` is the temperature
shown (probe - 5 C, steps of 0.5 C, clipped at the bottom); `heat_pct` the duty of the heater. What was not noted is written `unknown`.

| File | What | Hood |
|---|---|---|
| `curve_189` to `curve_194` | coffees, flow only (no temperature yet) | unknown |
| `curve_195` | cold start, first 120 s | open |
| `curve_196`, `curve_197` | blank shots | open |
| `curve_198` | coffee | open |
| `curve_199` | hot and at rest | open |
| `curve_200` to `curve_202` | full cold start, three curves end to end | open |
| `curve_203`, `curve_204` | blank shots, right after the heat-up and after a rest | open |
| `2026-11-17_ff_series`, `2026-11-17_pid_series` | 7 pump runs each at 1 Hz and 0.01 C, setpoint 97 C at the probe; `_results.txt` has the settings of each run | unknown |

A new record: `python import_journal.py journal.txt 205 --date 2026-12-20 --hood closed --tank 21.5 --note "blank shot, 20 min at rest"`, then add
its number in `identify_boiler.py`. To compare the hood closed, make the same records again: full cold start, rest, blank shot, coffee.

## Model
Element, block, probe, a slow mass hung on the block, a dead time for the heat and one for the water. Nominal: C 1001 J/K, 49 % of it in
the element, element to block 12.7 s, block to probe 18 s, dead times 0 s (heat) and 4.1 s (water), slow mass 609 J/K behind 2.4 W/K
(about 4 min). Losses 0.62 W/K, about 46 W at 90 C shown: measured on #199 (hot and at rest).

- The slow mass is needed: without it the cost of the fit is 8 times larger (29670 against 3706) and the full cold start #200-#202 is at
  4.0 C rms instead of 0.7.
- The share of the element and the size of the slow mass are badly known: 20 % of element or a slow mass of 1200 J/K fit nearly as well
  (cost 3823 and 3864). They are the other boilers of `plants.py`. 300 J/K is ruled out (7633).
- The element starts at the balance (`balance()` in `identify.py`). Left free, it took impossible values and hid the errors.
- Validation (dynamics fixed, only the cooling by the water `eff` fitted on each run): rms 0.3 to 1.1 C, worst error 0.8 to 2.0 C.
- Closed loop against the measures, `eff` fitted on each shot: lowest temperature within 1.1 C, heat within 2 %. The highest temperature
  is within 0.8 C for the coffee #198 and for #203, but 0.6 to 1.2 C too high after the other blank shots.
- Cold start #200-#202: top 90.4 C for 90.5 measured, then the same heat as measured (8 to 14 %). The first minute is up to 4.3 C too hot.
  #195 is worse (rms 4.3 C).

![check](closed_loop_check.png)

## The blank shots
The same shot four times (131 to 132 ml, same flow). Tank at 21.2 C for the first two, 22.4 C for the others. `eff` with the nominal boiler.

| Shot | State | Start | Drop | Heat in 120 s | `eff` |
|---|---|---|---|---|---|
| #196 | | 90.5 C | 5.0 C | 36.9 kJ | 0.84 |
| #197 | | 89.5 C | 7.0 C | 41.4 kJ | 0.97 |
| #203 | right after the heat-up | 88.5 C | 8.5 C | 47.4 kJ | 1.06 |
| #204 | 19 to 24 min at rest | 90.0 C | 7.5 C | 40.2 kJ | 0.95 |

- For #203 the slow mass is 20 C colder than the block at the start, as at the end of the cold start. With it at rest `eff` would be 1.14.
- The cold slow mass explains much of the extra heat of #203, but not all of its drop.
- #204 fell between the two predictions made before it (drop 5 C and 38 kJ if `eff` was back to 0.85, 8 C and 43 kJ if it stayed at 1.05): one
  shot does not settle whether the heat-up raises `eff`.
- #204 and #197 are alike and #196 is the one apart: the gap between rested shots (0.84 to 0.97) is as large as the gap from #204 to
  #203. Its cause is unknown. The inlet does not explain it.
- On #197, #203 and #204 the probe keeps falling from 20 to 40 s while the model already recovers (up to 2 C of error): one constant
  `eff` per shot is too simple.

## Results
7 measured coffee flows x 24 boilers (4 sets of dynamics, `eff` 0.70 / 0.85 / 1.0, inlet 16 / 22 C). Mean, worst case in brackets.
"Back" = median time after the end of the water to stay within 0.5 C; "never" = not within the 300 s simulated.

Machine at rest:

| Regulator | Drop | Overshoot | Back | Never |
|---|---|---|---|---|
| current | 3.7 (5.6) | 3.1 (5.0) | over 250 s | 87/168 |
| current, heat cut 6 s before the end | 3.6 (5.5) | 1.4 (2.7) | 121 s | 0/168 |
| MPC | 3.2 (5.0) | 1.6 (2.9) | 85 s | 0/168 |
| MPC, cut 3 s before | 3.2 (5.0) | 0.6 (1.6) | 50 s | 0/168 |
| MPC, cut 6 s before | 3.2 (5.0) | 0.2 (1.3) | 25 s | 0/168 |

Right after the heat-up (slow mass 20 C colder than the block):

| Regulator | Drop | Overshoot | Back | Never |
|---|---|---|---|---|
| current | 3.9 (5.8) | 2.1 (3.8) | 220 s | 16/168 |
| current, heat cut 6 s before the end | 3.8 (5.7) | 0.6 (1.6) | 131 s | 0/168 |
| MPC | 3.4 (5.2) | 1.2 (2.2) | 66 s | 0/168 |
| MPC, cut 6 s before | 3.3 (5.2) | 0.2 (0.9) | 39 s | 0/168 |

The cut removes the feedforward only (the PID or the state feedback goes on), and assumes the end of the water is known exactly.

Cold start from 21 C (probe), time to stay within 1 C of the setpoint, on the 4 boilers: current 201 to 214 s (241 s measured on
#200-#202, which started from 32 C), MPC 133 to 137 s (0.3 C over at most).

- The overshoot after a coffee is mostly the heat stored in the element when the water stops: no regulator takes it back. Cutting early
  does about as much for it as the MPC, and the two add up.
- The drop hardly depends on the regulator: the heater is already at 100 % when the water starts. Only heating before the water changes
  it: pump delayed by 3 s, drop 1.8 C; by 5 s, 1.0 C (current regulator with the cut, nominal boiler).
- On the blank shots the cut makes the drop of the current regulator worse (5.0 to 6.1 C): it suits a low flow at the end.
- A PID tuned again on the simulation (Kp 38, Ki 0.13, Kd 680, feedforward 0.70) brings the overshoot down to 0.9 C, for a drop of 4.0 C
  and a slower cold start (278 to 323 s). Holding the integral while the water runs helps little and makes the cold start very slow
  (399 to 650 s). Both rejected.

![coffee](comparison_coffee.png)

## Limits
- Hood open for every temperature curve of 2026-12-14 (see Records): not checked with the hood closed.
- The relay window, the jitter of the PID period and the steps of the probe are not simulated.
- The MPC is tuned on the nominal boiler, but its own model has no slow mass. The other boilers are fitted on the same machine, so they are
  not independent.
- The overshoot after the blank shots is overestimated by about 1 C; the only coffee with a temperature curve (#198) is right within 0.5 C.

## Records that would help
1. More coffees with the temperature curve: the overshoot the cut should remove is checked on one coffee only.
2. The blank shot again at rest, two or three times: how far `eff` moves by itself. Without that, #203 cannot be judged.
3. The same records with the hood closed.
