# Architecture: profiles, sequencer and volume source

This file is about the PROFILES and the sources of the cup volume only. The structure of the whole firmware (layers, owners, the pass
of the main loop) is in [`../ARCHITECTURE.md`](../ARCHITECTURE.md). What each profile does for the user is in
[`../DOCUMENTATION.md`](../DOCUMENTATION.md).

Status: **coded**. Not built, or built differently from the first proposal: the source of the volume is chosen at the start of an
extraction only (not at rest), no warning is shown when the scale is lost, and the temperature of a profile is not read.

## From the JSON to the pump

```
docs/profiles/*.json     phases described as in GaggiMate
   │  tools/profile_to_header.py
src/common/model/Profiles.h        constant tables and PROFILE_LIST (generated)
src/common/model/ShotProfile       the structures, the copy made with the settings of the user, the menu
   │
src/core/control/ExtractionController    the sequencer: runs the phases in order
   │            │
   │            └──> src/core/pump/PumpController    SSR, dimmer level, valve, regulation (FlowLimit, PressureControl)
   │
src/core/volume/CupCounter         the two sources, the choice, the fall back; gives access to what is learned
   │
src/core/volume/Volume (interface) water, cup, stop before the target
   ├── FlowVolume    In - Out - loss                  (flow sensors)
   └── ScaleVolume   weight given by the scale        (drives FlowVolume too)
```

## The format

The R4 has no JSON parser: the converter writes C++ tables, and `test/run.sh` checks that `Profiles.h` is up to date (when
`python3` is usable). The ESP32 (port in progress) has these tables too, and reads the files kept on the board over them with the same rules
(`ProfileReader`; [`../ARCHITECTURE.md`](../ARCHITECTURE.md), section 7). A profile has 1 to 10 phases, a phase 3 targets at most.

- **Phase:** `preinfusion` or `brew`, valve, duration (0 = no limit), transition (`instant`, `linear`, `ease-in`, `ease-out`,
  `ease-in-out`; `adaptive` = from the measured value), pump, targets.
- **Pump:** a level (%), or `flow` (with a pressure limit) or `pressure` (with a flow limit). `constant-flow` is not GaggiMate: it
  measures the flow through the puck, then keeps it from climbing above it. No profile uses it today: kept on purpose (2026-12-27).
