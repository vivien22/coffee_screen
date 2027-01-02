# Architecture of the firmware (`machine/src`)

How the code of the machine is organised: the layers, who owns what, how the data moves, what one pass of the main loop does, and
the rules to follow when something is added. It describes the code as it is, nothing of how it came to be.

Other documents, not repeated here:

- [`DOCUMENTATION.md`](DOCUMENTATION.md): what the machine DOES (screens, gestures, extraction, journal, safeties, wiring,
  configuration). Its section "Code architecture" lists every file with one line.
- [`DECISIONS.md`](DECISIONS.md): why it is so: what the user asked, validated, measured or refused, with the dates.
- [`profiles/ARCHITECTURE.md`](profiles/ARCHITECTURE.md): another subject despite its name, the design of the PROFILES (the phases
  read from a JSON, the two sources of the cup volume, the stop delay). This file is about the structure of the whole firmware.
- [`../test/README.md`](../test/README.md): the host tests.
- [`../CLAUDE.md`](../CLAUDE.md): the working rules (build, conventions, what must not be changed without asking).

Paths are relative to `machine/`.

## 1. The layers

The folders of `src/` are the layers, shown in four groups that only keep the list short: `core/` (`control`, `pump`, `boiler`, `volume`,
`storage`), `user/` (`ui`, `display`), `hw/` (`drivers`, `platform`) and `common/` (`model`, `config`); `app/` and `console/` stand alone.
In the table and in the rules below a layer is named by its own folder (`control/`, not `core/control/`); the path of a file is
`src/<group>/<layer>/File.h`. A layer may include only the folders its line allows: the table is in
[`tools/check_layers.sh`](../tools/check_layers.sh), which is the source of truth (it reads every `#include "..."`, fails with one
line per include the table does not allow, and refuses a table with a cycle). `tools/check.sh` and the CI run it. It has no exception.

| Folder | What belongs there | May include |
|---|---|---|
| `config/` | The constants: `Pins.h` (wiring), `Tuning.h` (limits, defaults, thresholds, calibrations, safeties, regulations), `UiConfig.h` (gestures, screen durations, animations). `Config.h` includes the three. | nothing |
| `model/` | Plain data every layer shares, and the interfaces between the sides: `Settings`, `ShotProfile` / `Profiles.h`, `ExtractionState.h`, `MachineSnapshot.h`, `LearnedValues.h`, `MachineRequests.h`, `ConsoleRequests.h`, `MachineEvents.h`, `MachineLink.h`, `ConsoleSource.h`. Knows nobody. | `config` |
| `platform/` | What is specific to the board: interrupts of the flow pulses and of the encoder (`PinInterrupts`: the drivers take what they noted), watchdog, trace of where the loop is, ADC timer of the pressure, I2C bus (dimmer, water level sensor), lock of the SPI bus (screen, probe), console output and the text of its numbers, performance trace, use of the stack and of the heap. | `config` |
| `drivers/` | One sensor or actuator each: encoder, buttons, steam switch, probe, flow sensor, pressure sensor and its filter, pump dimmer, water level sensor, and `DigitalOutput` (an on / off output: the heater relay, the pump SSR, the valve relay). The pins are written here and in `platform/`, never in the layers above. | `config platform` |
| `pump/` | How the pump is driven: SSR, valve, lock, the regulations (flow limit, pressure, constant flow), the calibration of the pressure. Pure logic over the drivers: `PumpController` decides the levels and their order (valve before pump at a start, pump before valve at a stop), its two `drivers/DigitalOutput` write the pins. | `config model platform drivers` |
| `boiler/` | The heater relay, the model of the boiler that gives its power, the cooldown after the steam. `HeaterController` decides when the relay is on (and writes it only when it changes), its `drivers/DigitalOutput` writes the pin. | `config model platform drivers` |
| `volume/` | Where the water of an extraction is counted: flow sensors, scale, the choice between them, stop delay, first drop, loss calibration. | `config model platform drivers` |
| `storage/` | The data flash: what is kept and where (`SettingsStore`, `Journal`, `BootLog`), the only door to it (`Flash`), the writes that can wait (`StorageScheduler`). Not who decides. | `config model platform` |
| `control/` | The extraction, the modes, the learning, the journal of an extraction, and `MachineControl`, which owns them. Never the user's side. | all of the above |
| `display/` | Drawing: shows plain data, decides nothing. Reads the draft of the settings through `DraftView.h`. (`platform`: the lock of the SPI bus, `SpiBus.h`.) | `config model platform` |
| `ui/` | The user's side: gestures, settings mode, draft of the settings, what the screen is fed with. Asks through `model/MachineRequests.h`. | `config model drivers display` |
| `console/` | The USB serial line: letters and lines read, answers, names and limits of the settings of the phone, and the lines the machine says by itself (`ConsoleEvents`, which answers `model/MachineEvents.h`). Reads the snapshot, asks through `model/ConsoleRequests.h`. | `config model platform drivers storage` and `src/Version.h` |
| `link/` | The outside held by the board itself, on the ESP32 only: the Bluetooth scale, the Wi-Fi and the web server, in tasks of their own. Gives and takes through `model/MachineLink.h`, touches nothing of the machine (section 7, step 4). | `config model platform storage console` and `src/Version.h` |
| `app/` | The composition: `CoffeeMachine` owns the control, the interface and the console, and orders the pass. Touches no module of the control. | `model platform storage control ui console` |
| `coffee_screen.ino` | `setup()` and `loop()`; on the ESP32 it gives the link to the application. | `config platform app link` |

Three regulations (`pump/`, `boiler/`, `volume/`) do not know each other, and neither do the three sides (`control/`, `ui/` with
`display/`, `console/`): what one side needs of another goes through `model/`.

```
                         app/CoffeeMachine   (owns the three sides, orders the pass)
              ┌──────────────────┼──────────────────────┐
        ui/UserInterface   control/MachineControl   console/ConsoleCommands + SerialConsole
              │                  │                      │
          display/      pump/  boiler/  volume/  storage/
              │                  │                      │
              └──────── drivers/ ─ platform/ ───────────┘
                    model/ (data and interfaces)   config/ (constants)
```

## 2. Who owns what

**`control/MachineControl`** owns every module that measures, decides or drives, and connects them (they do not know each other):

| Member | Class | What it is |
|---|---|---|
| `flow_` | `drivers/FlowSensor` | the pulses In and Out |
| `temperature_` | `drivers/TemperatureSensor` | the probe (MAX31865) |
| `pressure_` | `drivers/PressureSensor` | the transducer, filtered |
| `dimmer_` | `drivers/PumpDimmer` | the power of the pump |
| `waterLevel_` | `drivers/WaterLevel` | the water of the tank: asked at rest, in the passes where the dimmer leaves the bus free |
| `heater_` | `boiler/HeaterController` | the relay of the heater, with `BoilerControl` (the model) |
| `cup_` | `volume/CupCounter` | the sources of the volume and what is learned on them; given by reference to the extraction and the learning |
| `extraction_` | `control/ExtractionController` | the sequencer of an extraction, flush, warm up: the states, the starts and the stops, the order of the steps of a pass; decides WHAT the pump does; holds `pump/PumpController`, which knows HOW. What it sequences is beside it in `control/`, small files of pure logic (`SafetyRules`, beside them too, is asked by `MachineControl`): the classes `NoFlowWatch` (the no-flow safety), `PhaseSetpoint` (the setpoint of a regulated pump and its transition), `OnDemandWater` (what the flush and the warm up count), `PuckResistance`, `WaterEnd`; the data of `ExtractionOutcome` (what it gave and how it ended); the functions of `PhaseProgress` (the countdowns and the progress for the screen) |
| `learning_` | `control/ShotLearning` | stop delays, barloss, first drop: learned per profile, outside the settings |
| `modes_` | `control/MachineModes` | steaming, cooldown (`boiler/BoilerCooldown`), standby, time of the last action; tells the heater whether it may heat |
| `calibration_` | `pump/PressureCalibration` | the steps of the console line `c` |
| `journal_` | `control/ExtractionJournal` | the line and the curve of the extraction (`CurveRecorder`, `storage/Journal`: each board has its own, chosen in these two headers), its samples, told while it runs (`LiveSamples`) |
| `store_`, `storage_` | `storage/SettingsStore`, `StorageScheduler` | where the settings are kept; the writes that can wait |
| `settings_` | `model/Settings` | the settings IN FORCE |
| `snapshot_` | `model/MachineSnapshot` | the one instance of the snapshot |

Starts, stops, flush, warm up, tare, calibration, safeties (overpressure, dimmer), the loss and its corrections, the journal and
the writes to the data flash are decided there, on its real state. It includes nothing of `ui/`, `display/`, `console/`, `app/` and
never calls the interface. What it tells by itself goes out through one interface, `model/MachineEvents.h`
(section 3). Its public members are the only way in: the requests (section 3), `snapshot()`, `settings()` and
`journal()` read only, `replaceSettings()`, and the steps of a pass. It has no loop of its own and measures no time of its own.

**`ui/UserInterface`** owns the user's side:

| Member | Class | What it is |
|---|---|---|
| `input_` | `ui/UserInput` | encoder, select and start buttons, steam switch; what a gesture MEANS (a `UserEvent`), the settings mode (navigation or edit) and its state |
| `editor_` | `ui/ParameterEditor` | the DRAFT of the settings, the parameter selected, the cycle, the limits, the entry of CAL |
| `screen_` | `display/ScreenController` | what is shown and when it is redrawn; reads the draft through `display/DraftView.h`, never changes it |
| `panel_` | `ui/ParameterPanel` | a change of the draft that the screen animates: the editor first, then the screen told; makes the screen follow the modes of the snapshot (the steaming mode and the cooldown shown are asked of the screen, not kept) |
| `feed_` | `ui/ScreenFeed` | the screen fed by the snapshot; keeps what only the screen needs between passes (the result kept a moment, the arc that closes after the stop...) |

It decides what each gesture does (`userEvent()`), reads ONLY the snapshot and its draft, and asks the control through
`MachineRequests`. It never looks at the snapshot to know what a request it has just sent did.

