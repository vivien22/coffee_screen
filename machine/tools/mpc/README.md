# Boiler model and LQG regulator (2026-12-14)

The regulator is an LQG: a stationary Kalman filter (element, block, probe, its filter, and an unknown power that gives the integral
action) with an LQ state feedback and a feedforward on the measured flow. Its gains are computed offline: no optimisation on line, no
horizon, no constraints, so it is not an MPC, the name it had until 2026-12-23. The folder, the names of the scripts (`check_mpc.py`) and
of what is in them (the dictionary `MPC`) keep that name, and so do the legends of the figures until they are drawn again.

The LQG is in the firmware (`src/core/boiler/BoilerControl`), with the gains computed here. The tools run on the PC. Simulation results, not
measures, unless said otherwise: the "current" regulator is the PID it replaced. What the machine did with it: "Measured with the LQG".

## Run
Needs Python with numpy, scipy and matplotlib. Every record used is in `records/`: nothing else is read.

| Script | What it does |
|---|---|
| `identify_boiler.py [n]` | fits the model in open loop, then validates it on runs it has not seen (n: that fit alone) |
| `check_loop.py [folder]` | simulated current regulator against the cold starts, the blank shots and the coffee #198, and the two figures |
| `compare.py` | current regulator, PID tuned again, LQG, anticipation, robustness, cold start |
| `simple_fix.py` | small changes of the current regulator against the LQG, and the tuning used (the dictionary `MPC`) |
| `machine_loop.py` | the loop closer to the machine: results of "On the machine" |
| `check_mpc.py` | the records made with the LQG, each with the regulator the machine had: tables and figures of "Measured with the LQG" |
| `water_share.py` | before and now, after a lot of water: results of "Less overshoot after a lot of water" |
| `share_memory.py` | `m` kept from one coffee to the next: the records replayed and the simulated loop, "Keeping `m` from one coffee to the next" |
| `fetch_trace.py` | a record of the regulator itself, step by step, from the bridge: "The trace" |
| `identify_trace.py`, `identify_rest.py` | the boiler near the setpoint, from the trace of 2026-12-30: open loop with water, rest with its disturbances |
| `trace_loop.py`, `trace_figures.py` | the closed loop on these boilers (`plants_trace.py`), other gains: "Identified again on a trace" |
| `trace_unseen.py` | the same boilers on the two records made after the fit |
| `export_firmware.py` | writes `src/core/boiler/BoilerModel.h` and the traces of `test/reference` |

**After a new identification**: put the values in `plants.py`, run `export_firmware.py`, then `test/run.sh`.

`model.py` is the boiler, `control.py` the controllers, `loop.py` the closed loop, `plants.py` the fitted parameters.