- **What a transition follows** (`"target"` of the transition, GaggiMate's), from the start of the phase; `"duration"` is then its length:
  - `time`, or no `target`: seconds;
  - `volumetric`: what arrives in the cup, g on the scale, else ml of the flow sensors (the cup of the screen: 0 until the pressure has held
    1 bar);
  - `pumped`: the water pumped, ml (In - Out, as the target `pumped`).

  A length of 0 goes up to the target of the phase of the same kind (`volumetric`: the volume of the settings), without one it is the
  duration of the phase in seconds; a phase without a duration then has its setpoint at once. The setpoint never goes back
  within a phase, and a pause keeps it (`control/PhaseSetpoint.h`).
  Refused: another `target`; a ramp over the water that starts from 0 (the pump gives no water, so the ramp never moves): it needs a
  setpoint of the same kind before it, or `adaptive` after a phase whose pump runs; a ramp over the water in a `"menu": true` profile
  (its settings may remove what comes before it).
- **A flow of -1** ("maintain flow" of GaggiMate): holds the flow the phase before ended with. Accepted only right after a phase whose pump
  regulates a `pressure`. Here it is the flow through the puck (In - Out), on a GaggiMate the one of the pump; if the pressure was
  not held, 2.2 ml/s of the pump instead (`PumpController::takeMeasuredFlow()`). A pressure of -1 is refused.
- **Targets:** `pumped` (In - Out since the start of the phase), `volumetric` (in the cup), `pressure`, `flow`, each `gte` or `lte`.
- **`{ "type": "resistance" }`** (not GaggiMate): the phase ends when the puck resists, as the "Auto" pre-infusion of the menu. No threshold
  in the JSON (it is `PREINFUSION_AUTO_*` of `Tuning.h`); `"operator": "gte"` and `"value": 0` are tolerated. Only in a `preinfusion` phase whose
  pump runs, and with a `duration` over 0 (the puck may never resist). With `"menu": true` it makes "Auto" the default of the pre-infusion setting, in place of `pumped` (not both).
- **`"adjustable": true`** in a phase (not GaggiMate, 2026-12-26): a turn of the encoder changes the pressure of that phase while it runs, 0.5 bar per
  notch, for the extraction in progress only. Accepted only when the pump holds a `pressure`; `true` or `false`, absent = `false`. Used by `flat.json` alone.
- **`"utility": true`** (a key of GaggiMate): this is **not a coffee**. Everything follows from this one flag: listed after the coffees, no `slot` and no settings
  (never written in the data flash), no journal, curve, tare, stop on the weight or the volume, last drops, learning, CAL nor result, no settings mode, no flush and no warm up while it is chosen. A phase needs a
  `duration`; `"duration": 0` = it waits for the start button, without a time limit (only with the pump off, and not in the last phase); the screen says "Close wand" when the next phase opens the valve, else "Fill tank". The only target is `pumped`, in a phase whose pump runs: the
  `duration` is then its safety (the program pauses). `"menu": true` is refused. With the valve open, a phase whose pump runs, without a target, must end at `UTILITY_PRESSURE_BAR` (5 bar) or more, else the program ends
  ("No basket"); with the valve closed, that pressure pauses it (the steam wand is closed). Without the pressure transducer the flow sensors take its place, the pump stays at 60 % and a phase that pumps may last three times its `duration`. Used by `clean.json` and `descale.json`.
- **`"temperature": 0`** of a `utility` profile: once started, the machine is locked in it, the boiler not heated, until its last phase is done or the machine is switched off (`descale.json`).
- **Our extensions of the format:** `slot`, `menu`, `adjustable`, the pump `constant-flow`, the target `resistance`. A GaggiMate file needs none but the
  `slot`; a file that uses the last two does not load on a GaggiMate.
- **Ignored:** the `temperature` of the profile (but the 0 of a utility, above) and of its phases, the keys that start with `_`, and any key the converter does not know
  (the profile editor warns of them).

A value it does not know (target type, transition, too many phases) is refused by the converter.

## The sequencer

`ExtractionController` reads in each phase the pump, the valve, the duration and the targets. A `preinfusion` phase whose pump runs
is the state `PREINFUSION`, without the pump `PREINFUSION_WAIT`; a `brew` phase is `RUNNING`. The `ExtractionState` enumeration is
what the screen and the rest of the machine see.

- A phase ends on its duration or on one of its targets. A `volumetric` target ends the whole extraction. Its value in the JSON is
  replaced on every pass by the volume of the settings.
- The `duration` of the last phase of the AUTO profile is 0: `DURATION_MAX` is a safety that ends in an error, not the end of a
  phase.
- "Manual" and "Time" are profiles run as a manual extraction (state `MANUAL`); "Time" takes its duration from the settings.
- A `utility` profile runs in the state `MANUAL` too, its pump and its valve following its phases. Its arc is that of the phase. Its countdown is that of the whole program, of the phase if it
  pumps volumes (a phase that ends on its water shows the water left and the time passed).
- The puck resists (`PROFILE_TARGET_RESISTANCE`, `control/PuckResistance.h`): the "Auto" pre-infusion of the menu, or a `resistance`
  target of the JSON. At the timeout of the phase the extraction goes on, without the wait that follows, and offers no CAL.

## Settings applied to a profile

- **`"menu": true`** (`current_auto`, `bloom`, `flat`): `makeMenuProfile()` puts in a copy of the profile the
  pre-infusion, the wait, the flow limit, the pressure, and the pre-infusion pump level and timeout set on the phone. They reach
  it by one structure, `MenuValues` (`src/common/model/MenuValues.h`): `Settings::menuValues()` fills it, and nothing else does. A pre-infusion of 0 removes
  the pre-infusion and the wait; a wait of 0 removes the wait. A `constant-flow` pump takes no flow limit.
- **Other profiles** run as their JSON says, with the volume of the settings.
- **Per profile** (`Settings`, `ProfileValues`): temperature, volume, pre-infusion, wait, flow limit, pre-infusion pump level and
  timeout, loss. The defaults come from the JSON for the volume, pre-infusion, wait and timeout (from `current_auto` when a JSON
  does not say), and from the machine for the others.
- **Slots:** the data flash keeps the `slot` of a profile (0 = AUTO, 8 at most), never its place in the menu. The slot of a profile
  never changes; that of a removed one may be reused, but not in the same update as the removal (`CLAUDE.md`). A `utility` profile has none: `Settings::utility` keeps its place in the RAM, beside the coffee profile, until a standby or a restart.

## The menu and the sensors

The profile screen (a turn of the encoder to the right at rest) shows the short name of the profile (11 characters at most) and a row of dots. The
menu is `PROFILE_LIST`, in alphabetical order of the short names, the profiles marked `"utility": true` after all the others.

A profile needs the sensors its phases use (`ShotProfile::requiredSensors()`, nothing to declare): `PROFILE_SENSOR_PRESSURE` for a
pressure pump, limit or target, `PROFILE_SENSOR_FLOW_OUT` for a constant or a held flow. The Out sensor is always fitted; the transducer is
declared by `PRESSURE_SENSOR`. A profile whose sensors are not all fitted is not in the menu. The scale is not a required sensor.

## The source of the cup volume

`CupCounter` chooses at the start of an extraction: `ScaleVolume` if a weight came a moment ago, else `FlowVolume`. The warm up
always counts with `FlowVolume`.

- Both count during a weighed extraction, so that the fall back makes no jump of the water.
- The source does not change for a scale that appears during an extraction: the target stays compared with the same measure.
- A weight that is disturbed (cup moved, no weight for a moment) is replaced by an estimate from the flow sensors, and followed
  again once steady. The scale is lost, and `FlowVolume` takes over to the end, only when the cup is off it or no weight comes for
  `SCALE_DISTURB_MAX_MS` (details in `volume/ScaleVolume.h`).

## Stop before the target

The pump stops before the target by the water still expected: a delay (seconds of flow) times the flow (`volume/StopDelay`). The
delay is learned after an extraction that ends in the main phase, from the water that really came.

**Each source learns its own delay**, since each measures its error on its own sensors. The delay therefore stays in the source, not
in the sequencer:

| | Measured on | Kept | Default gain (phone setting) |
|---|---|---|---|
| `FlowVolume` | In - Out | one per profile | 0.3 |
| `ScaleVolume` | weight | one for all profiles | 0.5 |

`control/ShotLearning` gives the learned values to the sources before the start and writes them to the data flash.

## What belongs to the flow sensors

- **Loss**, corrected by the weight of the cup: entered in CAL, or given by the scale after a weighed extraction
  (`volume/LossCalibration.h`).
- **Count from 1 bar:** once the pressure says the puck is full, the cup is the water counted since then, less `barloss`, kept per
  profile (`FlowVolume::watchPressure()`). For an extraction counted that way, the weight corrects `barloss` instead of the loss.
- **First drop** (`volume/FirstDrop.h`): "1 bar, then a learned delay" corrects the count from 1 bar, for a profile with a volume
  target whose pump runs in every phase. It is learned from the scale; CAL corrects only its typical water.

## Flow limit

In a profile it is a `flow` pump. The flow limit of the settings turns the `brew` phases of a `"menu": true` profile into one;
`PumpController` holds it (`FlowLimit`). Each profile learns its stop delay with the pump it
has, regulated or not.

## Outside the profiles

The flush and the warm up of the cup are not phases of a profile: `ExtractionController` runs them itself.

## Not built

- **Temperature of the profile:** the temperature is the setting of the machine, kept per profile in the data flash. On the ESP32,
  changing it with the encoder is to modify the `temperature` field of the JSON of the profile (decided by the user).
- **JSON parser:** on the ESP32, it is to fill the same structures as the generated tables.
