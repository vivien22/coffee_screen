# Target architecture: profiles, sequencer and volume source

This file is about the PROFILES and the sources of the cup volume only. The structure of the whole firmware (layers, owners, the pass
of the main loop) is in [`../ARCHITECTURE.md`](../ARCHITECTURE.md).

Status: **proposal**, not coded yet. The file `current_auto.json`
describes the current behaviour in the GaggiMate format, without the flush.

## Layers

```
Profile (data)           phases described as in GaggiMate (JSON -> constexpr table on the R4)
   │
ShotSequencer            state machine: pre-infusion, wait, extraction. Reads the table, knows nothing of the sensors
   │            │
   │            └──> PumpOutput    level of the dimmer (or flow setpoint through FlowLimit), SSR, valve
   │
CupCounter               the two sources, the choice, the fall back, the learned values
   │
Volume (interface)       "how much in the cup?", "is the target reached?", "stop delay"
   ├── FlowVolume   In - Out - loss, OutEstimate, learned StopDelay   (without a scale)
   └── ScaleVolume          weight of the Bluetooth scale, learned brewDelay
```

The choice of the source is not fixed at start-up. Both sources run in parallel during the whole
extraction, and the machine only chooses which one is used for the target:

- **Outside an extraction**: on every pass, the active source follows the presence of the scale. Scale connected
  and healthy: `ScaleVolume`. Otherwise: `FlowVolume`. A connection or a disconnection at rest takes effect at once.
- **During an extraction**: the source does not change, so that the target stays compared with the same measure.
  - Scale disconnected during a shot: immediate switch to `FlowVolume`. As both sources have counted since
    the start, the switch makes no jump of the volume. A warning is shown.
  - Scale connected during a shot: ignored until the next extraction (the tare and the starting
    weight are not known).

The profile does not change: its `volumetric` target applies to the active source.

## Stop delay: the GaggiMate analogy

GaggiMate has nothing named "stop delay", but it has the same mechanism:

- `brewDelay` (setting, ms): the water expected after the stop is `flow × brewDelay`, kept between 0 and 8 ml
  (`BrewProcess::progress`, `predictedAddedVolume`).
- After every extraction, `VolumetricRateCalculator::getOvershootAdjustMillis` compares the real volume with the expected
  one and corrects `brewDelay` (`Controller.cpp`, `getNewDelayTime`), then saves it.

Our `StopDelay` does the same, in seconds and from the inflow In after the stop, with a gain of 0.30.
The important difference: each source learns its own delay. With a scale, the error is measured on the weight;
without a scale, on In. A single shared delay would mix the two. The delay therefore stays **in the source**, not in the sequencer.

## Flow limit (flowLimit)

In the format, it is `pump: {target: "flow", flow: <limit>, pressure: 0}` on the extraction phase.
The sequencer does not regulate the pump itself: it gives the level
computed by `FlowLimit` to `PumpOutput`. When the limit applies, it tells the source (`flowLimited = true`),
and `FlowVolume` does not learn its delay, as `ExtractionController::finish()` does today.

## What stays outside the format

- The flush: handled another way, outside this profile.
- The loss (`loss`) and the CAL correction: specific to `FlowVolume`.
- The stop delay and its learning: specific to each source.

## Later, on the ESP32: the temperature in the profile

- Changing the temperature with the encoder **will modify the JSON of the profile** (`temperature` field) (decided 2026-12-02).
- Today (Nano R4) `tools/profile_to_header.py` ignores this field: the temperature comes from the settings in EEPROM
  (`DEFAULT_TEMPERATURE` on a blank EEPROM). Nothing is coded yet.

## Migration order (one commit per step, on the branch `gaggimate-format`)

1. `Volume` interface (`src/core/volume/Volume.h`). **Done.**
2. `FlowVolume` (`src/core/volume/FlowVolume.{h,cpp}`): takes over from `ExtractionController` the volume (In - Out - loss),
   `OutEstimate` and `StopDelay`. `ExtractionController` now only talks to `Volume`, its public interface is unchanged.
   **Done**: `./test/run.sh` gives exactly the same outputs as before.
3. GaggiMate-format profile read by the controller. **Done** (same output of `./test/run.sh` as before):
   - `docs/profiles/current_auto.json` and `manual.json` are the source; `tools/profile_to_header.py` converts them into
     `src/common/model/Profiles.h` (generated, `test/run.sh` checks that it is up to date); `src/common/model/ShotProfile.{h,cpp}` defines the
     structures (`ProfilePhase`, `ProfileTarget`, `ProfilePump`) and builds the profile of an extraction with the settings
     (`makeAutoProfile`, `makeManualProfile`).
   - `ExtractionController` reads in the profile the pump, the valve, the duration and the targets of each phase. No new
     sequencer file: the controller stays the sequencer, and the `ExtractionState` enumeration stays what the screen
     and the machine see. A `preinfusion` phase whose pump runs is `PREINFUSION`, without the pump `PREINFUSION_WAIT`, a
     `brew` phase is `RUNNING` (`MANUAL` in MANUAL mode).
   - The flush (`FLUSH_WAIT`, `FLUSHING`) is not in the profile: it stays as it was, until the other way is there.
   - Accepted differences from the GaggiMate JSON: `duration: 0` on the extraction phase (the 120 s of `DURATION_MAX` are a
     safety that ends in an error, not the end of a phase); the `volumetric` target of the profile is replaced on every pass by the
     volume of the settings. `pumped` counts the water In - Out since the start **of the phase**, as GaggiMate does (`BrewProcess.h`,
     `phaseStartedPumped`), so that the JSON files have the same meaning; `startProfile()` runs any profile.
   - The values of the profile (pump levels, maximum duration of the pre-infusion) are written in the JSON only; the default
     volume, pre-infusion and wait of the settings (blank EEPROM) come from the profile too (`profileVolumeMl()`...).
4. `ScaleVolume`, the dynamic selection and the calibration of `FlowVolume` by the scale. **Done (2026-12-05)**: the phone
   app reads the Timemore Dot and sends `w <grams>` on the serial line (`volume/Scale.h`); `ScaleVolume` wraps the
   `FlowVolume` (both count), `CupCounter` (`src/core/volume/CupCounter.h`, 2026-12-20) chooses the source of an AUTO extraction and
   falls back to `FlowVolume` when the scale is lost; each learns its own stop delay; the loss is calibrated by the
   weight after each weighed extraction (`MachineControl::calibrateByWeight()`). Test `test_scale_volume`, `weighed()` of
   `test_machine`. Differences from the text above: the scale is chosen at the start only (no switch at rest is needed: nothing
   is counted at rest), no warning on the screen yet.

5. Pressure (2026-12-06): profiles with pressure / flow pumps, transitions and pressure targets (`docs/profiles/adaptive.json`),
   chosen with the encoder at rest (`PROFILE_LIST`), the pressure regulation (`pump/PressureControl`), one learned stop delay per
   profile, the profile and the pressure curve in the journal, the calibration from the console. See "Profiles with a pressure" in
   `docs/DOCUMENTATION.md`. Nothing tried on the machine yet: the transducer had not arrived.

Each step is checked with `./test/run.sh` and `./tools/check_flash.sh`. No extraction is started
on the machine without the agreement of the user.