**`console/`**: `SerialConsole` reads the letters and the lines and sends the journal, whose text `storage/JournalText` makes; `ConsoleCommands` answers what needs the
machine. It holds six references and no module: the console, the settings in force (read only), the snapshot, the learned values
(`model/LearnedValues.h`, read only), `ConsoleRequests`
(the control) and `ConsoleHost` (the application). `RemoteSettings` is the table of the names and limits of the line `s`. The
commands `b`, `p`, `d`, `l` print status lines the control hands over; `e` reads the static counters of the encoder driver.
`ConsoleEvents` makes the lines `TARE`, `S ...`, `S END` / `S DROP`, `NEWSHOT` and `T ...` of what the control tells by itself.

**`app/CoffeeMachine`** owns `events_` (given to the control), `control_`, `console_`, `ui_`, `commands_` and nothing else but `oddPass_` and `pumpWasOn_`.
`begin()` and `update()` are the ORDER of the steps of the three (section 4). It answers `ConsoleHost`, the one thing that needs
two sides at once. It decides nothing about the pump, the valve, the heater or the settings.

## 3. How the data moves

```
   gestures ──> UserInterface ──(MachineRequests)──────────┐
                     ▲                                      ▼
                     │ snapshot (read only)          MachineControl ──> pump, valve, heater, data flash
                     │ settings in force (read only)        ▲
   serial line ──> ConsoleCommands ──(ConsoleRequests)──────┤
                     └──(ConsoleHost)──> CoffeeMachine ─────┘  (and the draft of the interface)
                                              └──(a gesture, line g)──> UserInterface, as one of the hand

   MachineControl ──(MachineEvents)──> ConsoleEvents ──> the USB: the bridge (tare, samples, journal changed)
```

**The snapshot** (`model/MachineSnapshot.h`). Plain values of what is shown and of what the gestures and the console are judged
with, taken ONCE per pass by `MachineControl::takeSnapshot()` after the control and the boiler, before the screen is fed. One
instance, no copy. It is taken a second time only in the pass where the steaming mode starts after the screen was fed, so that the
interface follows the mode in that very pass. Consequences:

- in section 1 of a pass (the gestures) and in the console step, the snapshot is the one of the END OF THE PASS BEFORE; two
  gestures or two commands of the same pass are judged on the same one;
- so the control checks again, on its real state, whatever may start or move something (`startPushed()`, `cupWeightEntered()`,
  `startCalibration()`, `openValve()`), and a request may be refused: the next snapshot says what happened;
