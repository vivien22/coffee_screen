# Flow In and flow Out against the scale (2026-12-22)

What was measured on the machine that day, what it showed, and what was decided. The raw points are in
[`flow_in_out_2026-12-22.csv`](flow_in_out_2026-12-22.csv), the journal with the curves of the coffees in
[`journal_2026-12-22.txt`](journal_2026-12-22.txt), the chart in [`flow_in_2026-12-22.png`](flow_in_2026-12-22.png).

## In short

- **Out is right.** With the valve closed it agrees with the scale within 0.02 ml/s from 1.0 to 2.3 ml/s and from 3 to 11 bar.
- **In is wrong, in three ways.** It reads too little under 2.5 ml/s (0.16 to 0.21 ml/s missing under 2 ml/s), 2 to 4 % too much
  from 3 to 5.3 ml/s, and about 0.1 ml/s less again against 8 to 11 bar than against no pressure.
- **In is now corrected** (commit `dda124c`): `real = 0.906 x read + 0.266 ml/s + 0.0159 ml/s per bar over 5 bar`, only while the
  sensor gives pulses.
- **The cup without the scale gains little from it**: about 0.8 g of mean error on 7 coffees (3.1 g to 2.3 g). The floor with these
  sensors is 2 to 3 g.
- **Weighing through the grouphead needs a cold boiler.** Hot, with no pressure, part of the water leaves as steam.

## How it was measured

Three console steps were written for it. Each runs the pump at one level for 30 s and counts the last 25 s.

| Step | Valve | Where the water goes | What it compares |
|---|---|---|---|
| `c flow [level]` | closed | back to the tank through the OPV | In against Out (the same water) |
| `c flow [level] scale` | closed | the return hose of the OPV, into a container on the scale | In, Out and the scale |
| `c flow [level] open` | open | no portafilter, a container on the scale under the grouphead | In and the scale, without pressure |

- Cold water, boiler off, for every point that was kept.
- The first run after a change of the setup was discarded each time (a hose or a boiler that fills).
- The user checked the scale with the full container on it: the same weight for the same object.
- With the valve closed the flow and the pressure rise together (the pump is the limit: 2.3 ml/s against 11 bar). No point exists at
  a high flow against a high pressure. A weighed run with a portafilter was proposed and refused (too complicated).

## The measurements

In is the flow read with 11.81 pulses/ml, without correction.

### Valve closed, weighed

| Pump | Pressure | In (ml/s) | Out (ml/s) | Scale (g/s) | Scale - In | Scale - Out |
|---|---|---|---|---|---|---|
| 85 % | 11.4 bar | 2.16 | 2.31 | 2.32 | 0.16 | 0.01 |
| 80 % | 10.9 bar | 2.07 | 2.22 | 2.23 | 0.16 | 0.01 |
| 75 % | 9.9 bar | 1.90 | 2.06 | 2.07 | 0.17 | 0.01 |
| 70 % | 8.6 bar | 1.69 | 1.86 | 1.86 | 0.17 | 0.00 |
| 65 % | 6.9 bar | 1.41 | 1.63 | 1.58 | 0.17 | -0.05 |
| 60 % | 5.5 bar | 1.20 | 1.38 | 1.38 | 0.18 | 0.00 |
| 57 % | 4.4 bar | 1.00 | 1.19 | 1.20 | 0.20 | 0.01 |
| 54 % | 3.4 bar | 0.81 | 1.03 | 1.01 | 0.20 | -0.02 |
| 52 % | 2.5 bar | 0.63 | 0.92 | 0.84 | 0.21 | -0.08 |

The series without the scale, run just before, gave the same picture: Out = 0.92 x In + 0.30 ml/s from 0.7 to 2.4 ml/s.

### Valve open, weighed (no pressure)

| In (ml/s) | Scale (g/s) | Scale - In |
|---|---|---|
| 1.17 | 1.33 | 0.16 |
| 1.30 | 1.48 | 0.18 |
| 1.60 | 1.70 | 0.10 |
| 1.61 | 1.70 | 0.09 |
| 1.83 | 1.90 | 0.07 |
| 1.89 | 1.96 | 0.07 |
| 2.10 | 2.15 | 0.05 |
| 2.88 | 2.82 | -0.06 |
| 3.52 | 3.46 | -0.06 |
| 4.61 | 4.54 | -0.07 |
| 4.67 | 4.45 | -0.22 |
| 5.28 | 5.05 | -0.23 |

The two runs at 70 % (4.61 and 4.67) do not agree with each other: at a high flow the scatter is 2 to 3 %.

### The effect of the pressure

In at the same flow, with and without pressure (the open valve values are read between its points):

| In (ml/s) | Pressure, valve closed | Missing, valve closed | Missing at 0 bar | Difference |
|---|---|---|---|---|
| 1.2 to 1.3 | 5.5 bar | 0.18 | 0.16 to 0.18 | 0 |
| 1.6 | 8 bar | 0.17 | 0.09 | 0.08 |
| 1.8 to 1.9 | 9.5 bar | 0.17 | 0.07 | 0.10 |
| 2.1 | 11 bar | 0.16 | 0.05 | 0.11 |

Nothing up to 5 or 6 bar, then about 0.1 ml/s. A likely cause, not measured: the vibrating pump works with harder strokes against
the pressure, and a turbine reads a pulsed flow badly.

### The OPV

- It lets water back well under its opening pressure: 1 ml/s from 4.5 bar with the valve closed (about 0.34 ml/s per bar from the
  first bar, before the user tightened it again).
