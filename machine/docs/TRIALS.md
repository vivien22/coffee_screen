# Trials of 2026-12-27

What was tried of the functions added since 2026-12-24, and what is left. Firmware of these trials: R4 `5ecbea7`, bridge `b1b7366`.
The machine now runs R4 `5789c94` and bridge `f769f78`: what came between (the cleaning program, the water of the flush on the screen, the defaults by a 3 s hold)
is tried on the PC only.

- **Machine:** the real one, driven by the console line `g` through the bridge. Boiler off, no coffee, no scale.
- **Simulator:** the real firmware on a PC (`tools/display/simulator.sh`). The logic is proved; the hardware, the real puck and the look on the glass are not.

## On the machine

| Trial | Result |
|---|---|
| `g start`, Adaptive without coffee | ok: stopped by itself on the target after 28 s, 98 ml in; journal and `/fast` complete (303 samples, 88 to 112 ms apart, none missing) |
| `g flush` to its end | ok: pump at 100 %, stopped by itself (set to 5 s) |
| `g warm`, 80 ml | **not finished:** no-water error after about 30 s. The In sensor counted less than 2 ml in 5 s: the safety did its part. Most likely an empty tank, to be checked, then tried again |
| `g flush` during a warm up | ok: refused, `ERR busy: warm up` |
| `g stop` during an extraction | ok: pump at 0 % at the next reading |
| `g flush` in standby | ok: only wakes, `ERR standby: woken, nothing else done` |
| `g turn`, `g push`, `g long`, wrong forms | ok: profiles, past coffees and settings mode; wrong forms refused; no setting changed |
| A setting written in a profile that is not the chosen one | ok: the chosen one does not move |
| `/journal` read 6 times in a row, at rest | ok: complete each time, 1.6 to 2.4 s |

Longest pass of the loop with the pump on: 44 ms in the extraction (5 passes of 20 ms or more in 60,264), 36.5 ms in the flush and in the warm up (the ring).

## On the machine, without the pump (night of 2026-12-29)

The same gestures by the line `g`, six rounds before the scale on the ring (`ecd24a6`) and six after (`140e63b`): at rest, past coffees one by one and in quick clicks, profile
screen, settings mode. Median (lowest to highest), in ms; no pump pass in any of the 60 readings, no probe fault, the journal identical byte for byte over the update.

| Measure (`p`) | Before | After |
|---|---|---|
| At rest, mean pass | 0.41 (0.41-0.42) | 0.42 (0.42-0.42) |
| Past coffees, longest pass | 47.2 (47.2-47.3) | 47.8 (47.8-47.8) |
| Past coffees, reading of one, verdict included | 42.5 | 46.8 |
| Past coffees, longest drawing of the ring | none | 7.9 |
| Quick clicks, longest pass | 88.7 (73.4-90.1) | 90.8 (89.0-92.6) |
| Profile screen, longest pass | 128 (126-163) | 129 (128-129) |
| Settings mode, longest pass | 31.7 (31.4-129) | 33.7 (32.2-33.9) |
| Free RAM between stack and heap, lowest | 5908 B | 5852 B |

The look of the scale on the glass was seen by nobody. The script of the gestures left another profile chosen: the profile screen closes 2.5 s after the last turn, so
two turns sent apart may be two choices. It was put back; a script that turns the encoder compares `s` before and after.

## A real coffee (2026-12-29, `140e63b`)

Adaptive, weighed, 50 g asked, ground much too fine: ended by the duration of its last phase after 97 s, with 46.9 g. The pump paused by itself for no water at 29 s (the puck let
nothing through) and the start button resumed it. Not a coffee of reference.

| Trial | Result |
|---|---|
| Fast curve | ok: 905 samples of 100 ms, none missing up to 90.4 s; the verdict of the page is there |
| Live curve | drawn up to its 90 s, longest pass 36 ms; how it looks on the glass was not noted |
| Dimmer and its bus (`d`) | ok: 19788 operations, none lost, no recovery, no reset, no silence |
| Tare at the start | the weight is 0 from the start in the data |
| Held flow | **bug:** In - Out negative was ignored while the pump followed the pressure down, 63 to 51 % from 18 to 29 s. It counts as 0 since `dd6180f`, tried on the PC only |
| Stop on the weight, closing of the arc | not tried: the time ended it |