- the settings are not in it (the interface has its draft), nor is the settings mode (the interface's own state).

**The learned values** (`model/LearnedValues.h`). The stop delays, the loss counted from 1 bar and the first drop of every profile,
as the line `s` lists them: one instance, filled by `control/ShotLearning` whenever one may have changed (start-up, another profile
prepared, a delay learned, a weight used, a value written or set from the console), never on every pass. The console reads it and
asks the control nothing for a list; `setLearnedValue()` publishes before it returns, so a list asked in the same pass shows it.

**Events are counts.** What must be seen exactly once (the scale has just connected: one battery line) is a counter in the snapshot
(`scaleBatteryLines`, with `scaleBatteryAt`; `settingsReplacedCount` is published the same way for the port, and not read yet). The reader keeps the count it handled last and acts when they differ
(`UserInterface::followMachine()`): read late or twice, the event is still seen once, and the control never calls the interface.

**The requests.**

- `model/MachineRequests.h`, from the interface: `activity()`, `wake()`, `startPushed()`, `stopAsked()` (the console's: it can only end something), `selectPushed(warm)`, `tareAsked()`,
  `steamSwitched()`, `settingsValidated()`, `cupWeightEntered()`. Nothing comes back. The ORDER counts: before a start or a flush
  the interface sends the weight of CAL, then the settings, THEN the push (`UserInterface::keepWhatIsSet()`).
- `model/ConsoleRequests.h`, from the console: `flashQuiet()`, `setLearnedValue()`, `startCalibration()` /
  `stopCalibration()` / `openValve()` (accepted or refused), the zero of the transducer, the status lines of the drivers.
- `ConsoleHost` (in `console/ConsoleCommands.h`, answered by `CoffeeMachine`): a change of the settings from the phone, which
  concerns both sides. `settingsForChange()` validates the draft first and gives the settings in force, the value is built on them;
  `applyRemoteSettings()` calls `MachineControl::replaceSettings()` (in force and written, the waiting journal entry first), then
  `UserInterface::settingsReplaced()` (the draft). And the gestures of the line `g` (`model/RemoteGesture.h`): `gesture()` leaves it to
  `UserInput`, whose `poll()` makes it first in section 1 of the same pass, through the functions of the hand (`encoderMoved()`, `startPushed()`...) and the same
  `UserEvent`s: no rule is written twice. The drivers do not see it, so nothing believes that a button is held. A turn takes one pass per detent
  (`gestureGoingOn()`), the next lines wait for it. The answer is made at the end of the pass from the snapshot and `interfaceState()`.

**What the control tells by itself** (`model/MachineEvents.h`, answered by `console/ConsoleEvents` on the R4): an order to the scale,
`tareScale()` (the line `TARE`), and events for whoever keeps the coffees: `sample()` (`S ...`), `samplesOver()` (`S END` / `S DROP`) and
`journalChanged()` (`NEWSHOT`). `boilerStep()` (`T ...`) is the trace of the boiler, only after the console line `t 1`: `HeaterController` keeps its last
step whether it is on or not, so the regulation cannot depend on it. The control decides WHAT and WHEN, the implementation how it travels; `idle` tells it how long it may wait
(invariant 4), and a sample or a step never waits. The lines for a person who reads the console are not events and are still printed by their owner through
`platform/ConsoleOut`: `HELD FLOW`, those of a calibration, `CAL OPV stored`. `test_machine_events` checks the text, the order and the
moment of the lines.

**Draft and settings in force.** `MachineControl::settings_` is what the control, the boiler, the modes, the learning, the journal
and the storage read. `UserInterface::editor_` is what the user edits and what the screen draws. The only way from the draft to
the settings in force is `settingsValidated()` (`UserInterface::validateDraft()`), called at every exit: an edit validated, the
settings mode left (timeout included), a profile chosen, a start (a refused one too), a flush, the steaming mode. A value being
edited is neither in force, nor written, nor listed by `s`.

**The losses belong to the control.** `settingsValidated()` takes everything from the draft but the loss in force and those of
`stored[]`: the control corrects them with the weighings (CAL, the scale). The draft follows them through the snapshot
(`settingsLossMl`, `followMachine()`).

**CAL.** The control offers it in the snapshot (`calOffered`, `calEstimateMl`). The interface sends the weight only while CAL is
selected AND still offered; an offer withdrawn (another extraction, another profile, settings replaced) ends its edit and selects
the volume (`withdrawCalibration()`), and `MachineControl::cupWeightEntered()` ignores a weight without an offer or while water
runs.

## 4. One pass of `CoffeeMachine::update()`

The loop is cooperative: no RTOS, no `delay()`. A pass lasts well under 1 ms unless it draws, writes a block or sends the journal.

| # | Step | What it does |
|---|---|---|
| 0 | `oddPass_`, `consolePassStart()` | The pass flips its parity and gets its budget of waiting for the reader of the console. |
| 1 | `updateConsole()` | Letters answered (`SerialConsole::update()`, the journal a piece at a time in the even passes), then the lines `s`, `c`, `o`, `g` (one line per pass), then the weight and the battery of the scale handed to the control. Judged on the snapshot of the pass before. Reads `millis()` itself. |
| 2 | `updateInputs()` (section 1) | `ui_.pollInputs()`: each gesture handled at once, requests included (a start writes the settings and starts the pump here). THEN `now = millis()`, then the timeout of the settings mode. |
| 3 | `updateControl(now)` (section 2) | `updatePressure()` (windows filtered, overpressure safety, then the flow sensors read: the ONE call of `FlowSensor::update()`, in every mode) and the answer to `b`; `updateWater()`: the extraction and the cooldown (not in the steaming mode), the calibration, the valve by hand. |
| 4 | `updateDimmer(now)` | The level of the extraction to the dimmer, its fault; at rest, if the dimmer left the bus free, the water level sensor; the buttons lost; the ON/OFF switch (`checkMachineSwitch()`, ESP32 only). Decides whether the pass counts as a pass with the pump on. |
| 5 | `commands_.answerRequests(now)`, `checkSteamTimeout(now)` | The answers to `p`, `e`, `h`, `d`, `l`; the steaming mode forgotten. |
| 6 | `updateStorage(now)` | At rest, one reading of a past coffee shown again (`readPastCoffee()`). Any other pass: one waiting write of the data flash, if the control and the screen both allow it. |
| 7 | `updateBoiler(now)` (section 3) | The probe, the standby, the heater. |
| 8 | `control_.takeSnapshot(now)` | The snapshot of this pass. |
| 9 | `updateScreen(now)` (section 4) | `ui_.showMachine()`; `enterSteamingWhenFree()` (if it starts: snapshot again, `ui_.followMachine()`); `ui_.showStatus()`; then `ui_.draw(now)`, in the odd passes only while a journal is sent. |
| 10 | `commands_.answerGesture()` | The answer to a line `g` whose gesture is made: what the machine is after it. |
| 11 | `perfEndTasks()`, `notePumpPass()` | The times of the tasks; the longest pass with the pump goes to the journal line. |

At start-up `begin()` has its own order: outputs off first, the cause of the restart kept, the settings loaded, the welcome picture,
the sensors started under it (ending with the first snapshot), the first screen.

### Invariants to keep

`test_machine` checks most of them; a change that breaks one is a change of behaviour.

1. **The order of the steps** above, and inside `ExtractionController::update()`: `pauseExpired()`, the pump regulation,
   `waterMissing()`, `phaseOver()`, `puckTimedOut()`, `waterTooSlow()`, `nextPhaseOrEnd()`, `updateCountdowns()`, `targetVolumeReached()`, the volume
   period, `tooLong()`. A step that may end the extraction returns true and `update()` returns. Three points with it: `flags` is
   read again after each change of phase; `puck_.tick()` is called on every pass of an "Auto" pre-infusion, even when the phase is
   already over; the volume target is compared on every pass.
2. **The reads of `millis()`.** `now` is read AFTER the gestures: a start takes its own times from `millis()` and may have written a
   block (~50 ms); a `now` older than the start of a phase would wrap every elapsed time of the pass. The console step reads its
   own clock. Every later step gets the same `now`.
3. **The data flash.** A block operation erases and programs 1 KB and the loop waits (~50 ms):
   - ONE block operation per pass at most for the writes that can wait (`StorageScheduler::run()`), in this order: journal line,
     learned values (all that wait, in one operation), pressure of the OPV (`c opv [count] save`), settings (`SETTINGS_SAVE_DELAY_MS`
     after the last change), pieces of the curve, then the lines `S END` / `S DROP` and `NEWSHOT` (no write), then the boot log (`BOOT_LOG_WRITE_DELAY_MS`
     after the start);
   - NONE while the pump may have to stop: `MachineControl::flashQuiet()` (no extraction, flush, warm up, paused extraction,
     cooldown or calibration);
   - NONE while the screen would show it: `!ui_.animating() && !control_.snapshotStale()` (not in the pass where the final volume
     after the stop or a change of mode is about to be drawn, nor from a stop to the drawing of its graph of the pressure, nor in the pass where
     a sample makes the tail of that graph grow), nor in
     a pass that reads or draws a past coffee (some tens of ms too, `PastCoffees`; a journal line that waits is written before the list is read);
   - the writes that cannot wait are done at once by their owner, with nothing running: at a start, the settings
     (`saveSettingsNow()`) and what the last extraction left (`ExtractionJournal::prepare()`, `ShotLearning::prepare()`) are
     written BEFORE the pump starts; a journal entry that waits is written before a value it was made with changes
     (`writeJournalEntry()`). On the ESP32 the curve is not among them: it waits in RAM (section 7, step 2);
   - the order of the block operations is part of the behaviour (the stub EEPROM counts `blockOps`).
4. **The console budget is per pass** (`platform/ConsoleOut.h`): `CONSOLE_PASS_IDLE_MS` in all at rest, `CONSOLE_PASS_BUSY_MS` in all
   while the pump may run; once spent, the rest of what the pass prints is dropped. `consoleStart(idle)` before each answer says
   which applies by the state at THAT moment (a line printed in the pass that switches the pump on is an answer of its own). No
   answer has a wait of its own, and the console does not feed the watchdog.
5. **A start is immediate.** `startPushed()` starts the pump in the very pass of the push; the line `TARE` goes out before the
   writes of the start, and nothing waits for the tared weight.
6. **The extraction and a calibration never own the pump together**: the control refuses on its real state.
7. **The heater model never stops** while the probe is valid: `heater_.update()` is called in every state, with `heatAllowed` false
   where it must not heat, `probeSilent` true where the temperature is too old to correct the model, and a state where water goes through the boiler gives its flow.
8. **The journal and the screen take turns** while a journal is sent (`oddPass_`): together they could make a pass longer than the
   period of the pump regulation.

### Where every safety is

The list with one line for each, and who carries it out, is the header of `control/SafetyRules.h`: start there. In short:

- **`control/SafetyRules`** (pure functions, one per rule, tested alone by `test_safety_rules`): the overpressure and the transducer over its range
  while the pump runs, a transducer that gives nothing (a profile that needs the pressure refused, or stopped when it was started before that was known), a flush against the blind basket (a backstop: none starts with a utility), the empty
  tank, the dimmer that is silent, the probe that is not read any more. `MachineControl` gives the measures at the place of each in the pass and carries the verdict out: `checkPressure()` and
  `checkUtility()`, `checkBlindStart()` in step 3 (every mode), `checkDimmerFault()` in step 4, the two others where something starts.
- **Left where they are**, because each has a state or a time of its own, or is a step of a sequence: `NoFlowWatch` and the steps of
  `ExtractionController` (no water, pause, `DURATION_MAX`, basket forgotten, steam wand closed; the last two ask `wayBlocked()`, answered by the pressure or, without one to trust, by the
  flow: `BlockedWay`; `limitBlindPump()` then keeps the pump of a utility under the OPV), the lock of `PumpController`, `PressureSensor` (how many windows make an
  overpressure or a fault), `PumpDimmer::silent()`, `PressureCalibration`, `BoilerCooldown`, `TemperatureSensor::fail()`, `HeaterController`, the standby and the
  steaming timeout of `MachineModes`, the watchdog.

A new safety, or one that moves, is written in that header. The user does not want other limits (`../CLAUDE.md`, "Safety and limits").

## 5. Adding things

- **A new decision** (about the pump, the valve, the heater, the settings, the journal): in `MachineControl`, or in the module of
  `control/` it belongs to. Never in `CoffeeMachine`, never in `ui/`. If it needs a moment of the pass, it is a step of
  `MachineControl` called from `CoffeeMachine::update()` at its place in the order.
- **A new value the screen (or the console) needs**: one field of `MachineSnapshot`, filled in `takeSnapshot()`, once. Add it to
  the comparison of `snapshot()` in `test_machine`. Do not give the interface a module to read.
- **A new page of the screen** (as the profile screen): a value of `ScreenController::page()` at its rank, its drawing in `drawNewScreen()`,
  its step in `update()`, and `canDraw()` if the rows are drawn on it.
- **A new content of the volume field** (as the weight or the battery of the scale): one line of `ScreenController::volumeContent()`, at its
  rank, with its tag (which says the unit).
- **A new once-only event** towards the interface: a count in the snapshot (and its time if it is shown from then), compared by
  the reader with the count it handled last. Not a call from the control.
- **A new thing told to the bridge, the app or the scale, asked by nobody**: a function of `model/MachineEvents.h`, called by the control; its line in
  `console/ConsoleEvents`. Not a line printed from `core/`.
- **A new gesture**: its meaning in `UserInput` (a `UserEventType`), what it does in `UserInterface::userEvent()`; if the machine
  must act, a new function of `MachineRequests`, decided by `MachineControl` on its real state.
- **A new console command**: the letter or the line in `SerialConsole`; the answer in `ConsoleCommands`, from the snapshot and the
  settings in force; what it changes or what only a module can say goes through a new function of `ConsoleRequests`. Whatever
  touches the pump or the valve answers accepted / refused. Print through `platform/ConsoleOut` (never `Serial.print`), with
  `consoleStart()` first. The format of the lines is read by the bridge, the journal page and the app: change all sides together.
- **A new setting**: the field and its logic in `model/Settings` (per profile: `ProfileValues`); its place and its validation in
  `storage/SettingsStore` (a new layout: change `SETTINGS_MAGIC`, there is no migration); on the screen, the cycle and the limits in
  `ui/ParameterEditor`, what its row shows in `ScreenController::lookOf()` (`render()` and the fades both draw that look, with
  `drawContent()`), its row in `rowOf()` and `dirtyOfSetting()`; for the phone, its name and limits in `console/RemoteSettings`. The control reads it in
  `settings_`. A value the machine LEARNS is not a setting: it goes to `ShotLearning` and has its own place in the flash.
- **A new sensor**: its pins in `config/Pins.h`, what is board specific in `platform/`, its driver in `drivers/`, owned by
  `MachineControl`. If profiles need it, one more `ProfileSensor` bit, so that the menu only lists what the machine can run.
- **A new profile**: a JSON in `docs/profiles/` (made by hand, or with the tab Profiles of `web/journal_viewer.html`) with the next free `"slot"` (never a slot already used, 8 at most: `PROFILE_SLOTS`), then
  `tools/profile_to_header.py`, and the slot added to `test_profile_slots`.
- **A new delayed write to the data flash**: an entry of `StorageScheduler::run()` at its priority, ONE block operation per call,
  seen through a small interface declared in `storage/` (as `JournalWrites`, `LearnedWrites`) if its owner is in `control/`. Bytes
  go through `flashWrite()` of `storage/Flash` (build the ranges, one call; what it returns decides whether the write still waits), never `EEPROM.put/update`.
- **A new dependency between two folders**: change the table of `tools/check_layers.sh` and say why on its line.
- **A new mode, or anything new that runs**: every function of the table below asks "does something run?" for its own purpose. Go through
  them one by one.

### Who asks whether something runs

The answers differ on purpose: do not merge these functions. X: the function says "not now" in that case. "Runs" is `isActive()`:
an extraction (its wait and its pause included), a flush, a warm up.

| Function | Runs | Drops counted (`settlePending`) | Steaming | Cooldown | Calibration | No-water error | Standby | What it protects, and why it differs |
|---|---|---|---|---|---|---|---|---|
| `MachineControl::flashQuiet()` | X | | | X | X | | | The stop of the pump: only what may have the pump on. The drops and the steaming mode have it off: a block may be written. |
| `MachineControl::busy()` | X, or ran in the last snapshot | X | X | X | | | | What the console starts (valve by hand, calibration): the end of what ran must be shown first. Not the calibration, which its callers ask for themselves. |
| `MachineControl::valveTaken()` | X | X | X | X | X | overpressure lock only | | The valve held by hand: `busy()`, the calibration (it owns the valve) and the lock after an overpressure. |
| `MachineControl::startCalibration()` | X | X | X | X | X | X, not a pause (it runs) | X | The pump against a closed valve: nothing else may be going on, not even an error to be cleared. |
| `MachineControl::tareAsked()` | X | X | X | X | | X | | A weight that is being counted must not jump. A calibration is not looked at. It also wants a scale. |
| `MachineControl::readPastCoffee()` | X, or ran in the last snapshot | X | X | X | X | | X | A long reading, and a screen that something else takes: the past coffees are closed. It also waits for the journal to be written. |
| `ConsoleCommands::busy()` | X | X | X | X | X | | | A setting changed by the phone. On the snapshot: the console has nothing else, and the control checks again what it starts. |
| `ConsoleCommands::handleGestureLine()` | X | | | X | X | | | What the line `g` does otherwise than the hand: no start, flush or warm up over what runs, no stop without it. A start goes through a pause, a warm up over a flush. All the rest is refused where the hand is. |
| `UserInterface::atRest()` (false) | X | | | | | X | | What a gesture may set or start. On the snapshot. The steaming mode, the cooldown and the drops are asked apart by the gestures they concern (`steamingOrCooldown()`, `settlePending`). |

## 6. How the tests reach the firmware

The host tests (`test/run.sh`) never redefine `private` or `protected` (`run.sh` refuses it). A helper reads or acts, in this
order of preference:

1. **from outside**: the hardware of the stubs (`pins[]`, the clock `t`, `Serial.in` / `Serial.out`, `EEPROM.mem`, the pixels...)
   and `snapshot()`;
2. **a public `const` accessor**, only if the firmware could ask the same question;
3. **the one test access of the class**: `friend struct <Class>TestAccess;`, defined in `test/stubs/`.

The bodies of the tests call helpers (`extractionOf(m)`, `settings(m)`, `pressStart(m)`...), which are the only place that knows
where a module is. Details: [`../test/README.md`](../test/README.md).

## 7. Towards the ESP32

Facts about the code as it stands, what the target board changes, then a proposed plan.

**Mechanisms that exist because of the Nano R4** (one core, one cooperative loop, a data flash that blocks):

- `oddPass_`: the journal and the drawing in alternate passes, and the journal sent a piece per pass
  (`SerialConsole::continueJournal()`);
- `PerfScope` / `TaskScope` (`platform/Perf`): the times of a pass and of its tasks, the line `TASKS` of `p`, `slowPass` in the
  journal line;
- `platformTrace()` and `storage/BootLog`: where the loop was when the watchdog reset the board;
- the blocking block operations of the data flash, and everything built around them: one per pass, `flashQuiet()`,
  `snapshotStale()`, `animating()`, the writes before the pump. ONE condition is KEPT at the port: no write while the pump may have to
  stop (`flashQuiet()`, and so the writes of a start before the pump). On an ESP32 a write or an erase of the INTERNAL flash suspends the
  flash cache by default: the other tasks are suspended, the other core polls in a busy loop, and only the interrupts registered
  as IRAM-safe (`ESP_INTR_FLAG_IRAM`, code and data in RAM) run: the encoder must be so, or edges are lost (the flow pulses are
  counted by the hardware on the target board, see below)
  (read 2026-12-24 in the ESP-IDF documentation of the ESP32-S3, "SPI Flash API", "Concurrency Constraints for Flash on SPI1";
  it gives no duration). Two options are said to avoid it and are NOT evaluated: the code run from the PSRAM
  (`CONFIG_SPIRAM_XIP_FROM_PSRAM`) and the auto-suspend of some flash chips; that of the board (Puya, JEDEC ID 0x852018) is not in
  the list of ESP-IDF for the auto-suspend, which leaves the PSRAM. The others (one block per pass, `animating()`, `snapshotStale()`) can be reconsidered;
- the past coffees read a step per pass (`PastCoffees::step()`: the list, then one coffee) and drawn in a later one (`pastReadNow_`), and
  the two cases of `snapshotStale()` that go with long drawings: what ran has just stopped with a curve, a past coffee read or closed;
- the drawings kept in separate passes: the whole ring alone in its pass (`ProgressRing::changesAtOnce()`), the row that is left before the
  row reached (`ScreenController::leftRowFirst_`; the order itself was asked by the user);
- the graph in live drawn by parts, one per pass (`PressureGraph::drawPart()`), so that the regulation of the pump does not wait for a whole one;
- the times of the ring and of the graph, handed up to `CoffeeMachine` for the line `TASKS` (`takeRingMicros()`, `takeGraphMicros()`);
- the console budget per pass (`platform/ConsoleOut`), because the USB write of the R4 waits for the host;
- `platform/` itself: `PlatformRenesas.cpp`, `PinInterrupts.cpp`, `PressureAdcRenesas.cpp`, `I2cBusRenesas.cpp`, `MemoryUseRenesas.cpp`, `nano_r4/wiring_private.h`;
- `clearScreen()`, which fills the visible disc only, in bands: a plain `fillScreen()` again at the port (decided by the user 2026-12-27).

**What is already isolated:**

- `storage/Flash` is the only file that includes `<EEPROM.h>`, reads included: another storage changes this module only (`FlashXiao.cpp` on the ESP32);
- board specific code is only in `platform/`;
- the modules of pure logic (`BoilerControl`, `PressureFilter`, `PressureControl`, `FlowLimit`, `HoldMeasure`, `PuckResistance`, `SafetyRules`, `NoFlowWatch`, `BlockedWay`, `PhaseSetpoint`, `OnDemandWater`, `PhaseProgress`, `FirstDrop`,
  `StopDelay`, `ScaleVolume`, `LossCalibration`...) use no Arduino call beyond the types.

**The seams that become queues or copies between tasks:**

- the snapshot: read only, taken at one point of the pass, events as counts: it can become a copy taken under a mutex;
  but its two curves (`pressureCurve`, `pastCoffee.curve`) are POINTERS into buffers the control moves or overwrites
  (`model/PressureCurve.h`): their samples must be copied with it. Their version (`PressureCurve::version`) already says when the samples
  are others, and stays valid for a copy;
- `MachineRequests` and `ConsoleRequests`: calls that return nothing, or only accepted / refused and saved / not saved, in an order that a queue keeps;
- the weight and the battery of the scale, handed by the console step to the control (`scaleWeight()`,
  `scaleBatteryArrived()`).

**What is still a direct call across the sides**, all in `CoffeeMachine`: the steps of the pass themselves; `ui_.animating()` (the
flash waits for the screen); `ui_.validateDraft()` and `ui_.settingsReplaced()` (`ConsoleHost`); and the values `ConsoleRequests`
returns at once (accepted / refused, saved / not saved, the zero of the transducer, status lines; the learned values are published, see section 3).

**What the target board changes.** The board is a Seeed XIAO ESP32-S3 Plus, the very one the bridge runs on (there is no second XIAO, 2026-12-29), on the carrier described in
`hardware/board/docs/carrier_spec.md` of the repository esp32_coffee_screen ("the spec" below). **OPEN** = to be decided by the owner.

- **A reboot is no longer implied by the ON/OFF switch.** Four states last until a reboot, which today is the machine switched off and
  on: the probe fault (`TemperatureSensor::fail()`), the overpressure lock (`ExtractionController::pressureFault()`,
  `PumpController::lock()`), the detection of the water level sensor, tried at the start only (`WaterLevel::update()`), and the pressure lost for
  good (`PressureSensor::lost()`: a profile that needs it does not start; the one that was never good, `neverGood()`, is refused alike). The spec
  keeps the ESP32 powered with the machine off, and gives it a contact of the switch (AW9523 P0_3, closed = on).
  - **OPEN 1, answered 2026-12-24, confirmed 2026-12-28:** the electronics stay powered with the machine off; the ESP32 switches the screen
    off according to the state of the ON/OFF switch.
  - **OPEN 2, answered 2026-12-24, coded 2026-12-28 (step 3 below):** the ON/OFF switch is what clears the probe fault, the overpressure lock and the water
    sensor detection. OFF = outputs off and no heating; the edge OFF to ON restarts the ESP32, so "only a reboot clears it" keeps its
    meaning.
- **Pressure: the rate falls.** Today: 1000 readings per second, windows of 20 ms (one period of the mains, which cancels the ripple of the
  pump), taken by `platformPressureTake()`; the Kalman filter is tuned for them, the level of the pump is computed every 50 ms
  (`PRESSURE_CONTROL_PERIOD_MS`), and the overpressure safety wants `PRESSURE_MAX_WINDOWS` = 5 windows in a row (100 ms). The spec: an ADS1115
  on the I2C bus, "a few readings per second per channel at 128 SPS or more", two channels for one ratio (transducer and 5 V rail). The
  function `platformPressureTake()` stays the seam.
  - **OPEN 3, answered 2026-12-24:** "a few readings per second" is a loose wording of the spec. The ADS1115 converts up to 860 times per
    second, so the port keeps the 20 ms windows of today (50 per second), and with them the delay of the overpressure safety; it reads the
    5 V rail, which moves slowly, rarely. Measured 2027-01-02: the module of the carrier is not a chip of TI, a single conversion takes it 6.6 ms. So it
    converts all the time (one value every 1.17 to 1.30 ms), and the windows of 20 ms stay: "Step 1, what is written".
- **One I2C bus for more devices.** `PushButton` and `SteamSwitch` call `digitalRead()` in every pass; the bus carries the dimmer and, at rest,
  the water level sensor, one transaction per pass (`MachineControl::updateDimmer()`). The spec puts the start and select buttons, the
  steam switch and the ON/OFF contact on the AW9523 expander, on the same 100 kHz bus as the dimmer and the ADS1115: the "one
  transaction" rule needs a budget (who goes first, how often). The expander signals a change by a line of its own (INT), so it
  is read on a change, with a slow poll as a safety net. Its pins read low until it is configured, which is "pushed" and "closed" here:
  configure it before `PushButton::begin()` and `SteamSwitch::begin()`. A blocked bus also loses the button that stops the pump;
  the spec then switches the pump and boiler SSRs off, which are direct GPIOs.
  - **OPEN 4, answered 2026-12-24, for now, to be seen on the board:** the order of priority on the bus is probably the pressure sensor,
    then the pump (dimmer), then the I/O expander (start / stop button), which is possibly read on its interrupt. An exchange is about
    1 ms at 100 kHz (estimate, to measure).
- **The water level sensor by Trig / Echo** (GPIO 1 / 2) **or on the bus, found by itself**: `WaterLevel` keeps its median and its percentage, and does not know which. `DistanceSearch`
  tries two transports of the same shape in turn, `DistanceI2c` (the one of the R4) and `DistanceTrigEcho`, and keeps the one that gives a distance.
- **Flow pulses: the hardware counter (PCNT)**, no interrupt per pulse. The spec keeps the encoder on interrupts (its push comes on
  the line GA, which the counter cannot tell from a turn): it is the one whose edges a write of the flash could lose. The Echo pulse, if it is timed by an
  interrupt and not by the RMT receiver, would only give a wrong distance.
- **One SPI bus, settled by the board:** the probe (MAX31865) and the screen share GPIO 11 to 13, and no pin is left for a second bus.
  `drawArc()` opens one transaction for the whole ring (about 30 ms on the R4): with two tasks the control would wait for the drawing. So the bus has a lock that the control never waits for, and
  the drawings are cut in bands (written 2026-12-29: "The control and the display, two tasks" below).

**Rules the port adds:**

- **Time across tasks.** `UserInput::settingsTimedOut()`, `MachineModes::checkSteamTimeout()` and `Scale::fresh()` subtract unsigned stamps: one
  newer than `now` wraps to 49 days (the timeout comes at once, the weight is taken as lost). It cannot happen in one loop, since `now` is read
  after the gestures and the console. With tasks: drain the requests, THEN read `now`, and compare a stamp that comes from another
  task as a signed number (why, and its limit: [`DECISIONS.md`](DECISIONS.md), "a stamp compared with the `now` of the pass").
- **Restarts and writes asked by the network respect `flashQuiet()`.** The bridge restarts its chip when its loop is frozen
  (`bridge/src/bridge/LoopWatch.h`), and writes its flash for an app or firmware upload, the copy of the journal and the preferred access
  point. On one chip a restart would end an extraction and a write would suspend the control. The watchdog of the control itself does not wait: a
  frozen control cannot answer.
  - **OPEN 5, decided by the owner 2026-12-24:** no upload (firmware of the ESP32, APK) starts during an extraction, and an upload in
    progress is DROPPED when the start button is pushed: it can be sent again, and the start is immediate (invariant 5).
- **A failure of the network must not cost a coffee** (added 2026-12-27). FreeRTOS separates the tasks in time, not in memory, and a restart is
  always that of the whole chip. Three cases:
  - *a blocked task* (the web server waits for the rest of a cut upload): the control goes on, if it has its own task, of a higher priority,
    and never waits for a lock or a bus that the network holds;
  - *a restart the firmware decides* (`LoopWatch`): it waits for the end of the extraction, as said above. Better, remove its cause: a web server
    in its own task that gives up a silent sender after a few seconds. `esp_http_server` of ESP-IDF has such a delay (5 s by default,
    to check in the version used), but the routes of the bridge must be rewritten for it. For the headers and the silent connections this is
    done without it (`HeaderWaitServer.h`, below); a silent sender of a body still holds the server. `LoopWatch` is then the last resort. Never
    delete the blocked task alone: its memory, sockets and locks may stay taken;
  - *a crash* (memory overwritten, watchdog of the chip): nothing can delay it, the coffee is lost. **To check on the board:** the pump, valve
    and heater outputs stay off during the whole restart. How often the bridge crashes by itself is not known yet: read
    the causes of its starts before `link/` joins the control (step 4 on the board).
- **What the machine says by itself has its interface** (since 2026-12-27): `model/MachineEvents.h` (section 3). At the port another class than
  `ConsoleEvents` calls the scale (`tareScale()`); `core/` does not
  change. It is called from the control task: it hands over and returns, and copies a `LiveSample`, whose pointers are only good during the call.
  Still plain console text, left where they are because only a person reads them: the lines of a calibration (`updateCalibration()`,
  `stopCalibration()`), `CAL OPV stored` (`StorageScheduler::run()`) and `HELD FLOW` (`tellHeldFlow()`). They follow the destination of `ConsoleOut`, which
  must then be the one of whoever typed the command `c`.
- **The control keeps its own snapshot and publishes a copy.** It reads the one of the pass before in `updateExtraction()`,
  `snapshotStale()`, `busy()`, `readPastCoffee()` and `takePressureCurve()`.

### Target module map and order of the steps

PLAN PROPOSED BY THE REVIEW of 2026-12-24, **not yet validated by the owner** (**OPEN 6**), but for the split in two tasks, control and display,
decided on 2026-12-28 (end of this section).

| Task | What runs in it | What changes |
|---|---|---|
| control | `control/`, `pump/`, `boiler/`, `volume/`, `storage/`: the regulations and every write of what the machine keeps | the code is unchanged but for the steps below; the requests come in by a queue, copies go out: the snapshot with the samples of its curves, the settings in force and the learned values (the console reads both by reference) |
| interface | `ui/`, `display/`: the gestures and the screen | the code is unchanged but for the buttons and the steam switch, which `ui/UserInput` reads itself: on the expander they come from the control, which owns the I2C bus and acts on the start button itself (below); reads the copy |
| link | `link/`, a new layer owned by `app/`: the scale, the Wi-Fi, the web server, the updates of the app and of the firmware | replaces the bridge |

- **`link/`** may include `config model platform storage console`, never `control` or `ui` (a new line of `tools/check_layers.sh`). The scale
  (`TimemoreDot`) hands stamped weights and its battery in and takes the tare, through a small interface of `model/`
  (`scaleWeight()` and `scaleBatteryArrived()` are members of `MachineControl` today, in no interface). The web server uses
  `ConsoleRequests`, `ConsoleHost` for the settings, the snapshot, the learned values and the text of the journal (`storage/JournalText`).
- **The event log of the bridge** (`bridge/lib/EventLog`) goes to `platform/` and absorbs `storage/BootLog`. It is in RTC memory, which a power
  cut clears, where `BootLog` is in the data flash. **OPEN 7, decided by the owner 2026-12-28: yes**, the causes of the last starts survive a power
  cut: `BootLog` stays as it is, one small write per start.
- **What goes with the R4:** the USB host, the DFU, the console gateway and the pending image of the bridge.
- **The profiles are JSON files kept on the board** (decided by the owner 2026-12-24, not part of what OPEN 6 leaves to validate): the
  machine reads them at run time to describe its profiles, and the tab Profiles of the journal page lists, writes and removes them, where
  today it only downloads a file. `tools/profile_to_header.py` and the generated `Profiles.h` go with the R4. What follows from it:
  - the rules that the converter and the page hold today (`checkProfile()`, kept the same by `web/test_profile_editor.js`) are checked by
    the FIRMWARE, which refuses a file that breaks them: it cannot trust what the page sends;
  - the machine keeps the rule of the slots itself (never change the one of a profile that is there: its settings and its learned stop delay are
    kept under it), and gives a free one to a new profile. That of a removed profile may be given again (the owner, 2026-12-28; never before);
  - a profile is written and removed through `link/`, by routes protected like the other actions, never while an extraction runs, and by
    the task that owns the storage;
  - `makeMenuProfile()` stays the one layer that applies the settings of the menu (`MenuValues`, filled by
    `Settings::menuValues()` only) to a profile marked `"menu": true`;
  - a GaggiMate JSON must keep loading, within what the machine can do (`docs/profiles/ARCHITECTURE.md`).

  **Written 2026-12-28, tested on the PC only, never run on a board** (the files, the routes and the tab: "Step 4, what is written" below). The reading:
  - `readProfile()` (`model/ProfileReader.h`): the text of a file in, a profile or a refusal out (the phase, the path of the field as the profile
    editor names it, the reason). The rules, defaults and rounding are those of the converter: `test/profile_json_compare.py` gives
    thousands of profiles to both and compares every field;
  - `OwnedProfile` holds the names that a `ShotProfile` only points to, and gives that `ShotProfile`, unchanged;
  - `ProfileSlots`: the owner of each slot, and the lowest free one. `PROFILE_SLOTS` stays 9 (the owner, 2026-12-28: until the day one is
    missing): 4, 7 and 8 are free;
  - `JsonText`: a small strict parser of our own rather than ArduinoJson, whose floats are not always rounded as the compiler rounds those
    of `Profiles.h`, and which does not check the UTF-8. It allocates nothing and does not call itself, and adds no library to pin.

  The menu is a list that can be replaced (`profileUseList()`, `ShotProfile.h`); on the R4 it is `PROFILE_LIST` for good.

**On the R4, now** (no change of behaviour; each can be tried on the machine in use):

1. **Done 2026-12-26: the result of a write is returned.** `flashWrite()` gives a `FlashResult`, and what writes (`Journal`, `SettingsStore`,
   `BootLog`, `ExtractionJournal`, `ShotLearning`, up to `ConsoleRequests` and `ConsoleHost`) returns whether all of it is in the flash. It
   was read afterwards in two globals, correct only with synchronous writes in one loop.
2. **Done 2026-12-26: the maker of the journal text has left `SerialConsole`.** `storage/JournalText` gives the text piece by piece to whoever
   sends it (each reader has its own, with the buffer of its curve). All that the console writes, the journal included, goes through
   `ConsoleOut` to a `ConsoleDestination`: the USB, unless `consoleSetDestination()` gives another one.
3. **Done 2026-12-26: "take" functions in `platform/` for the pulses and the encoder**, like `platformPressureTake()`: `platformPulsesTake()` and
   `platformEncoderTake()` (`PinInterrupts.cpp`). The interrupt of the encoder only notes each edge, its lines and its time; `CJMCU111` decodes
   them in the loop. No driver masks the interrupts any more: `noInterrupts()`, which masks one core only on a dual-core ESP32, is in
   `platform/` alone.
4. **Done 2026-12-26: `PastCoffees` keeps sequence numbers**, no longer addresses of the data flash: `Journal::listCoffees()` gives them,
   `Journal::readCoffee()` looks for the number in the chain and refuses one whose line or curve has been overwritten since.
5. **Done 2026-12-27: the orders and the events are apart from their text.** The control calls `MachineEvents` (`tareScale()`, `sample()`,
   `samplesOver()`, `journalChanged()`), `console/ConsoleEvents` prints the same lines as before. The lines for a person stay where they were.

**On the board:**

1. `platform/` and the drivers, still in one loop (after OPEN 3 and 4). **Written 2026-12-28, tested on the PC only, never run on a board:** "Step 1,
   what is written" below.
2. The storage, with the curves away from the settings (`CURVES_IN_SETTINGS_BLOCK` is accepted on the R4 only). **Written 2026-12-28, tested on the PC
   only, never run on a board:** "Step 2, what is written" below.
3. The ON/OFF contact (after OPEN 1 and 2). **Written 2026-12-28, tested on the PC only, never run on a board:** "Step 3, what is written" below.
4. `link/`: the scale first, then the Wi-Fi and the web server (after OPEN 5). **The scale, the Wi-Fi, the web server and the updates: written 2026-12-28, tested on the PC only, never
   run on a board:** "Step 4, what is written" below.
   The profiles read from their JSON files, with the checks of the converter in the firmware, and the tab Profiles that writes them: written too, same state.
5. The interface in its own task, last (the transactions of the shared SPI bus are short since 2026-12-29): "The control and the display, two tasks" below.

**Step 1, what is written** (2026-12-28, env `xiao_s3`, `src/hw/platform/xiao_s3/`; the wiring is in `config/PinsXiao.h`). The R4 does not build any of it.

- *The I2C bus has its own task* (`I2cTask.cpp`), woken by a timer of the chip whose interrupt is on its core, away from the radio; the rest stays in one loop. Every 2.5 ms:
  a reading of the pressure, then ONE other thing (the dimmer asked by the loop, else the buttons). OPEN 3: the ADS1115 converts all the time, 860 times per second, and
  8 readings of its last result make a window of 20 ms. Its clock is not the one of the slots, so 3 to 5 % rms of a ripple of 50 or 100 Hz stays in the windows (on the PC; up to 13 % at 150 Hz with
  a genuine chip at the fast end of its clock): single conversions started by the ESP32 left nothing, but the module of the carrier is too slow for them. One code for it and for a genuine chip.
  OPEN 4: the order is pressure, dimmer, expander, but an expander that is late goes first.
- *The 5 V rail is read twice a second*, by an excursion of the ADC to its other input across two windows (`PressureSampler.h`): 3 readings are lost in the first and 2 in the second, replaced
  by those of 20 ms earlier plus what the pressure has moved by since (`PressureWindows.h`). Both windows stay good.
- *What the ADC cannot hide* (worst times on the PC, for the module, then for a genuine chip): it converts no more: 127 and 298 ms (values that repeat themselves start an excursion at once,
  which a quiet chip at rest does too); its input does not change any more: 600 ms, the pressure itself being right meanwhile; it has restarted: its configuration is read back in each window
  and written again, one window lost at most, no fault. An overpressure is seen in 142 and 140 ms at worst, for 5 windows in a row
  (from 12.2 bar; the ripple that is left can break the row just over the limit: 181 ms at worst at 12.1 bar, and a steady 12.0 to 12.05 bar may not be seen: on the PC, a ripple of 1 bar).
- *A sensor that is silent is a fault, never an old value:* an ADC that does not answer, a rail out of 4.5 to 5.5 V or a stuck task give windows with a
  ratio of 0, which `PressureSensor` already takes as a fault after 5 windows.
- *An expander that restarts alone reads as "start pushed, steam on"* (its pins come back as outputs at 0). Its configuration is read with the levels, and
  those levels are dropped if it is not the one written; a button must then be seen open before a push counts.
- *A crash does not release the pins* on this chip: the three SSRs are put off at the start of the panic, at the start of a restart and before `setup()` (`xiao_s3/SsrPins.h`).
  A restart also stops them being outputs until `setup()`: `esp_restart()` is wrapped at the link, so it is so whoever calls it, from any task, and nothing the loop still writes reaches an SSR.
- *A transaction that never ends* (the peripheral gives no interrupt: a disturbance) holds the I2C task for 1 s in the driver of ESP-IDF 4.4.7, whatever time it is given. The loop sees it in
  its passes and wakes the task (`BusWatch.h`, `xTaskAbortDelay()`), after 22 ms, 45 when it was itself waiting for the dimmer: the driver resets the peripheral, and a few readings are lost,
  no safety acts. Without that, or if the bus stays dead: the level of the pump does not move; the pressure is a fault after 120 ms (the coffee goes on, at the last level the dimmer
  got); the contacts are lost after 0.5 s, and the pump and the heater go off, by their own pins. The start button stops nothing during that half second.
- *Traps of this board:* no `attachInterrupt()` (`GpioInterruptsXiao.h`), no `SPI.end()` nor `Wire`, no internal pull-up on the flow inputs.
- *Not in step 1:* the storage and the use of the ON/OFF contact (steps 2 and 3, below).
- **OPEN 8, decided by the owner 2026-12-28, coded:** the buttons are lost while the pump runs (`platformContactsLost()`, 500 ms without the expander):
  the pump stops (`checkContactsFault()`, reason `BUTTONS` in the journal), nothing that needs water starts, the screen says "No button". The
  heater is off too, whatever runs, until the buttons are back (`contactsHeaterOff()`, decided the same day). Never on the R4.
- **OPEN 9, decided by the owner 2026-12-28, coded for both boards:** the pressure is lost in the middle of a coffee: it goes on, as before, at full power where
  the phase holds a pressure (the OPV limits it). The next ones, changed by
  the owner 2027-01-02 (no other extraction started before): only the profiles that need the pressure are refused, "No sensor", until it is back ("Flat", "Adaptive":
  `Settings::needsPressure()`), and the same whether the transducer is lost or never was good since the start (`PressureSensor::gone()`). The overpressure safety then sees
  nothing: only the OPV limits the pressure. "Clean" and "Descale" work on the flow then (the owner, the same day).
- *The timer of the task keeps its phase* after a long stop: it reloads itself, its interrupt is in IRAM and goes on during a write of the flash, and the slots are counted by its
  ticks (`SlotClock.h`). Readings shifted out of their slot would lose the pressure, and its overpressure safety with it.
- *Known, to do:* `analogWrite()` sets its timer again at each call, the fades of the
  backlight are to be looked at.
- *To measure on the board:* that the ticks do go on during a write of the flash; the length of a slot and the jitter of the timer; the ripple with the pump on; how long an SSR stays on after `abort()`;
  the levels of Echo (2.6 V calculated for 2.5 V needed) and of the flow inputs; the encoder during a write of the flash; the screen at 20 MHz (`TFT_SPI_HZ`, the first start), then at 40;
  the ripple of the pump that is left in the windows, and the time the ADC takes to change its input at 100 kHz, warm too: 6.0 ms at most, else `SETTLE_US` changes (`PressureSampler.h`); that its
  configuration reads back as it was written: if not, no window is ever good.

**Step 2, what is written** (2026-12-28, `storage/FlashXiao.cpp`; the curves 2026-12-29, `storage/JournalXiao.cpp`). Nothing of it has run on a board. `Flash.h`, the
addresses of the settings, of the learned values and of the starts, and all that uses them are those of the R4. The journal is not.

- *A copy in RAM* of the 8 KB, loaded at the first use, answers every read. A write stores each zone that changes, whole, then changes the copy. A
  zone refused leaves the copy as it was and `written` false: its owner asks again, as on the R4.
- *The zones are in one table*, `storage/FlashZonesXiao.h`, checked at the build (no hole, no overlap). A zone whose size has changed reads as blank.

| Zone | Where |
|---|---|
| the settings; the learned values; the causes of the starts | NVS, partition `machine`, one value each |
| the 50 lines of the journal | LittleFS, `/journal.bin` |
| the curves (no zone: files of their own) | LittleFS, `/curve_<slot>.bin`, one per line of the journal |

- *A file* has a header (magic, size, CRC-32), because LittleFS does not check what a file holds. It is written under another name, read back, then
  renamed. Missing or damaged: that zone is blank, the others are kept.
- *One curve per coffee, for every line* (decided by the owner 2026-12-29): `storage/CurveFile.h` has the format and its table. Each value has its own period, written in the file:
  50 ms for the pressure and the pump, 100 ms for the volumes In and Out since the start, the weight and the setpoint, 500 ms for the temperature and the heater. 12.3 KB for 90 s,
  17.8 KB at most: the whole coffee, up to 130 s. The file of a line has the number of its slot, so the newest takes the place of the oldest at once, and nothing is ever listed or cleaned.
- *The screen draws the points of 500 ms of the R4:* `CurveRecorderXiao` keeps the `FlowRecorder` for the live graph and the result, and `CurveFileReader::toSamples()` makes the same points,
  to the unit, from a file, for a past coffee and for the command `j`. So nothing above `Journal.h` differs, and `j` says the same thing on both boards.
- *The date of the coffee* is in its file: seconds since 1970, UTC, taken when it starts (`xiao_s3/WallClock.h`), 0 when it is not known. The task of the network asks the internet for it, as the
  bridge does (`configTime()` in `wifiBegin()`); the loop only reads the counter of the chip. Without network the coffee has no date, nothing else changes. The page shows it under the curve, in the
  time zone of the browser.
- *Written at rest, a block of the file system per pass* (six passes for the longest), then read back, then renamed. The curve being recorded and those that wait are in the PSRAM, three places
  (`CurvePool.h`): a coffee that starts does not wait for the curve of the one before. A power cut loses the curves that wait, not their lines. A flash that refuses the same curve five times: it is
  given up, and said on the console.
- *The web server reads the file by itself* (`GET /curve?n=`): the loop tells it the number and the mark of each line in atomic words, and a file replaced during the reading has a wrong
  checksum, so it is read again. The page draws the curve at 50 ms; `/fast` is of the bridge only.
- *To remove the journal of the R4 later:* `JournalR4.h`, `Journal.cpp`, `CURVES_IN_SETTINGS_BLOCK`, its addresses in `FlashMap.h`, and the choice in `Journal.h` and `CurveRecorder.h`.
- *The partition `machine`* (`partitions_xiao_s3.csv`) is not `nvs`, which the Arduino core erases at a start when it is full or of another version. It
  is erased in the same two cases, by our code, which says it on the console (nobody reads the console that early: to look at on the board).
- *A medium that does not work* does not stop the machine: its zones are blank, and nothing is written there.
- *The access to NVS and LittleFS* is behind `platform/xiao_s3/FlashMedium.h`. `test/test_xiao_flash.cpp` puts a false one there, and cuts the power
  at each of its operations. It proves our order of the writes, not NVS nor LittleFS.
- *From the R4* come the settings and the learned values (`tools/mapping/flash_backup.py`), not the history: the journal and its curves start empty (decided by
  the owner 2026-12-29).
- *Before the first flash of the board:* the table of the partitions goes by the USB. An update over the Wi-Fi does not change it.
- *To measure on the board:* the longest write in NVS and in LittleFS (both cores stop), above all `saveSettingsNow()` and the line of the journal before the pump
  starts: 100 ms of stop read as a pressure fault, which makes "Clean" start blind (its phases may last longer) right after a change; that the pressure comes back
  after a write; the first start, which formats LittleFS with the screen still dark; 30 power cuts during writes.

**Step 3, what is written** (2026-12-28, `control/MachineSwitch.h`, `MachineControl::checkMachineSwitch()`; `test/test_machine_switch.cpp`). Nothing of
it has run on a board. The Nano R4, which its switch cuts, never sees a move.

- *Off* (held `MACHINE_SWITCH_HOLD_MS`, 100 ms): what runs ends as if stopped by hand (reason `USER`), the valve closes, no heat, the steaming
  mode is left without its cooldown, a value being set is validated (`UserInterface::followMachine()`), the screen goes dark, and neither a gesture nor the console starts anything. The loop goes on: the last drops
  are counted, the journal and the settings are written, the console answers. With the switch open at the start, nothing is lit, not even the
  welcome picture; an expander not read yet counts as on.
- *On again:* once the last drops of a coffee cut just before are counted, what waits is written (settings, journal line and curve, learned values,
  pressure of the OPV, cause of the start), then the board restarts (`platformRestart()`, cause "software"). `StorageScheduler::drain()` takes the
  place of `run()`: same order, one block per pass, without the delays. A flash that refuses its writes does not keep the machine dark: the
  restart comes `MACHINE_RESTART_WAIT_MS` (5 s) later at most, and what could not be written is lost. Off again meanwhile: no restart.
- *The buttons lost are not an off:* the switch keeps its last good position (OPEN 8 has already stopped the pump and the heater).
  So an expander that dies with the machine off keeps the screen dark until the board is unplugged; the console says "the buttons do not answer".
- *TB5 unplugged or its wire cut reads as off:* dark screen, nothing works; the console says why.
- *To measure on the board:* that no spike with the pump on holds 100 ms; that the outputs stay off through the restart; that the dimmer, which
  stays powered, reads 0 Hz after the mains was cut and that the reset of its driver brings it back; the dark screen at a start with the switch open.

**Step 4, what is written** (2026-12-28, `src/link/`, `model/MachineLink.h`). Nothing of it has run on a board. The Nano R4 builds none of it, and its
`CoffeeMachine` has no link: its scale stays the one of the bridge.

- *The seam* is `model/MachineLink.h`, which extends `MachineEvents`: the sketch gives a `LinkXiao` to `CoffeeMachine`. The main loop calls it and it
  never waits: the tare asked goes out, the battery and the newest weight come in, and twice per pass it is told
  what the machine is, with whether the flash may be written (`flashQuiet()`).
- *Shared with the bridge, by its own files:* `env:xiao_s3` takes the libraries from `bridge/lib` (`lib_extra_dirs`), and `link/` includes the pure headers
  of `bridge/src/bridge/` by their path. Nothing of the bridge moves but the HTML of its console, now in `ConsolePage.h`: the same page, byte for byte. The
  bridge goes with the R4; these files come here then. The journal page is embedded by `tools/embed_page.py`, with the shim of the bridge.
- *The tasks:* the main loop is alone on core 1 with the I2C task; the core 0 has the radio, the scale (priority 3), a watch (2) and the web server with the
  Wi-Fi and the files (1). The events of the Wi-Fi are moved to core 0 (`ARDUINO_EVENT_RUNNING_CORE`), and the watchdog no longer watches the idle task of
  core 0: a server that spins would have restarted the board in the middle of a coffee. The main loop and the I2C task are watched as before.

  | Task | Core | Priority | Woken by | Stack | Task watchdog | May block on |
  |---|---|---|---|---|---|---|
  | `loopTask` | 1 | 1 | never sleeps | 16 KB | 6 s | the I2C task 20 ms, the console 100 ms per pass (1 s at rest), the flash |
  | `i2c` | 1 | 20 | the timer (2.5 ms), a request, else 10 ms | 4 KB | 6 s | one transaction: 3.3 ms with SCL stuck, some 45 ms if the peripheral gives no interrupt (1 s if the loop does not run) |
  | `scale` | 0 | 3 | a tare, else 10 ms | 8 KB | no | a connection, seconds |
  | `webwatch` | 0 | 2 | 1 s | 3 KB | no | nothing |
  | `web` | 0 | 1 | 2 ms after each turn | 12 KB | no, `webwatch` (60 s) | the browser, 60 s per answer; a silent upload without a limit |

- *The hand-over* (`HandOver.h`, the picture is in `LinkXiao.h`): a line for the console in one place, the text of the console in a ring, one word of state, the
  number and the mark of each line of the journal, flags. The loop never waits for the other side, and no task of the link touches the machine.
- *A console line of the network* is read by `SerialConsole` as one typed on the USB port (`model/ConsoleSource.h`): same answers, same refusals, so nothing starts with the
  machine off. It never goes into a line half typed on the USB port, which is dropped after 5 s. A line given up by the server (6 s) is
  taken back: a "g start" cannot act late.
- *A line that waited is refused:* the server answers one request at a time, so a `g start` behind a slow download would act when its sender has given up. If the server was not idle in the
  last 2 s (`HeldServer.h`), what may start the pump or open the valve (`console/LateLine.h`) and the tare get 503; what stops never does. One answer lasts 60 s at most.
- *A request cut in its headers, a silent connection:* the server is that of the bridge (`bridge/src/bridge/HeaderWaitServer.h`): a request goes to the core once its
  headers are all there, 2 s without a new byte drop it, and a client that has sent nothing leaves its place after 1 s if another waits. Tested on the PC only
  (`bridge/test/test_header_wait.cpp`, the timing rules): never run on a board on the machine side.
- *A limit of this core:* the body of a POST is read whole in memory before any handler is called, for every route but the uploads, whatever its `Content-Length`. No early refusal is possible
  without changing the core. A huge one ends in a failed allocation (in the PSRAM) and a closed connection: to try on the board.
- *Not written: the trace of the boiler.* `t 1` answers `TRACE on`, but `LinkXiao::boilerStep()` keeps nothing and there is no route `/temp` (the list of the commands, shared
  with the bridge, names it). To do: a ring in the PSRAM, as `bridge/src/bridge/TraceRing.h`.
- *What the console says* goes to the USB port and to the ring (`ConsoleTee`). A USB reader that stalls is waited for 50 ms, then left behind.
- *The routes* are those of the bridge (`WebXiao.h`), with its checks (`X-Coffee`, the names in `Host`), its formats and the keys of its `/state`, plus
  `machineOff`. `h`, asked every 2 s, is answered from the word of state with the text of the console (`console/HeatLine.h`). `/log` gives the causes of the starts
  (`BootLog`), then the events of the network, kept in the RTC memory as on the bridge.
- *Restart asked by the network* (`MachineControl::askRestart()`): a new firmware received, or a server frozen for 60 s. The control waits: nothing runs, no steam, no valve held by hand, no
  fault that the restart would clear (`faultLatched()`: probe, overpressure, transducer lost, no water: the boiler must not heat again with nobody there), nobody has touched the machine for
  10 s (`RESTART_IDLE_MS`); it writes what waits, one block per pass, then restarts. Whatever starts meanwhile puts it off.
- *The Wi-Fi* keeps the rules of the bridge. No scan during a coffee, the radio is the one of the scale: the core, which joins again by itself after a loss, is held back too
  (`setAutoReconnect()`). A network lost during a coffee comes back after it. Its name is `coffee-screen-esp32` (`LINK_HOST_NAME` in
  `platformio.ini`), as long as a bridge is in service under `coffee-screen`: the XIAO leaves that place, the ESP32-S3 NANO probably takes it for a time.
- *The scale* (`ScaleXiao`): a task on core 0 runs `TimemoreDot::update()`, which blocks for seconds while it connects, and sends the tare. The main loop
  takes the newest weight itself, a copy under a short lock: no queue, and no old weight can be waiting in one. Its time is the one it is taken at, as for a
  line `w` of the console. The battery first, the weights 1.5 s later at most (`ScaleFeed`): the rules of the bridge.
- *A tare is sent at once or never:* asked while the scale is away, or more than 0.5 s ago, it is dropped (`TareRequest`).
- *The flash* (`FlashGate`): each write of the link is a piece of 4 KB at most, and looks at the gate just before; the radio starts at rest. A start that comes during
  a piece waits for its end, some tens of ms, then no other begins. During it (ESP-IDF 4.4, read in the libraries installed) the writer holds the mutex of the flash and has priority 24, a task of the
  same priority spins on the other core, both schedulers are suspended, the cache and the PSRAM are off: the I2C task (20) stops too. Reading a FILE does the same, for some 0.1 ms per 4 KB (calculated).
- *The files* (`xiao_s3/FileLock.h`): LittleFS has one mutex for the whole file system, waited for without a limit. So every operation on a file is under a lock of ours, that the loop only
  TRIES (`FileTry`) and the web server waits for (`FileTurn`), one operation at a time. Order: ours, then the one of LittleFS, then the one of the flash; none in a critical section.
  - *Long ones, at rest only (`FlashGate`):* the count of the blocks used (an app received, `/status`), the removal of the old app, the first block written after a start (a search of the
    free ones). *Short ones, also under a coffee:* 1 KB of the app read, a curve (17.8 KB at most), a profile.
  - *The loop finds them in use:* the line of the journal stays in RAM and counts as written for all the rest (its number, its curve, the weight added to it); its file is written at the next
    occasion, before any curve (`flashLate()`, `FlashXiao.cpp`). A curve and a reading go on in a next pass. A start therefore never waits for a file, and a restart asked by the control
    writes this first. A power cut or a crash before that loses the lines that are only in RAM.
  - *NVS has a mutex of its own, still waited for:* the settings of a start wait for the write of the radio or of a pairing in progress. These are at rest only, one value at a time. To measure.
- *The keys of the scale:* a pairing writes its keys in NVS: a scale whose key is not kept here is connected at rest only, and the keys are neither written nor deleted
  while the gate is closed (a scale that lost its own key, a start pushed during a pairing): it is paired again at rest. An already paired scale comes back in the middle of a coffee too, as with the bridge.
- *The updates* (`UpdatesXiao`, `GuardedUpload.h`): `POST /update` takes the firmware of this board, `POST /app` the phone app, `/app.apk` gives it to the phone, with
  the Digest of the bridge. OPEN 5: refused (409) while the machine works, and an upload in progress is dropped for good at the first piece that comes after
  a start. Each piece received (1.4 KB at most, so one sector of 4 KB erased) looks at the gate.
  - *The firmware* goes in the partition that does not run. It is used only if it is whole, verified by its hash, for this chip, and holds the text
    `COFFEE_BOARD=xiao_s3`: the firmware of the bridge is a valid image for the same board, and would leave a machine without its program. Then the
    restart is asked, as above: at rest only. The partition is chosen during that restart, the only moment when nothing can be delayed (the image is verified once more): a power cut
    before it keeps the old firmware. The SSRs are off before this check, which is a shutdown handler: `esp_restart()` begins by them.
  - *No way back by itself,* as on the bridge: the Arduino core takes a new firmware for good as soon as it begins (one that crashes before is left by the
    bootloader). A way back would need `verifyRollbackLater()` to return true, then `esp_ota_mark_app_valid_cancel_rollback()` once the network is joined (it writes the flash: at rest); until then ESP-IDF
    refuses any other update. One that starts but does not join the network is replaced by the USB port. No ArduinoOTA: one way in, with one set of rules.
  - *The room of the machine comes first* (`FileRoom.h`): an app may take what is left once 50 curves of the longest coffee, 12 profiles at their longest, the journal and the copies
    made before each replacement are counted (1.4 MB), even when they are not written yet. So no curve nor profile is refused because of an app. The old app is removed before the new one comes.
  - *The app:* what a dropped upload leaves is removed at rest, not when it is dropped (closing a file writes).
- *The profiles* (`storage/ProfileFilesXiao`): 12 places, one file each in LittleFS (`/profile_<n>.json`): 0 to 8 are the slots, 9 to 11 the utilities. A place without a file has
  the profile of the firmware; a file that says "removed", with the ids it is about, leaves it empty. So a new board has the menu of the R4.
  - *A file refused, damaged or gone* (NVS records which places had one) never stops the start: the profile of the firmware comes in if it is the same one, else nothing, and the place is kept:
    settings, learned values and name in the journal wait for the profile to be sent again, or removed. `/log` and the list say why, and `GET /profiles?id=` still gives the text.
    `current_auto` is always there.
  - *The file system* is formatted only if it cannot be mounted, 3 times in a row for one that holds something. The log says it, and the cause.
  - *A change is checked first,* in the task of the web server: the reader, the slots, and what this machine asks over it (`onThisBoard()`: the defaults of the settings
    fit in their limits, "Manual" and "Time" have the one phase the machine runs its own way). A refusal names the field.
  - *Then the text is written apart* (`/profile.tmp`, pieces of 4 KB, each looks at `FlashGate`) and read back.
  - *Then the main loop takes it,* in its storage step (`CoffeeMachine::changeProfile()`), and only at rest: nothing runs or waits to be written, nobody has touched
    the machine for 2 s (`PROFILE_CHANGE_IDLE_MS`), no setting being edited, no result nor past coffee on the screen, "Clean" not chosen. After 5 s without that the web server
    takes it back and answers 409: nothing has changed, nothing acts late.
  - *The order in the flash:* the names for the old lines of the journal, the blank settings when the place changes hands, then the RENAME of the file, which alone decides, and the owner of the place
    (NVS). A refusal before the rename puts the settings and the learned values back. A cut before it leaves the old profile (with its default settings, if it was being replaced by another or removed), after it the new one; the start
    repairs the rest. Never half a file, never the settings of another.
  - *A line of the journal* whose slot has changed hands or name keeps the old name (NVS, `journalUseNames()`), told by its number and its values.
  - *The routes* (`ProfilesXiao`): `GET /profiles` the list, `GET /profiles?id=` the text of one, `POST /profiles` (the JSON as the body) writes, `POST /profiles/remove?id=` removes, with
    `X-Coffee: 1` as the other actions. 400 refused (`{"field", "why"}`), 409 the machine is in use, 500 the flash refuses.
  - *The tab Profiles* works with them when the page says `window.machineProfiles`, which `tools/embed_page.py` adds for this board only. Elsewhere (the bridge, a file, the app)
    the same page sends nothing, as before. What a GaggiMate file lacks is proposed there, and written when the user agrees.
- *To measure on the board:* the connection and the weights beside the screen, the Wi-Fi and the I2C task; a coffee started while the scale connects; the stacks and the
  memory left (`/memory`); how long the loop stops for a change of profile (up to some five
  writes in one pass, at rest) and the stack it takes there; how long a piece written by the link delays a start, the search of LittleFS for a free block included; whether the radio writes in NVS by itself;
  the coffee and the scale while the rest of a dropped upload still arrives; an update from end to end.

**An alternative for the order: the machine alone first, the present bridge kept.** PROPOSED BY THE REVIEW of 2026-12-27, **not decided** (part of
**OPEN 6**). The steps above are unchanged; it says when step 4 begins, and what is in service until then.

- *It needs a second board for the bridge:* the XIAO becomes the machine (the owner, 2026-12-29); the ESP32-S3 NANO the bridge started on can do it, with a radio about 28 dB weaker.
- *What:* port the machine alone (steps 1 to 3) and use it with the present bridge, on its own board, still connected by the USB. `link/` joins
  afterwards, once the control is proven on the new board.
- *Why:* on one chip a crash of the network code restarts everything, the control included, while today the R4 goes on (see "A failure of
  the network must not cost a coffee" above). The control would be proven before the network shares its chip. The causes of the bridge's
  own starts are now kept (top of its `/log`): they tell how often that happens, and so what this order is worth.
- *When it is decided* (the owner, 2026-12-28): after some weeks of `/log`, kept since that day. No `CRASH` line: everything on the ESP32, as in the steps
  above. `CRASH` lines that come by themselves: the bridge is kept first, and their cause is looked for (its board is then not taken yet, or the NANO stays the bridge).
- *Cost:* the bridge finds the R4 by its USB vendor / product and updates it by its DFU bootloader. An ESP32-S3 has another USB identity and another
  update method: both must be adapted in the bridge, work that is thrown away when `link/` replaces it.

**The screen drawn in memory first (a full image).** PROPOSED 2026-12-28, **to measure on the board, not decided.** Today each element is drawn
straight on the screen, because an image of 240 x 240 pixels takes 115 KB and the R4 has 32 KB of RAM. Much of `ScreenController` comes from that: what
is dirty, what to erase and in which order, a drawing spread over several passes. The ESP32-S3 board has PSRAM for a full image: draw the
new image in it, then send only the bands that changed. No flicker to avoid any more, and much of that tracking goes.

- *Order:* port the screen as it is first, to have a reference to compare with; then this trial, with step 5.
- *To measure:* the time to send an image (by calculation, for a full one: about 46 ms at the 20 MHz of the first start, 23 ms at 40 MHz) and the time to draw in PSRAM, slower than the
  internal RAM.
- *The probe on the same SPI bus:* it is read every 250 ms (`SENSOR_PERIOD_MS`), 4 bytes at 1 MHz (about 0.03 ms). A reading some ms late does not
  matter to the boiler; what matters is that the task that reads it also takes the pressure (windows of 20 ms), sets the pump (every 50 ms) and
  carries the safeties. So the control NEVER waits for the bus: if the screen holds it, the probe is read in a next pass.
- *No reading for 1 s: the heater goes off* (**decided by the owner 2026-12-28, coded the same day** for both boards: `SafetyRules::probeSilentHeaterOff()`, asked by
  `MachineControl::updateHeater()` in every pass, so also when the reading was skipped), and comes back with the readings. It is not a fault of the probe, which
  lasts until a reboot: `TemperatureSensor::isValid()` must stay true then, a false one refuses the next coffee (`SafetyRules::probeFaultRefused()`). At full power the boiler gains about 1.1 °C per second, and `HEATER_OVERHEAT_C` sees nothing with an old temperature.
- *How the screen leaves the bus:* rule 3 just below.
- *Until then:* `ScreenController` is not cut up. If the fades of the rows change before the port, they are the one part worth a class of its own.

**The control and the display, two tasks.** **DECIDED BY THE OWNER 2026-12-28.** The control measures, decides and drives; the display (the interface)
draws and takes the gestures. A long drawing no longer delays the control. The seams exist already: the snapshot one way, the requests the other.
Everything runs in one loop first (steps 1 to 4), so that a fault of the port is not mixed with one of the tasks. Three rules keep it simple:

1. *Nothing is shared, all is copied.* The control publishes a copy of its state, the samples of its curves included; the display never reads a
   variable of the control.
2. *The requests go through one queue*, in their order; the control decides, as today.
3. *One lock, for the SPI bus.* The display takes it for one band (about 10 lines: by calculation 2 ms at 20 MHz, 1 ms at 40) and gives it back. The control tries to take it
   WITHOUT waiting: taken, the probe is read in a next pass. Nothing bounds that wait by itself: the control cuts into the display in the middle of a band, so nearly every
   try finds the lock taken while an animation lasts, and the heater goes off after 1 s. Hence the flag below.

*The mechanisms of that split.* PROPOSED, only the lock of the SPI bus is written (D11 to D19 of `docs/architecture_esp32_fr.html`, with the pseudo-code):

- *Control:* core 1, priority 10, `vTaskDelayUntil()` 5 ms, 12 KB of stack, watched by the task watchdog. It may block on the dimmer (20 ms at most, about 3 normally) and on the flash at rest,
  never on the SPI bus nor on the display. *Display:* core 1, priority 1, the present `loopTask`.
- *The snapshot:* 176 bytes, and two curves of 180 points on 2 bytes: some 900 bytes, a few microseconds by calculation, short enough for a critical section (`portMUX`).
  *The queue:* `xQueueSend()` with a timeout of 0, 16 places; the draft goes by value (`Settings`: 236 bytes), so about 4 KB.
- *The SPI lock is a FreeRTOS mutex of ours* (**written 2026-12-29**, `platform/SpiBus.h`, tested on the PC only, in use in the one loop already, where every try succeeds). The display takes it per band with `portMAX_DELAY`; the control with a timeout of 0, and tries again in its next period. A binary semaphore has no
  owner; a critical section of 2 ms would delay the tick of the I2C task and the edges of the encoder. With a timeout of 0 the priority inheritance never acts: it is only a net under a later mistake.
- *Every access goes through it first*, the diagnosis of the probe included: `SPIClass::beginTransaction()` of the core (2.0.17, read) takes a mutex of its own, then `spiTransaction()` a second
  one, both with `portMAX_DELAY`, and there is no "try". Neither is recursive: a transaction inside a transaction blocks its own task. The transfers are polled, 64 bytes at a time: no DMA.
- *The flag "probe waiting":* set by a try that failed; the display looks at it between two bands and leaves the bus free until the probe is read, for one period of the control at most
  (6 ticks: `xiao_s3/SpiBusTurns.h`). One tick (1 ms) is NOT enough: the control only comes back 5 ms after its try. Nobody waits: the bus is kept, nothing is given back.
  Bound, by calculation: one failed try, so 261 ms between two readings; two more tries for each pass that waited for the dimmer before the probe.
- *The bands are cut in one place*, `Screen::openWindow()`: a window too high is sent as several ones, and the bus is only given up between two windows. The files that draw know nothing of
  it. On the R4 the bus has no lock and no band: every function kept its size.
- *A display that hangs with the bus:* the control goes on, the heater goes off after 1 s without a reading.
- *A control that hangs:* the I2C task would switch the SSRs off after 1 s. It must count its own passes, not the ticks of `SlotClock`, which go on during a write of the flash.

*The start button is read by the control*, not by the display: a display that hangs must not keep the pump running, so its push STOPS whatever happens.
**To design at step 5:** a push that STARTS while a setting is being edited. Today the interface validates the draft before the push
(`UserInterface`, `validateDraft()`), so that the coffee starts with it, and at once (invariant 5); the order of the two must stay the same.
**Also to design at step 5:** the list of the profiles. The display reads it (names, `profileAt()`) and the control replaces a profile of it when the
network sends one (`CoffeeMachine::changeProfile()`): with two tasks the display needs its own copy (D27 of `docs/architecture_esp32_fr.html`).