- After the tightening the pressure with the valve closed went from 10.8 bar (morning) to 11.4 bar (midday) at 85 %.
- `c opv 10 save`, valve closed during the rests: 10.8 then 11.0 to 11.2 bar, mean 11.07. With the valve OPEN during the rests
  (commit `b89779b`): 10.8 to 11.0 bar, mean 10.95, and the first measurement is no longer lower. The OPV did not close again
  between two measurements while the pressure stayed on it.
- Later: lowered by the owner on 2026-12-23, 10.51 bar stored (read on 2026-12-26); opened, cleaned and set again on 2026-12-29,
  10.71 bar stored. It still lets water back from the first bar (coffees #9 and #10, `docs/TRIALS.md`).

## The correction of In

Least squares on the 21 weighed points (`tools/flow/flow_in_correction.py`, which also draws the chart):

    real = 0.906 x read + 0.266 ml/s + 0.0159 ml/s x max(0, bar - 5)

| | Error before (rms / max) | Error after (rms / max) |
|---|---|---|
| Valve closed, 9 points | 0.18 / 0.21 ml/s | 0.01 / 0.03 ml/s |
| Valve open, 12 points | 0.13 / 0.23 ml/s | 0.04 / 0.10 ml/s |

- The line does not go through zero: it is applied only to an update of the sensor that has pulses (no pulse, no water).
- When the pressure cannot be trusted the line alone applies.
- The old factor 12.56 pulses/ml (2026-11-19) would be better over 4 ml/s and worse under: no single factor fits.
- Checked after the flash, valve open, boiler still cool: 3.49 ml/s for 3.50 g/s, and 1.79 ml/s for 1.80 g/s.
- **Not verified**: under 1.2 ml/s without pressure, over 5.3 ml/s, and a high flow against a high pressure.

![The error of In before and after the correction](flow_in_2026-12-22.png)

### Slow flows, 2026-12-30

`c flow [level] scale` after coffee #16, valve closed. In is here what the machine gave, WITH the correction above:

| Pump | Pressure | In (ml/s) | Out (ml/s) | Scale (g/s) |
|---|---|---|---|---|
| 55 % | 3.8 to 4.4 bar | 0.17 | 0.41 | 0.42 |
| 58 % | 4.5 to 4.9 bar | 0.25 | 0.41 | 0.44 |
| 63 % | 6.3 to 6.6 bar | 0.51 | 0.54 | 0.55 |
| 68 % | 8.1 to 8.2 bar | 0.69 | 0.65 | 0.66 |
| 73 % | 9.7 to 10.0 bar | 0.82 | 0.75 | 0.73 |
| 58 % again | 4.2 to 5.0 bar | 0.27 | 0.42 | 0.47 |

Under about 0.34 ml/s read, some updates of 250 ms have no pulse, and they lost the offset. Since that day they get it at the next pulse,
if they lasted 1 s at most (`FlowInGap`, `FLOW_IN_GAP_MAX_MS`): worked out again from these volumes, 0.36 ml/s at 55 % and 0.40 at 58 %.
Not weighed again with the new firmware yet. The pressure term, a little too high at these flows, was left as it is.

## What it changes for the cup without the scale

Seven coffees weighed by the scale were in the journal (#231 to #237, profile Adaptive). Each was predicted from the six others.

| Method | Mean error | Worst |
|---|---|---|
| As before (In - Out since 1 bar, less a fixed loss) | 3.1 g | 6.2 g |
| A loss that depends on the duration (15 ml - 0.30 ml/s since 1 bar) | 2.6 g | 5.0 g |
| In corrected, fixed loss | 2.3 g | 5.4 g |
| In corrected, loss that depends on the duration | 2.5 g | 5.0 g |

- **The loss does fall with the duration** (about 0.3 ml per second), but most of that was the error of In, which adds up with
  the time. Once In is corrected the term falls to 0.14 ml/s and brings nothing more. It was not kept.
- **Seven coffees cannot tell these methods apart**: they differ by less than 1 g. About twenty weighed coffees are needed.
- **The dissolved coffee does not explain what is left.** During the main phase the scale gets about 0.36 ml/s more than
  In - Out, nearly constant whatever the flow, the pressure or its fall. Dissolved coffee would have to be 18 % of the cup. The
  cause is not known; the main phase runs at 3 to 5 bar with the pump pushing hard, a case the tests did not reproduce.
- `barloss` and the learned loss were set with the old In. The scale corrects the loss by itself; `barloss` (about 4 ml, expected
  near 5.5) is to be looked at again on new coffees.

## A trap: weighing through the grouphead with the boiler hot

Eight runs of `c flow [level] open` were made later with the boiler at 90 °C. The scale read 0.2 to 0.9 g/s less than In, without
any rule (the same 60 % that gave 3.49 / 3.50 gave 3.43 / 2.50). The user saw the reason: water first, then steam at the grouphead.
With no pressure the water boils on the heater and part of it is never weighed. Out also counted a few millilitres at 0 bar in
those runs.

- These eight points are in the CSV, marked as not kept. They say nothing about the correction.
- It does not happen in an extraction: the puck puts the boiler under pressure, and water does not boil at 90 to 100 °C then.
- `c flow [level] scale` is safe with a hot boiler: the water of the OPV return never goes through it.

## What is left to do

- Weighed coffees with the corrected In, then `barloss` looked at again.
- One or two points of `c flow 45 open` with a cold boiler, for the flows under 1.2 ml/s without pressure.
- The 0.36 ml/s that the scale gets over In - Out during a coffee: not explained.