## A second one (2026-12-29, `3adaa42`)

Adaptive, weighed, other beans: 50.0 g for 50 g asked, in 78 s, found too slow.

| Trial | Result |
|---|---|
| Stop on the weight | ok: 50.0 g, stop delay learned 1.17 s |
| Fast curve | ok: 834 samples of 100 ms, none missing |
| Held flow | the regulation follows its setpoint, which was the floor of 0.5 ml/s: 9.0 bar at the end of the hold, 0.6 bar at the end. Floor raised to 1.0 ml/s since (`658a170`), not tried yet |
| Negative In - Out counted as 0 | not tried: it never went negative |
| OPV | still leaks after the attempt of the owner: 0.4 ml/s through Out at 0.5 to 1 bar, 1.8 at 9 bar |

## A third one (coffee #10, 2026-12-29, `5de4492`)

Adaptive, weighed: 50.2 g for 50 g asked, in 38 s, found good.

| Trial | Result |
|---|---|
| Pressure | no overshoot (8.8 bar at most); 8.3 bar at the end of the hold, the pump at 98 % |
| Last phase | two jumps of the pump of 11 % (0.3 bar): the time of the volumes went back by 1 ms, corrected since (`FlowSensor::volumeAt()`, `a62f91d`, on the R4 since that day), not tried on a coffee yet |
| OPV | still leaks: 1.4 ml/s through Out at 8.7 bar, 0.8 at 2.8 bar. It had been opened, cleaned and set again that morning; `c opv` then gave 10.71 bar, stored |

## Coffees #12 and #13 (2026-12-30, `fe503cf`)

Adaptive, weighed, 50 g asked.

| Trial | #12 | #13 |
|---|---|---|
| Stop on the weight that adapts to the flow | ok: 50.1 g | ok: 50.0 g |
| Rest after the stop, at 1.1 to 1.2 g/s | 1.9 g, 1.64 foreseen (1.27 with the old formula) | 1.9 g, 1.69 foreseen (1.31) |
| Duration | 52 s | 60 s |
| Held flow, on its floor of 1.0 ml/s | ok: 9.28 bar at most | ok: 9.23 bar at most, over 8.5 bar for 24 s (a tighter puck) |
| Jump of the pump in the last phase | none | none |

## The trace of the boiler (2026-12-30, R4 and bridge `6d7e643`)

At rest, boiler off, no water. `t 1`, some 23 s, `t 0`: 3168 bytes at `/temp`, none of the lines in `/console`, one every 250 ms but for a gap of 2.25 s. Tried again: none in 30 s, then 2 s when
the journal (25 KB) is read, as designed: do not open the journal page during a record; `h` and `t` answered as usual meanwhile. The
bridge has 5.2 MB of PSRAM left. The journal was still there after the update.

Then with the boiler on, hood open, coffees #11 and #12 included: five records, in `tools/mpc/records/trace_2026-12-30_*`: cold start, 27 min of rest, warm up, flush, coffees, steps of the setpoint
without water (95 to 98 C and back, twice). The first has two gaps of 7 steps. What they say: `tools/mpc/README.md`; the gains stay.

## On the simulator

The 34 scripted trials pass (`--trials`). Tried besides, by hand:

- the progress arc never goes back, stands still in WAIT and closes to the top (Ascaso and Adaptive with and without the scale, Bloom with it);
- Flat follows the encoder from 1 to 9 bar and stops at both limits; Adaptive ignores it;
- Flat at 1 bar: the cup is counted, but the coffee ends on the limit of 120 s with 23 to 24 ml of 40;
- a flush during the last drops keeps the line of the coffee in the journal;
- `g start` sent twice stops nothing; `g steam 1` during a coffee waits for its end; `g flush` in the settings mode does not run the pump;
- a `g start` sent during the welcome picture is kept: the extraction starts when the picture ends.