## Records
**Every record of 2026-12-14 (#195 to #214) was made with the hood of the machine OPEN.** Up to #204 with the PID, #205 to #209 with the LQG
`4fe860d`, from #210 with the LQG `7f26d2d`: the journal does not say it, the note of each file does. The results below hold for that state: the
behaviour with the hood closed is still to be checked (the losses and the slow mass are the values most likely to change).

One CSV per journal curve, `records/curve_N.csv`: lines `# key: value` first (line of the journal, date, hood, water of the tank, note), then
one line per 0.5 s. `t_s` is the end of the sample; `in_ml`, `out_ml` and `weight_g` are what came during it; `temp_c` is the temperature
shown (probe - 5 C, steps of 0.5 C, clipped at the bottom); `heat_pct` the duty of the heater. What was not noted is written `unknown`.

| File | What | Hood |
|---|---|---|
| `curve_148`, `curve_149` | coffees on the scale, Const_Flow, Auto pre-infusion, no pressure (imported for `../first_drop`) | unknown |
| `curve_181` to `curve_187` | blind basket, emptied, pressure regulation tuning (imported for `../first_drop`) | unknown |
| `curve_188` | blind basket, "full basket" (imported for `../first_drop`) | unknown |
| `curve_189` to `curve_194` | coffees, flow only (no temperature yet) | unknown |
| `curve_195` | cold start, first 120 s | open |
| `curve_196`, `curve_197` | blank shots | open |
| `curve_198` | coffee | open |
| `curve_199` | hot and at rest | open |
| `curve_200` to `curve_202` | full cold start, three curves end to end | open |
| `curve_203`, `curve_204` | blank shots, right after the heat-up and after a rest | open |
| `curve_205` | LQG: heat-up from 35 C shown, first 120 s | open |
| `curve_206` to `curve_208` | LQG: blank shots | open |
| `curve_209` | LQG: coffee, on the scale | open |
| `curve_213`, `curve_214` | LQG `7f26d2d`: heat-up from 31.5 C shown, two curves end to end (224 s) | open |
| `curve_210`, `curve_211` | LQG `7f26d2d`: two blank shots 2 to 3 min apart, tank at 25 C | open |
| `curve_223` to `curve_226` | coffees on the scale, Adaptive, between 2026-12-14 and 2026-12-19 (imported for `../first_drop`) | unknown |
| `trace_2026-12-30_121239` | LQG `6d7e643`, 4 Hz: cold start from 32.3 C (probe), 27 min of rest, warm up, coffee #11 | open |
| `trace_2026-12-30_122739` | the same day: rest, flush (48 ml), rest, warm up cut 29 s after its water by a restart | open |
| `trace_2026-12-30_123356` | after that restart: coffee #12 (85 ml in) | open |
| `2026-11-17_ff_series`, `2026-11-17_pid_series` | 7 pump runs each at 1 Hz and 0.01 C, setpoint 97 C at the probe; `_results.txt` has the settings of each run | unknown |

### The trace
The console line `t 1` makes the R4 say each step of the LQG (4 per second, off after a restart; `machine/docs/DOCUMENTATION.md`), and the bridge keeps the last 3 h.
`python fetch_trace.py --hood closed --tank 21.5 --note "..."` writes `records/trace_<date>_<time>.csv`: what the observer was given (probe at 0.01 C, power
really applied, flow, flags), the power it asked, and its `d` and `m` after the step. Its header says what each column is.

- To replay it: for each line, `restart()` if `restarted`, the setpoint, then `steps` times the step. In simulation this finds the power within 0.2 % and `d` within
  0.3 W (`test/test_machine_boiler_trace.cpp`).
- **The start of the trace is not exact.** The observer already runs when `t 1` comes, and its state (block, element, water on its way) is not in the lines: a
  replay started from the probe was off by 1.3 % of the power, by nothing after 30 s, in one simulated case. Turn it on some minutes before what is to be studied, at rest.
- A gap (counted by the tool) breaks the replay in the same way. There is one each time the journal is sent, so just after each coffee: the bridge reads it then.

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
| LQG | 3.2 (5.0) | 1.6 (2.9) | 85 s | 0/168 |
| LQG, cut 3 s before | 3.2 (5.0) | 0.6 (1.6) | 50 s | 0/168 |
| LQG, cut 6 s before | 3.2 (5.0) | 0.2 (1.3) | 25 s | 0/168 |

Right after the heat-up (slow mass 20 C colder than the block):

| Regulator | Drop | Overshoot | Back | Never |
|---|---|---|---|---|
| current | 3.9 (5.8) | 2.1 (3.8) | 220 s | 16/168 |
| current, heat cut 6 s before the end | 3.8 (5.7) | 0.6 (1.6) | 131 s | 0/168 |
| LQG | 3.4 (5.2) | 1.2 (2.2) | 66 s | 0/168 |
| LQG, cut 6 s before | 3.3 (5.2) | 0.2 (0.9) | 39 s | 0/168 |

The cut removes the feedforward only (the PID or the state feedback goes on), and assumes the end of the water is known exactly.

Cold start from 21 C (probe), time to stay within 1 C of the setpoint, on the 4 boilers: current 201 to 214 s (241 s measured on
#200-#202, which started from 32 C), LQG 133 to 137 s (0.3 C over at most).

- The overshoot after a coffee is mostly the heat stored in the element when the water stops: no regulator takes it back. Cutting early
  does about as much for it as the LQG, and the two add up.
- The drop hardly depends on the regulator: the heater is already at 100 % when the water starts. Only heating before the water changes
  it: pump delayed by 3 s, drop 1.8 C; by 5 s, 1.0 C (current regulator with the cut, nominal boiler).
- On the blank shots the cut makes the drop of the current regulator worse (5.0 to 6.1 C): it suits a low flow at the end.
- A PID tuned again on the simulation (Kp 38, Ki 0.13, Kd 680, feedforward 0.70) brings the overshoot down to 0.9 C, for a drop of 4.0 C
  and a slower cold start (278 to 323 s). Holding the integral while the water runs helps little and makes the cold start very slow
  (399 to 650 s). Both rejected.

![coffee](comparison_coffee.png)

## On the machine
`machine_loop.py` adds what the loop above leaves out: relay window of 1 s, flow counted in pulses, steps of the probe, filter as written in
the firmware, and the end of the water **predicted** (`src/core/control/WaterEnd.h`). The controller is told how long the relay was on. Same 24 boilers,
machine at rest, mean and worst. "Back" counts the cases within 0.5 C; the cold start of the PID is shorter than above only because its sag
stays just inside 1 C here (-0.96 against -1.35 C).

```
7 coffees x 24 boilers
  PID                        drop 3.6 (5.6) | overshoot 3.4 (5.6) | back 119 s, never 0/168 | relay 328 changes
  LQG                        drop 3.3 (5.0) | overshoot 1.6 (3.0) | back  94 s, never 0/168 | relay 384 changes
  LQG, end predicted         drop 3.3 (5.0) | overshoot 0.4 (1.5) | back  35 s, never 0/168 | relay 452 changes
  LQG, cut 3 s, -3 s         drop 3.3 (5.0) | overshoot 0.4 (1.5) | back  33 s, never 0/168 | relay 452 changes
  LQG, cut 3 s, +0 s         drop 3.3 (5.0) | overshoot 0.6 (1.6) | back  42 s, never 0/168 | relay 428 changes
  LQG, cut 3 s, +3 s         drop 3.3 (5.0) | overshoot 1.5 (3.0) | back  91 s, never 0/168 | relay 388 changes
  LQG, cut 6 s, -3 s         drop 3.3 (5.0) | overshoot 0.4 (1.5) | back  44 s, never 0/168 | relay 459 changes
  LQG, cut 6 s, +0 s         drop 3.3 (5.0) | overshoot 0.4 (1.5) | back  33 s, never 0/168 | relay 452 changes
  LQG, cut 6 s, +3 s         drop 3.3 (5.0) | overshoot 0.6 (1.6) | back  42 s, never 0/168 | relay 428 changes
  LQG, cut 8 s, -3 s         drop 3.3 (5.0) | overshoot 0.4 (1.4) | back  48 s, never 0/168 | relay 461 changes
  LQG, cut 8 s, +0 s         drop 3.3 (5.0) | overshoot 0.4 (1.5) | back  43 s, never 0/168 | relay 457 changes
  LQG, cut 8 s, +3 s         drop 3.3 (5.0) | overshoot 0.4 (1.6) | back  26 s, never 0/168 | relay 447 changes

3 blank shots x 24 boilers
  PID                        drop 5.3 (8.8) | overshoot 2.1 (3.1) | back 114 s, never 0/72 | relay 363 changes
  LQG                        drop 4.5 (7.7) | overshoot 1.2 (3.1) | back  92 s, never 0/72 | relay 364 changes
  LQG, end predicted         drop 5.4 (8.5) | overshoot 0.7 (2.4) | back  64 s, never 0/72 | relay 420 changes

Cold start from 21 C: within 1 C for good, highest
  PID  111 s +0.8 | 112 s +0.8 | 111 s +0.7 | 112 s +0.8
  LQG  133 s +0.4 | 136 s +0.5 | 133 s +0.5 | 132 s +0.4

Steam at 140 C (probe), nominal boiler; 1500 W drawn for 20 s at 400 s
  PID + full power  139 C after  71 s, +15.7 | after the steam: lowest -11.9, +15.8
  LQG + full power  139 C after  72 s, +15.9 | after the steam: lowest -16.0, +16.4
  LQG alone         139 C after 104 s, +0.3 | after the steam: lowest -16.6, +1.7

After the cooldown (100 s without heat, 6 pulses of the pump, from 145 C): highest, within 1 C for good
  observer kept      96.7 258 s | 96.6 226 s | 96.6 288 s | 97.0 400 s
  observer restarted 98.1 330 s | 98.3 307 s | 98.0 371 s | 98.3 400 s
```

- The predicted end does as well as the known one, and an end 3 s too early or too late costs at most 0.2 C of overshoot with 6 s.
  With the real flows of the 7 coffees and 3 blank shots the prediction is within 1 s, the target being the volume really reached.
- The flush is not cut, and the warm up of the cup was not in `4fe860d`: it made the drop about 1 C larger for hardly less overshoot.
- The relay changes state about a third more often than with the PID.
- Steam: the boiler is identified near 90 C only. The PID with full power was measured at about +5 C at 130 C, the simulation says +16:
  it is pessimistic there.
- The filter of the probe is a state of the model. The firmware uses dt / (2 + dt), the model dt / 2 (11.1 % against 12.5 % a step): the
  difference is in these results.

- The lines "end predicted" of the blank shots do not hold with the profile "Adaptive": see below, its end cannot be predicted there.

## Measured with the LQG
Firmware `4fe860d` (#205 to #209); for `7f26d2d` see the next section. Measures of 2026-12-14, hood open, tank at 22.4 C (noted for #205 to #207, taken as the same after). One coffee, three blank shots, one heat-up.

Coffee, the only one of each regulator with a temperature curve:

| | #198, PID | #209, LQG | #209 simulated, LQG | #209 simulated, PID |
|---|---|---|---|---|
| Water, duration of the pump | 107.4 ml, 47 s | 104.6 ml, 46 s | | |
| Start, lowest | 90.0, 86.5 C | 90.0, 87.0 C | 86.9 C | 86.4 C |
| Highest after | **93.5 C** | **90.5 C** | 90.3 C | 93.5 C |
| Within 0.5 C after the water | not in the curve (73 s) | 28 s | 25 s | 128 s |
| Heat in 120 s | 36.3 kJ | 32.2 kJ | 29.5 kJ | 34.0 kJ |
| `eff` | 0.89 | 0.88 | | |

- **The early cut works**: the heat goes from 49 % to 0 in one go 6.0 s before the end of the water, once, and does not come back before it.
  The regulator replayed on the measures without the cut asks 77 % on average over these seconds: the fall is the cut. Without it the simulation
  gives 92.1 C.
- The model alone: rms 0.23 C, worst 0.64 C, the best of all the records.
- One coffee against one, and #209 came after a warm up of the cup: a strong sign (3 C, with the simulation right on both), not a proof.

![coffee](measured_coffee.png)

| Blank shot | Regulator | Start | Lowest | Highest after | 120 s | Heat | `eff` |
|---|---|---|---|---|---|---|---|
| #196 | PID | 90.5 C | 85.5 C | 91.0 C | 91.0 C | 36.9 kJ | 0.84 |
| #197 | PID | 89.5 C | 82.5 C | 91.0 C | 90.5 C | 41.4 kJ | 0.97 |
| #203 | PID | 88.5 C | 80.0 C | 91.5 C | 91.5 C | 47.4 kJ | 1.14 (1.06 with a cold slow mass) |
| #204 | PID | 90.0 C | 82.5 C | 90.5 C | 90.5 C | 40.2 kJ | 0.95 |
| #206 | LQG | 90.0 C | 81.5 C | 91.5 C | 91.5 C | 45.9 kJ | 1.12 |
| #207 | LQG | 90.0 C | 83.0 C | 92.0 C | 92.0 C | 44.1 kJ | 1.03 |
| #208 | LQG | 90.0 C | 83.5 C | 92.0 C | 92.0 C | 44.4 kJ | 1.02 |

- **No early cut on #206 to #208, and there could not be one.** Without coffee the pressure never rises, so "Ramp" (6 s) and "Hold" (5 s) of
  "Adaptive" run to the end of their time. The last phase, the only one with a target volume, starts at 34 s with the target already passed
  and stops at once: nothing to predict. On the coffee #198 that phase lasted 24 s.
- The firmware does what was designed: its regulator replayed on the measures gives the recorded heat (100 % until 6 s after the water,
  then 0). The simulated loop without the cut gives 45.6 kJ for 45.9 and 41.9 for 44.1 (41.4 for 44.4 on #208), and a highest
  temperature of 92.7, 91.6 and 91.5 C for 91.5, 92.0 and 92.0.
- The drop (8.5, 7.0 and 6.5 C) and the overshoot are above the means announced (4.5 and 1.2 C without the cut): `eff`
  is above the 0.70 to 1.0 simulated. With the cut the simulation gives hardly less overshoot on these shots (0.1 C).
- Overshoot of 1.5, 2.0 and 2.0 C against 0.5 to 1.5 C with the PID (3 shots against 4, steps of 0.5 C): probably a little worse than the PID
  when nothing is cut. None of the three is back at the setpoint when the curve ends, and #207 and #208 are at their highest there.
- The model alone: rms 0.98, 0.90 and 0.87 C, worst 2.8, 2.0 and 2.1 C. A little over the known range for #206, with the known defect (the probe falls
  longer than the model).
- Rest before each shot not noted. The journal was read 18 min after the flash, so #206 and #207 came at most a quarter of an hour after the heat-up.

![blank](measured_blank.png)

Warm up of the cup (noted by the user, not in the journal): 14 to 15 s of water between #208 and #209, up to 92.6 C shown. Simulated on the 4
boilers (`eff` 0.85 to 1.1, from rest or after a blank shot), a cut 2 to 6 s before its end takes 0.1 to 0.3 C off the highest temperature
and makes the drop 0.2 to 1.0 C larger: no cut in `4fe860d`. Changed since, see the next section.

Heat-up #205, from 35 C shown (40 C at the probe; the PID record #200 started from 27 C shown):

| | #200-#202, PID | #205, LQG |
|---|---|---|
| from 40 to 80 C shown | 45 s | 51 s |
| from 40 to 88.5 C shown | 62 s | 89 s |
| then | 90.5 C, sags to 88.5 C, within 1 C for good at 241 s | 88.5 C at 120 s, still rising, end of the curve |

- The LQG cuts the power earlier (below 50 % from 61 s), gives some back (31 % at 98 s) and did not overshoot within the curve. The
  simulation announced 1 C at 114 to 118 s from this start; at 120 s it was still 1.5 C under. When it got there is not recorded.
- The model is too hot in a heat-up: up to 5.4 C on #205, 4.3 C on #200 and 5.9 C on #195 (every mass at the same temperature at the start). Not new, and the
  observer takes it as an unknown power.

![cold](measured_cold.png)

Nothing here asks for the PID back, for other gains or for a new identification. The gain on the coffee is the one announced, seen once.

## Less overshoot after a lot of water (2026-12-14)
In the firmware `7f26d2d`. **Measured on two blank shots; on a warm up only its highest temperature was noted; on a coffee nothing yet.** The rest is
computed by `water_share.py`. "Before" is `4fe860d` (`FirmwareControl(share=False)`). The numbers of "On the machine" above are those of `4fe860d` too.

Cause: the unknown power `d` of the observer winds up like the integral of a PID. In a blank shot the water takes more heat than the model
expects (`eff` 1.02 to 1.12 against 0.85), `d` takes the difference and reaches -166 to -286 W around the end of the water, then outlives it: heat for water
that no longer flows. On the coffee #209 it stays within 30 W, so there was nothing to see there.

### Measured (2026-12-14, hood open, tank at 25 C)

| Blank shot | Firmware | Start | Lowest | Highest after | Within 0.5 C after the water | Heat in 120 s | `eff` |
|---|---|---|---|---|---|---|---|
| #206 / #207 / #208 | `4fe860d` | 90.0 C | 81.5 / 83.0 / 83.5 C | 91.5 / 92.0 / 92.0 C | not in the curve | 45.9 / 44.1 / 44.4 kJ | 1.12 / 1.03 / 1.02 |
| #210 | `7f26d2d` | 90.0 C | 84.0 C | **90.0 C** | 32 s | 40.5 kJ | 0.98 |
| #211, 2 to 3 min after #210 | `7f26d2d` | 90.0 C | 84.5 C | **90.5 C** | 28 s | 39.5 kJ | 0.95 |

- **Highest 1.6 C lower on average, but not all of it comes from the firmware**: these two shots also took less heat (`eff`, warmer tank). The same
  two curves computed again with `4fe860d` give 91.2 and 91.2 C, and 90.4 and 90.6 C with `7f26d2d`: the change itself is worth 0.6 to 0.8 C there.
- `d` does what was intended. Replayed, it does not move during the water (0 W at its end, against -165 to -293 W on #206 to #208) and the share
  of the water takes the error (-20 to -22 W per ml/s). The heat is under 50 %
  one second after the water (then 39 and 24 % at most, 0 from 6 to 7 s after it until about 75 s), against 6.0 to 7.5 s.
- The smaller drop is not a merit of the regulator: the heater was at 100 % in both cases.
- The model alone: rms 0.82 and 0.73 C, worst 2.0 and 1.8 C, as on the other blank shots. No new identification needed.
- Warm up (noted by the user): highest 90.3 C shown, against 92.6 C with `4fe860d`, which started from about 92 C. The start of the new one was not
  noted: in line with the simulation from 90 C (90.3 C), not a comparison at equal start.
- #210 was made less than a quarter of an hour after the flash, its rest was not noted.

**Error corrected in the tools**: the regulator is given no flow as soon as the pump stops (`inflowMlPerSec()`), while the replay gave it the
3 ml that still come. It asked up to 100 % more than the machine for a second on #210 and #211; on #206 to #208 the heater was saturated
and hid it. With it corrected (`seen_flow()`) the replay is within 2 to 4 % rms on the five shots. The table of the curves computed again below is the corrected
one (up to 0.7 C lower than first published); the simulated loop was right.

### What changed
1. While water runs, the error goes to the heat taken by the water (`m`, W per ml/s), not to `d`: it leaves with the water.
2. From 10 ml of water until 90 s after it, `m` and `d` move at 0.4 times their speed.
3. The warm up is cut 3 s before its end.
4. In a cooldown nothing changes: `d` takes the error as before.

The measured curves computed again (the measure + what the model says of the difference of heat), highest temperature shown after the water:

| | #206 | #207 | #208 | #210 | #211 | #196 | #197 | #203 | #204 | coffee #209 | coffee #198 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| measured | 91.5 | 92.0 | 92.0 | 90.0 | 90.5 | 91.0 | 91.0 | 91.5 | 90.5 | 90.5 | 93.5 |
| before | 91.8 | 92.2 | 92.0 | 91.2 | 91.2 | 91.9 | 92.0 | 91.2 | 92.5 | 90.5 | 91.6 |
| now | 90.4 | 90.9 | 90.5 | 90.4 | 90.6 | 91.1 | 90.6 | 90.1 | 91.0 | 90.3 | 90.6 |

"Before" gives back the measures of #206 to #208 within 0.3 C, "now" those of #210 and #211 within 0.4 C. The records made with the PID (#196 to #204, #198) are
extrapolated further. The lowest temperature does not change.

![water share](water_share.png)

Simulated loop, mean and worst:

| | Drop, before | Overshoot, before | Drop, now | Overshoot, now |
|---|---|---|---|---|
| 7 coffees x 24 boilers | 3.3 (5.0) | 0.4 (1.5) | 3.3 (5.1) | 0.3 (1.0) |
| 3 blank shots x 16 boilers (`eff` 0.85 to 1.12) | 6.1 (8.5) | 1.3 (3.0) | 6.2 (8.6) | 0.3 (0.5) |
| warm up from 90 C, no cut | 4.4 (5.5) | 1.0 (1.8) | 4.5 (5.6) | 0.3 (0.9) |
| warm up from 90 C, cut 3 s | 4.8 (5.8) | 0.8 (1.7) | 4.9 (6.0) | 0.3 (0.3) |
| warm up from 90 C, cut 6 s | 5.3 (6.3) | 0.8 (1.7) | 5.4 (6.5) | 0.3 (0.3) |
| warm up from 92 C, no cut | 2.8 (3.9) | 1.4 (2.1) | 2.9 (4.1) | 0.6 (1.6) |
| warm up from 92 C, cut 3 s | 3.3 (4.4) | 1.0 (1.9) | 3.4 (4.7) | 0.3 (0.6) |
| warm up from 92 C, cut 6 s | 3.9 (5.0) | 0.9 (1.9) | 4.1 (5.3) | 0.3 (0.3) |

- A longer cut alone hardly helps the warm up: from 3 to 9 s it gains nothing and costs 1.1 to 1.3 C of drop. The cut only pays once `d` is right, and 3 s are enough.
- No cut on a blank shot: 1.1 C more drop for nothing. The drop itself cannot be reduced by the regulator, the heater is already at 100 %.
- The simulated loop is too kind (0.3 C on the blank shots): the curves computed again, with the real defects, say +0.1 to +1.1 C.
- A blank shot, a warm up and a coffee in a row: the coffee starts 0.4 C under the setpoint instead of 0.6 over, so its lowest
  temperature is 0.6 C lower (-4.3 against -3.7); its overshoot goes from 0.7 (1.6) to 0.3 (0.4).
- Cold start: unchanged (the slow speed needs 10 ml of water). After a cooldown the same (with the new way it would overshoot 0.7 to 0.9 C
  more, hence point 4). Steam right after a coffee: the same. Slowing `d` down all the time was tried: about 10 s more in a cold start.
- The speed 0.4 and the 90 s were chosen on these same records, hood open: 0.2 to 0.4 and 60 to 180 s give nearly the same.
### Heat-up with `7f26d2d` (#213 + #214, hood open)
From 31.5 C shown, followed to the end; `curve_212` (9 s) is not imported. Not a true cold start: the boiler was cooled with more than
600 ml of cold water and a fan, as for #200-#202 (PID, from 27 C) and every cold start of that day except #195 (from about 16 C).

| | #200-#202, PID | #213 + #214, LQG |
|---|---|---|
| from 40 to 80 C shown | 44 s | 50 s |
| from 40 to 88.5 C shown | 62 s | 84 s |
| from 40 C to within 1 C for good | 203 s | 87 s |
| highest, lowest after reaching 89 C | 90.5, 88.5 C | 90.5, 89.0 C |

- The LQG is slower to get near the setpoint and much sooner settled: no sag after the top.
- The model alone is too hot by up to 8 C (rms 6.3 C, a little more than on the earlier cold starts) and the simulated loop uses 83 kJ in 220 s
  against 95 measured: the known defect of the model in a heat-up, taken by the observer. Nothing asks for a new identification.


## Keeping `m` from one coffee to the next (2026-12-18, a study: NOT in the firmware)
The heat taken by the water `m` (`shareW_` in the firmware) starts again from 0 with every new water. Kept from one coffee to the next
(in the EEPROM), it would follow a slow change that the model does not know: a warmer tank (10 C warmer = about +36 W per ml/s), another
room. `share_memory.py`.

### The records replayed
`m` at the end of the water (W per ml/s), and the value the `eff` fitted on the record gives:

| | #196 | #197 | #203 | #204 | #206 | #207 | #208 | #210 | #211 | coffee #198 | coffee #209 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| tank (C) | 21.2 | 21.2 | 22.4 | 22.4 | 22.4 | 22.4 | 22.4 | 25.0 | 25.0 | 21.2 | 22.4 |
| end of the water | +7 | -23 | -40 | -23 | -54 | -32 | -28 | -22 | -20 | -7 | -3 |
| from `eff` | +2 | -31 | -73 | -26 | -70 | -47 | -46 | -33 | -27 | -11 | -9 |

- `m` still moves when the water stops: it reaches 55 to 75 % of the value of `eff`.
- The blank shots and the coffees are apart (-20 to -54 against -3 / -7), more than 10 C of tank. The blank shots alone spread by 30 at
  the same tank.
- The OPV tells them apart: 22 to 25 ml through Out for a coffee, under 1 ml for a blank shot.

### Simulated
`machine_loop.py`, 7 coffees x 12 boilers (4 boilers x `eff` 0.80 / 0.88 / 0.95), end predicted. The memory is the value `m` ends at
once it starts from it (what a mean over alike shots reaches). Drop, overshoot: mean (worst), C.

| tank | no memory | memory of the coffee before (another `eff`, another curve) | memory of blank shots (`eff` 1.05) | memory learned at a tank of 22 C |
|---|---|---|---|---|
| 15 C | 3.9, 0.3 (0.4) | 3.9, 0.3 (0.4) | 3.8, 0.4 (1.3) | 3.9, 0.3 (0.4) |
| 22 C | 3.2, 0.3 (0.4) | 3.2, 0.3 (0.3) | 3.1, 0.3 (1.1) | 3.2, 0.3 (0.4) |
| 28 C | 2.6, 0.3 (0.7) | 2.7, 0.3 (0.3) | 2.6, 0.3 (1.0) | 2.6, 0.3 (0.3) |
| 35 C | 2.0, 0.5 (1.4) | 2.2, 0.3 (0.5) | 2.0, 0.4 (1.1) | 2.0, 0.4 (0.9) |

The blank shot #207 x 12 boilers given the memory of the coffees: unchanged at 15 and 22 C; at 35 C the drop is 5.5 instead of 4.7 C
(overshoot 0.3 both).

- Learned on every water, the memory of blank shots spoils the next coffee: worst overshoot 0.4 -> 1.1 to 1.3 C.
- Learned on the coffees only (the OPV says which), it is harmless, and its use on a blank shot costs nothing but at 35 C.
- It pays only with a warm tank: at 35 C the worst overshoot goes from 1.4 to 0.5 C, for 0.2 C more drop. From 15 to 28 C nothing changes:
  the cut 6 s before the end of the water already holds the overshoot. A tank that warms slowly gets part of it (0.9 C learned at 22 C).
- Not coded: the gain is too small for an EEPROM value and its rules. To come back to it if a coffee overshoots with a warm tank.


## Identified again on a trace (2026-12-30: a study, NOTHING changed in the firmware)
Record `trace_2026-12-30_121239`, hood open, tank at 20.4 C. **Conclusion: the model in use is wrong in its values, its gains are not worth changing.**
Temperatures are those of the probe (setpoint 95 C), times count from the first heat.

The loader (`trace_record()` in `data.py`) is checked by the replay of the observer (`trace_loop.py replay`): power asked within 0.05 % rms, `d` within 0.1 W rms after 30 s
(the start is not a restart: 2.8 W rms before). In the two gaps of 7 steps the power applied is taken as the last one asked; `d` is then off by 0.7 W rms for 3 min.

### What the record says (measured)
- **Losses**: 62.6 W +- 3 W from 900 to 1640 s, for 1100 W of heater; heat given back by the boiler under 1 W. That is 0.85 W/K for a room at 21 C (not measured),
  against 0.62 in the model. The 46 W of #199 come from 2 min: 53 W over the whole curve, 62 then 46 W by halves of its first 100 s, so the two do not contradict each other.
- **Rest**: power 37 W sd (means of 1 s), probe 0.13 C sd, three quarters of the variance of the power between 20 and 60 s, mean period 27 s.
- **Cold start**: top 96.3 C at 153 s, dip 94.0 C, within 1 C for good at 212 s.

### The boiler
Fitted in open loop on the pieces with water only: this trace, 2026-11-17, 2026-12-14. At rest the power answers to the disturbances and an open loop fit is biased
(it gives 3000 J/K, the limit). Training: warm up, `ff` series, #196, #199, #204, #206, #208, #210. Unseen: coffee #11, `pid` series, #197, #198, #207, #209, #211 (only
the temperature and the slow mass at the start and `eff` fitted).

| | in use | no dead time | with a dead time | first 80 s of the cold start alone |
|---|---|---|---|---|
| C (J/K) | 1001 | 1428 (1290 to 1540) | 1750 (1600 to 1880) | 1113 |
| element share | 0.49 | 0.16 (0.03 to 0.26) | 0.03 (limit), up to 0.4 | 0.38 |
| element to block (s) | 12.7 | 14.9 (12.7 to 16.0) | 6.3 (4.4 to 7.7) | 15.9 |
| block to probe (s) | 18 | 8.9 (8.5 to 9.5) | 9.5 (8.6 to 11.4) | 9.7 |
| dead time, heat (s) | 0 | 0 | 8.5 (7.2 to 9.9) | 8.3 |
| dead time, water (s) | 4.1 | 2.9 (2.5 to 3.3) | 3.1 (2.5 to 3.5) | |
| slow mass (J/K), W/K | 609, 2.4 | 2170 (1190 to 4480), 3.9 | 2260 (1370 to 4990), 8.7 | none |
| cost, training runs | 1662 | 1287 | 1004 (without slow mass: 1867) | |
| rms, unseen: coffee #11 | 0.25 C | 0.22 C | 0.30 C | |
| rms, unseen: 2026-11-17 | 0.38 C | 0.30 C | 0.24 C | |
| rms, unseen: 2026-12-14 | 0.51 C | 0.47 C | 0.43 C | |

Values: every run. In brackets, 10 to 90 % of 30 fits on pieces drawn again; it is the spread for ONE structure, the distance between the columns is the larger doubt.

![fits](trace_fit.png)

- **Dead time of the heat: seen when cold, not settled near the setpoint.** The first 80 s of the cold start ask for 8 s (rms 0.60 to 0.25 C). With water the old records ask
  for it too (cost 2335 to 1876 on every run), but this trace does not (68 to 62, and coffee #11 gets worse). At rest the likelihood hardly moves from 0 to 6 s (2 units) and
  prefers less than 8 s (6 units).
- **No linear model gives the whole record**: over the cold start and the rest together 1.2 C rms at best (up to order 6), while each part alone is far better. The boiler acts as
  about 1000 to 1100 J/K in the cold start and 1400 to 1750 near the setpoint; the boilers fitted hot are 11 and 22 C too cold in the cold start. Convection and
  layers of cold water would do that; nothing here proves it. The boiler in use was fitted on both at once: a compromise.
- Element share: not settled (0.05 to 0.4: cost +3 %). Slow mass: needed, over 600 J/K, no upper limit (1200 to 5000: under 1 %).
- The errors are not white: autocorrelation 0.7 to 0.8 at 5 s, 0.3 to 0.5 at 10 s. The blank shots keep their old defect (the probe falls 1.5 C lower than the model).

### Why the power ripples at rest
Not a limit cycle, not the noise of the probe: **real movements of the temperature at the probe, which the regulator follows.**

- A Kalman filter with fitted disturbances (`identify_rest.py`) leaves innovations of 0.005 C, nearly white (autocorrelation 0.07 at one step). The noise of the measure is
  0.003 C, its 0.01 C steps. What moves the probe is 0.12 to 0.16 C sd with two time constants
  of about 4 s, plus a power on the block (about 45 W/sqrt(Hz), or a slow drift: the boilers do not agree).
- Simulated with these disturbances and the gains in use: 35 to 42 W sd on the 10 boilers, 53 to 75 % of the variance between 20 and 60 s, mean period 31 to 38 s. Without them: under 1 W.
- The disturbances were fitted on the same rest: this shows that they are enough, not where they come from (eddies, steam, draughts with the hood open). The loop shapes them
  (highest sensitivity 1.7 to 2.8 on most boilers), it does not create them.

![rest](trace_rest.png)

### Other gains (simulated)
Two ways. *Computed again*: the trace + what a boiler says of the difference of power; with the gains in use it gives the trace back (36.5 W, drops 5.8 and 4.2 C).
*Simulated*: the loop from the start with the disturbances; with the gains in use the drops (5.4 to 6.4 and 3.5 to 4.6 C, but 7.2 and 4.8 for the boiler fitted on the rest) and the
rest are right, the **overshoot is too low** (0.2 to 0.4 C on most of the new boilers for 0.6 measured) and the old boilers of
`plants.py` move the probe twice too much at rest (0.27 C).
**The simulated cold start is wrong** (no overshoot, 116 s; measured 1.3 C, 212 s): for it only the measure computed again is used.

240 sets were tried (5 models x `r` x `q` x `q_power`) on 8 boilers. A few, mean of the 8:

| Model, r, q (q_power 15) | Power sd | Probe sd | Warm up: drop, over, back | Coffee: drop, over, back | Cold start: over, within 1 C | Worst gain margin, delay margin |
|---|---|---|---|---|---|---|
| **in use, 2.4e-5, 1.3** | 36 W | 0.13 C | 5.8, 0.6 C, 32 s | 4.2, 0.5 C, 30 s | 1.3 C, 212 s | 1.40, 6.8 s |
| in use, 2.4e-5, 0.75 | 30 W | 0.14 C | 5.8, 0.7 C, 32 s | 4.3, 0.4 C, 31 s | 1.3 C, 218 s | 1.58, 10.6 s |
| in use, 2.4e-5, 0.4 | 25 W | 0.16 C | 5.9, 0.7 C, 32 s | 4.3, 0.3 C, 32 s | 1.0 C, 262 s | 1.80, 14.6 s |
| in use, 7e-5, 0.75 | 23 W | 0.15 C | 6.0, 0.3 C, 42 s | 4.8, 0.3 C, 37 s | 1.4 C, 259 s | 1.72, 12.7 s |
| no dead time, 7e-5, 0.4 | 18 W | 0.16 C | 6.0, 0.4 C, 38 s | 4.5, 0.5 C, 33 s | 0.7 C, 283 s | 1.68, 11.6 s |

- Less ripple does not hold the temperature better: the probe moves as much or a little more, and the block in the simulated loop as much (0.21 to 0.23 C sd for all).
- The gains computed from the new models are not better: with `r` and `q` unchanged they overshoot more (up to 1.2 C after the warm up, 1.4 C after the coffee) with thinner margins (1.17, 1.35 and 1.28); softened, they come
  back later and overshoot more on the 7 coffees of `machine_loop.py` (0.6 to 0.7 C against 0.2).
- Gain margin of the gains in use: 1.6 to 2.7, and 1.40 on the boiler that fits worst ("light, dead time"). Checked in time on three boilers: stable at 0.9 times the margin, oscillates at 1.12.

**Recommendation: no change.** If a trial is wanted, `q` 0.75 instead of 1.3 with the rest unchanged: 7 W less ripple and a little more margin, for nothing seen on the coffee; the
difference of temperature would be too small to measure. Its risk: a slow change (tank, room) is followed about 1.7 times more slowly.

### Two records made after the fit (`trace_unseen.py`)
Same day, same hood and tank: a flush, a warm up (its end is not recorded), the coffee #12. The dynamics are those above, not fitted again. *Predicted*: the measured power and
flow, the start 15 s before the water at the probe temperature and in balance, `eff` of the first warm up (flush, warm up) or of the coffee #11. *Fitted*: start and `eff`. C.

| | Measured: drop, over | in use: rms predicted, fitted (`eff`) | no dead time | dead time 8.5 s |
|---|---|---|---|---|
| flush | 3.1, 1.2 | 1.84, 0.12 (0.91, 0.85) | 2.69, 0.12 (0.90, 0.82) | 2.41, 0.14 (0.98, 0.87) |
| warm up | 7.4, not recorded | 1.53, 0.18 (0.91, 1.07) | 1.08, 0.18 (0.90, 1.01) | 0.78, 0.14 (0.98, 1.15) |
| coffee #12 | 3.9, 0.6 | 1.32, 0.31 (0.99, 1.08) | 0.58, 0.41 (1.00, 1.08) | 0.93, 0.40 (1.10, 1.20) |

- **The true predictions are poor** (worst error 1.2 to 4.1 C) and rank the boilers differently each time; with the start and `eff` fitted the three are as good, the one in use included. These
  records do not choose between the two new boilers and do not show them better than the one in use. `eff` moved by 0.1 to 0.2 in one day: it and the start state make the error, more than the dynamics.
- **The losses are not confirmed everywhere**: 66 +- 5 W in the 6 min before the flush, but 45 +- 5 W from 2 to 7 min after it, with no heat stored in the block. The fits put the slow mass
  6 to 9 C hotter than the block there, which nothing explains. 62.6 W is the value of a long rest, not a constant.
- The ripple is confirmed: 44 and 36 W sd, probe 0.15 and 0.16 C sd, 86 and 58 % of the variance of the power between 20 and 60 s (before the flush, from 2 min after it).
- Computed again with `q` 0.75: the flush does not change, the coffee #12 comes back 1 to 2 s later with 0.1 C less overshoot and 0.1 C more drop, the ripple before the flush goes from 44 to 37 W. The recommendation stays: no change.

### Steps of the setpoint, without water (`trace_steps.py`)
Same day, 12:57 to 13:24, `trace_2026-12-30_132300`: 95 to 98 and back to 95 C at the probe, twice, 6 min each. Measured: overshoot 0.88, 0.28, 0.49, 0.18 C (up, down, up, down). The steps down are within 0.3 C for good
after 118 and 119 s; the steps up reach 98 C after 83 s but leave the 0.3 C again, for good only after 348 and 253 s. The two steps up differ: 15.0 and 10.3 kJ in the first 60 s for the same step.

| Boiler, dynamics not fitted again (start fitted) | rms C, mean of the four |
|---|---|
| in use | 0.73, and only with a slow mass 30 C colder than the block before the steps up, which cannot be at rest |
| old ones of `plants.py` | 0.68 to 0.87 |
| no dead time / 4 s / 8.5 s | 0.57 / 0.50 / 0.42 |

- **Here the new boilers are better than the one in use**, with heat alone: the inertia near the setpoint is above the 1001 J/K in use. Fitted on the four steps, C is 1440 to 1470 J/K whatever the dead time.
- **The rest stays open.** Dead time: 6 s is the best, 2 to 8 s nearly as good (cost 536 to 565, 610 at 0 s). The element share goes to its limit. A fit on one half of the steps moves C from 1150 to 1670 and
  can miss the other half by 0.5 to 0.7 C.
- **Gains, computed again on the steps** (the present ones give the record back: 0.87, 0.30, 0.48, 0.20 C): those of the new boilers take at most 0.2 C off the first overshoot, nothing off the second.
  With less ripple (`q` 0.4: 44 to 50 W for 60) they are the softened gains that came back later after water. No change.

### What these records cannot tell
- One day, one coffee, one warm up, hood open, room not measured. Heat and water come together in each water event: the dead time of the heat, C and `eff` share the same errors.
- Left: the same with the hood closed (losses, and whether the ripple falls: draughts or not), with the temperature of the room noted.


## Limits
- Hood open for every temperature curve of 2026-12-14 (see Records): not checked with the hood closed.
- The relay window and the steps of the probe are simulated in `machine_loop.py` only.
- The LQG is tuned on the nominal boiler, but its own model has no slow mass. The other boilers are fitted on the same machine, so they are
  not independent.
- The overshoot after the blank shots is overestimated by about 1 C; the only coffee with a temperature curve (#198) is right within 0.5 C.

## Records that would help
1. Two or three coffees with `7f26d2d`, one of them without a warm up just before: none was made yet. And with the PID if the comparison has to be proved: there is one of each (#209 with `4fe860d`, #198), and the cut can
   only be seen on a coffee.
2. The blank shot again at rest, two or three times: how far `eff` moves by itself. Without that, #203 cannot be judged.
3. A rest with the LQG (as #199), then the same records with the hood closed.