## The descaling program (none done)

"Descale" is tried on the PC only. All of these are **not done**:

- **not done:** first, a full run with **CLEAR WATER, no descaler**;
- **not done:** the pressure with the wand open and the pump at 100 %: it must stay under 5 bar (`UTILITY_PRESSURE_BAR`);
- **not done:** the real flow: 650 ml in 200 s needs 3.3 ml/s, 900 ml in 300 s needs 3 ml/s, else "Low flow";
- **not done:** the pump after 900 ml in one go: not too hot, and the rest of 1 min enough;
- **not done:** the 1.8 l of the rinse out of one full tank, without the drop that blinks;
- **not done:** the end: "Close wand", the wand closed, a push: 150 ml by the grouphead in less than 90 s, at 4 bar at most, then the heating is back;
- **not done:** the wand closed ("Open wand", then open it and push);
- **not done:** the transducer unplugged in a phase that pumps: the pump goes down to 60 % and the program goes on; the real flow then, over 1.1 ml/s (else "Low flow"); the wand closed there ("Open wand" in about 3 s);
- **not done:** the tank removed (the drop blinks, then put it back and push);
- **not done:** in "Fill tank", wait more than 5 min, then one push: the rinse starts;
- **not done:** a pause in the middle, more than 5 min, then a push: it goes on;
- **not done:** locked in it: the encoder, the select button and the steam switch do nothing, the heater stays off;
- **not done:** switched off and on in the middle (clear water): the coffee profile and the heating are back;
- **not done:** the heating is back at the end of a full run.

## Left

- The trace of the boiler with the hood closed, the temperature of the room noted: full cold start and 30 min of rest, steps of the setpoint without water (95, 98, 95 C), a blank shot, a coffee.
- The warm up to its end, and a flush stopped by hand, with water in the tank. The number of the flush: is its water right against a weighed glass, does it move well.
- The stop on the weight that adapts to the flow, on a fast coffee (above 2.5 g/s, as #11): within 1 g of the target.
- By eye, on a weighed Adaptive coffee: the arc that closes.
- If the OPV is replaced: `c opv 10 save`, nothing through Out at 2 to 3 bar during a coffee, then the loss without the scale (`barloss`) again.
- If a coffee ends by its time: the tag TIME, the arc that stands still while the drops are counted (5 s with the scale, 2 s without), then the verdict.
- Flat turned during a real coffee, and at 1 bar; Bloom, the Auto pre-infusion and the first drop on a real puck; steam.
- With Clean chosen, the select button (short, double, long) and `g flush` start nothing. With another profile chosen nothing stops a flush against the blind basket: at 100 % the pump may reach the 12 bar of the overpressure safety, which only a restart clears.
- The cleaning program, with the blind basket: the time to reach 9 bar, the pressure held and the water that goes through the OPV, the release by the valve; then
  without the basket ("No basket" expected after 10 s: the pressure of the open grouphead must stay under the 5 bar of `UTILITY_PRESSURE_BAR`); then with the tank empty.
- The same **without the transducer** (2027-01-02, on the PC only): with the basket (the first PUMP about 20 s, the time left still meanwhile; five cycles), without it ("No basket" after 30 s), with the
  tank empty. Again after a change of the OPV.
- The select button held 3 s in the settings mode (defaults of the profile): the look of the ring that fills, and whether an ordinary push is sometimes long enough
  (400 ms after its debounce) to show it, which starts no edit. The values can be put back from the console.
- The scale of a coffee on the ring (2026-12-29, on the PC only): the brightness of the two parts that are not lit and the word, read from the usual distance; its arrival after the full circle; quick clicks in the
  past coffees; a start over it. And whether the word says what the cup says, on slow, normal and fast coffees.
- By hand and by eye: the encoder itself (the line `g` does not go through it), the edge of the screen when it changes.

A script that sends these lines must read each answer: in standby the first gesture only wakes, so the next line is judged on a machine at rest. That day a
`g start` meant to be refused during a flush started an extraction (stopped after about 1 s).
