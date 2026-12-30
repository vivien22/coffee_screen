# machine/ (the coffee machine, Nano R4): working rules

Espresso-machine controller (Ascaso Steel Uno Pro) on an Arduino Nano R4 (RA4M1): GC9A01 round display, CJMCU-111 encoder, MAX31865
+ PT100, heater driven by a model of the boiler, pump (SSR + dimmer) and 3-way valve, two flow sensors, a pressure transducer.

These are the rules IN FORCE for whoever changes this folder. The common rules of the repository (git, "pousse", commits,
languages, the version, `tools/check.sh`) are in the `CLAUDE.md` at the root. Paths below are relative to `machine/`.

| To know | Read |
|---|---|
| what the machine does (screens, gestures, extraction, journal, safeties, wiring, every option) | `docs/DOCUMENTATION.md` |
| how the code is organised (layers, owners, data flows, one pass, where a new thing goes) | `docs/ARCHITECTURE.md` |
| why it is so (what the user asked, validated, measured, refused; what was tried and dropped) | `docs/DECISIONS.md` |
| what was tried on the machine and on the simulator, what is left to try | `docs/TRIALS.md` |
| how a test reaches the firmware | `test/README.md` |

When a behaviour, a constant or a structure is decided, add an entry to `docs/DECISIONS.md` and keep this file to the rules: no
dated notes, no history here.

## Build (PlatformIO, env `nano_r4`)

- The PlatformIO project is this folder (`platformio.ini`, `src_dir = .`): run `pio` from here. `pio run` builds, `pio run -t
  upload` flashes. If the upload cannot find the board, a double push on RESET puts it in its bootloader. The USB serial loses what
  is printed before a monitor has opened the port.
- `master` is for the Nano R4 only (256 KB of flash, 32 KB of RAM). Do not port anything back to the branch `r3` unless asked.
- No flash budget. RAM budget 24000 B: `./tools/check_flash.sh` builds, shows the sizes and fails over it (a stack overflow corrupts
  the memory without any message); the CI and `tools/check.sh` run it.
- Stack frame of a function: 512 B at most (`tools/check_stack.sh`, after the build, same runs). The known larger ones are in its list
  `KNOWN`, each with its own ceiling: make a frame smaller rather than adding a line or raising a ceiling.
- What is board specific lives in `src/hw/platform/` and nowhere else.
- A new file of the firmware goes under `src/`, or the version would not follow it (root `CLAUDE.md`, Versions).

## Pins (`src/common/config/Pins.h`)

- Pump SSR D4 (after the dimmer, which is on the hardware I2C: D1 SDA / D0 SCL, external 10 k pull-ups needed), valve A3, flow In
  A1, flow Out A2, start button A0, select button A5, steam switch A6, pressure transducer A7, backlight D9.
- The flow inputs need an external interrupt: A1 and A2 have one (D2 / D3 too), A4 and A5 do not.
- A4 is free. The water level sensor of the tank (0x57, optional) shares the I2C bus of the dimmer (0x50): one transaction per pass in
  all, the dimmer first, the sensor asked at rest only (`MachineControl::updateDimmer()`).
- A GPIO gives 8 mA at most. The backlight is driven by `analogWrite` only, never `digitalWrite`.

## Code conventions (asked by the user)

- Identifiers and comments in English. Comments are generous and say WHY, in the present tense: what the code does, not what it
  was. A date in a comment only dates a measurement or a decision of the user; the history goes to `docs/DECISIONS.md`.
- The code is airy (blank lines between steps) and easy for a human to read before it is short. The word is "grouphead".
- A source file of `src/` has the name of its class in CamelCase (`CoffeeMachine.cpp`); data members end with `_`; tests, tools and
  scripts are snake_case. `coffee_screen.ino` keeps its name (the Arduino IDE wants the name of the folder).
- The constants are in `src/common/config/`: `Pins.h` (wiring), `Tuning.h` (limits, defaults, thresholds, calibrations, safeties,
  regulations), `UiConfig.h` (gestures, screen durations, animations). Include `Config.h`, which includes the three.
- File names are case-sensitive on the CI (Linux): write every `#include` and script path with the exact case, rename with
  `git mv` (twice for a change of case only).
- One change per commit. A risky refactor is tried on a branch and the branch deleted if it is not wanted. Stay on `master` unless
  told otherwise.

## Layers and owners (details: `docs/ARCHITECTURE.md`)

- The folders of `src/` are the layers; who may include whom is the table of `tools/check_layers.sh` (run by `tools/check.sh` and
  the CI). To add a dependency, change the table and say why on its line; do not add an exception.
- `control/MachineControl` owns everything that measures, decides or drives, the settings in force and the snapshot. It includes
  nothing of `ui/`, `display/`, `console/`, `app/` and never calls the interface.
- `ui/UserInterface` reads ONLY the snapshot and its draft, and asks through `model/MachineRequests.h`. It never reads the snapshot
  to know what a request it has just sent did. `display/` never changes the settings.
- `console/ConsoleCommands` reads the snapshot and the settings in force, and asks through `model/ConsoleRequests.h`; a change of
  the settings goes through `ConsoleHost`.
- What the control tells the bridge, the app or the scale by itself goes through `model/MachineEvents.h` (its lines: `console/ConsoleEvents`), never
  printed from `core/`. The lines for a person (calibration, `HELD FLOW`, `CAL OPV stored`) are the exception.
- `app/CoffeeMachine` is the ORDER of a pass and nothing else: a new decision goes to `MachineControl`, a new step is called from
  `CoffeeMachine::update()` at its place.
- A value the screen needs is ONE field of the snapshot; an event to be seen once is a COUNT in the snapshot.
- Keep the order of a pass, of the readings of `millis()` and of the block operations of the data flash (`test_machine` checks
  them), and the order of the steps of `ExtractionController::update()`.
- The flow sensors are read by ONE call per pass, in every mode (`MachineControl::updatePressure()`): no module calls
  `FlowSensor::update()`, and no new mode skips it (the sensor corrects In with the time since its last update).
- The state of the drawing (the screen, the brightness of the texts, the cache of the arc) is private to its file of `display/`:
  no `extern` variable there; the screen is reached by `screen()` (`Screen.h`), from the files of `display/` only.
- The model of the boiler never stops while the probe is valid: do not skip `heater_.update()` in a new state, pass `heatAllowed`
  false (`probeSilent` true when its temperature is too old: the model goes on without it). A state where water goes through the boiler must give its flow, and say whether it is a cooldown.
- The R4 mechanisms (`oddPass_`, `PerfScope` / `TaskScope`, `platformTrace`, the journal sent in pieces) stay until the ESP32 port.
  Do not simulate tasks, queues or mutexes on the R4. Adafruit GFX is kept on the ESP32: the core of `ScreenController` stays as
  it is, nothing more leaves it. `ProfileScreen`, `ProgressRing` and `PressureGraph` are classes of their own, which it owns: it decides
  WHEN they are drawn (the fade of the backlight, `canDraw()`, who holds the top: `showTop()`).

## The data flash

- `src/core/storage/Flash.{h,cpp}` is the only file that includes `<EEPROM.h>`, for reads too. Do not add `EEPROM.update/put` calls:
  build the bytes and give them to `flashWrite()` (one block operation per block touched).
- A block operation makes the loop wait about 50 ms: ONE per pass at most, NONE while the pump may have to stop
  (`MachineControl::flashQuiet()`), NONE while the screen animates or is about to change. A write that can wait is an entry of
  `StorageScheduler::run()`.
- The writes of a start (settings, pending journal line, rest of the curve) are done BEFORE the pump starts (decided by the user). On the ESP32 not the curve: it waits in RAM and is written after
  the coffee (`CurvePool.h`).
- The map is `src/core/storage/FlashMap.h`: the journal in the block 0, what the machine LEARNED in the block 1, the SETTINGS in the
  block 7. What an extraction writes never goes in the block of the settings (a power cut during a write loses the block):
  `test_flash_map` checks it. The ONE exception is the curve, whose ring enters the blocks 1 and 7 (`CURVES_IN_SETTINGS_BLOCK`):
  accepted by the user on the R4, NOT on the ESP32. `test_machine_r4` (`flashOfManyExtractions`) follows every write of whole
  extractions and allows that one only: a new writer in the block of the settings fails there. A new value takes a free place of
  its zone.
- On the ESP32 (`FlashXiao.cpp`) the addresses of the settings, of the learned values and of the starts are the same, cut into zones stored apart: a change of the map goes in `FlashZonesXiao.h` too.
- On the ESP32 every operation on a FILE (LittleFS, `flashMedium()`'s files) is under the `FileLock` (`xiao_s3/FileLock.h`): the main loop tries (`FileTry`) and does
  something else when it is taken, the web server waits (`FileTurn`), one operation at a time, and looks at the `FlashGate` AFTER it has its turn.
- The journal has two implementations behind the same functions, chosen in `storage/Journal.h` and `control/CurveRecorder.h` only (`JOURNAL_IN_FILES`): the ring of the R4, a file per curve on the
  ESP32. Nothing above them knows which. A new value of the curve of the ESP32, a period or a unit: the table `CURVE_KINDS` of `CurveFile.h`, and its reader in the journal page.
- No EEPROM versioning or migration in the firmware. When the layout of a zone changes, change its marker (`SETTINGS_MAGIC`,
  `LEARNED_SIGNATURE`: the zone takes its defaults once) and carry the values of the machine over: `python tools/mapping/flash_backup.py save
  <folder>` BEFORE flashing, `restore <folder>` after (ESP32: with `--esp32`). When the layout of the journal or of the curves changes, the data is MIGRATED (the
  user's rule, 2026-12-23): read the data flash, save it, convert it on the PC, write it back, flash the firmware, in that order and
  without the new firmware running on the old layout. The tools: `tools/mapping/flash_image.py` (save, write, with the sketch of the env
  `flash_image` on the R4) and a converter for that change, like `tools/mapping/journal_migrate.py`, with a host test that reads its
  result with the code of the firmware (`test_journal_migration`). `pio run -e journal_clear -t upload` stays the fallback (it erases the
  journal and the curves, the rest is kept).
- Profile slots: the flash holds the `"slot"` of the JSON, never the index of the menu. NEVER change the slot of an existing profile; a new one
  takes a free one (8 at most: `PROFILE_SLOTS` is 9; free today: 4, 7, 8) and is added to `test_profile_slots`; a `"utility"` profile (not a coffee) has none. The number of
  a removed profile may be reused, but NEVER in the same firmware update as the removal: the version without the old profile must have started once, it is what blanks the values
  left in that slot (`SettingsStore`), so that the new profile starts from its own defaults. The pump "constant-flow" has no profile and is kept on purpose. The counts and the places in the menu move in
  `test_profile_run` and `test_machine`, in `test_profile_menu` if it needs no transducer, in `test_flash_map` if it holds
  the pressure of the menu; `flash_map.sh` draws its name in `docs/flash_map.html`.
- The journal keeps all its fields "even if there are fewer entries" (the user): do not trade fields for entries without asking.

## The console

- Console text goes through `platform/ConsoleOut` (`consoleStart()`, `consolePrint()`): do NOT use `Serial.print` for the console.
- The wait for a slow reader is a budget of the PASS (`CONSOLE_PASS_IDLE_MS` / `CONSOLE_PASS_BUSY_MS`): do not add a wait of its own
  to an answer; the console does not feed the watchdog. What is printed by itself while the pump runs does not wait at all
  (`consoleWriteLineNow()`: a whole line or nothing), and never while the journal is sent.
- The line `g` makes the gestures of the user (`g start`, `g stop`, `g turn 3`...), without a password (decided by the user). It goes through the `UserEvent`s of the
  hand: a rule of a gesture is never written a second time for the console. `g start` never stops and `g stop` never starts anything: neither may
  become a toggle. Its answer says what the machine is after it. Only an exact, whole line acts: nothing may start the pump on noise.
- The format of the lines (`j`, `s`, `v`, `TARE`, `NEWSHOT`, the samples `S ...`, the trace of the boiler `T ...` (also read by `tools/mpc/fetch_trace.py`), `VERSION <v>` and `COFFEE_VERSION=<v>` in the image) is read by the
  bridge, the journal page (`../web/journal_viewer.html`) and the app: change every side in the same commit. A change of the `j` or
  `s` answers or of the page needs the app rebuilt (`./gradlew assembleDebug` in `../app`, `JAVA_HOME` = the `jbr` of Android
  Studio); a debug APK built elsewhere needs the app uninstalled first.
- A new command, or a new form of one, is added to the list "Commands" of the bridge page `/status` too (`CONSOLE_COMMANDS` in `../bridge/src/bridge/ConsolePage.h`, shared with the page of the ESP32).

## Tests (host, no Arduino)

- `./test/run.sh` runs all the tests (bash and g++; Git Bash on Windows); `./test/run.sh test_machine test_heater` only those named.
  Prefer `sh tools/check.sh` at the root: tests, layers, builds, cppcheck, one line per step.
- `run.sh` takes the programs of its last run that nothing changed (`test/reuse.awk`); after a change of either file, `./test/reuse_test.sh` (1 min here, also in the CI): a program
  taken wrongly is a false "ALL OK". One run at a time per worktree: a second one is refused.
- A new test includes `test/stubs/TestSupport.h`; `run.sh` links the shared stubs (`ArduinoStubs.cpp`). Do not copy their
  definitions into a test.
- No test redefines `private` / `protected` (`run.sh` refuses it). A helper reaches the firmware from outside (the stubs,
  `snapshot()`), else by a public `const` accessor the firmware could use itself, else by the ONE `<Class>TestAccess` of the class
  (`test/README.md`). The bodies of the tests call helpers only.
- Do not rewrite a test to make it pass: if it fails, the behaviour changed.
- The logic tests are built without animation, and those that follow the volume number by number with a loss of 30 ml (see
  `run.sh`). `test_display` and `test_compact` are property tests: incremental drawing must equal a fresh draw.
- Run no hardware test (flash, heating, extraction) unless the user is present or asks for it.

## What to run after which change

| After a change of | Run |
|---|---|
| anything | `sh tools/check.sh` from the root: every line `ok` (`skip` = not checked on this PC); note the RAM and the flash |
| `src/user/display/`, a font, an icon | `./tools/display/render_screens.sh`: the PNGs of `docs/images` must stay identical unless the look was meant to change. It needs Pillow: on this PC `PYTHON=/c/Espressif/tools/python/python sh tools/display/render_screens.sh` (`python3` is a Store stub; no `-I`, which hides the user site) |
| `tools/display/icons_raw.h` | `./tools/display/compress_icons.sh` (writes `src/user/display/IconsData.h` and checks it), then `render_screens.sh` |
| a font | `python tools/display/generate_fonts.py Poppins-Bold.ttf` (the URL of the TTF is in the script), then `render_screens.sh` |
| what is kept in the data flash (an address, a value, a default) | `./tools/mapping/flash_map.sh` (writes `docs/flash_map.html`; `run.sh` checks that it is up to date). A NEW value is added to `buildMap()` and `testReadBack()` of `test/test_flash_map.cpp` first |
| `docs/profiles/*.json` | `tools/profile_to_header.py` (writes `src/common/model/Profiles.h`; `run.sh` checks that it is up to date) |
| what `tools/profile_to_header.py` accepts, a limit of the profiles | the profile editor has the same rules (`checkProfile()` in `../web/journal_viewer.html`): change both, then `node web/test_profile_editor.js` at the root |
| a new identification of the boiler | `tools/mpc/plants.py`, then `tools/mpc/export_firmware.py` (writes `src/core/boiler/BoilerModel.h`), then the host tests |
| the welcome picture | `tools/display/welcome_from_svg.py`, then `compress_icons.sh` and `render_screens.sh` |
| the journal page, the `j` or `s` answers | the bridge and the app are concerned too (root `CLAUDE.md`) |

## Behaviour decided by the user: ask before changing

The current behaviour, in short; `docs/DOCUMENTATION.md` describes it in full and `docs/DECISIONS.md` says when and why.

Gestures
- Start / stop button: nothing running = keep what was being set, select the volume, START AT ONCE (the pump in the very pass of
  the push: never put a wait between the button and the pump); something running = end it, but the program of a `"utility"` ("Clean"), which it PAUSES and the next push resumes (`pauseProgramme()`: pump off, valve
  closed; decided by the user 2026-12-28); no-water error = clear it; standby =
  wake only. Held longer: nothing more. While the water after the stop is counted, a push starts nothing.
- Select button: the flush starts at the push; long push or double push = warm up of the cup; a push stops either.
  With a `"utility"` profile ("Clean") it starts nothing, no flush nor warm up, however it is pushed (`MachineControl::startFlush()`, `startWarm()`), and the long push of the encoder does nothing (no settings).
  In its pause this button ends it, with no water after it, and so does another profile: a turn to the right opens the profile screen, whose choice is validated when it closes (`checkProfileChoice()`), a turn to the left does nothing.
- Encoder: a turn to the RIGHT at rest (also over the result) opens the profile screen, the first turn without changing the profile
  (both directions choose there); a short push there validates, a long one does nothing. A turn to the LEFT at rest (also over the
  result) recalls the last coffee that went to its end as its result looked, further left the ones before it, right back towards the
  most recent, then the rest screen (not the profiles in the same gesture). Only the end reasons `TARGET` and `TIMER` are kept, by the rule of
  the filter of the journal page (`wentToItsEnd()` on both sides: change both); the others are skipped, but keep their own result at their end. Its number in the journal and the profile it ran are over its graph. A recall lasts 30 s after the last action; a short push closes it and does not
  tare; any other gesture closes it and does what it does at rest. A long push elsewhere enters / leaves the settings mode (only when nothing runs). A short push at rest
  tares the scale. During an extraction only the temperature can be changed, and the pressure while a phase that is `adjustable` in its JSON holds it
  ("Flat" only): 0.5 bar per notch, for that extraction, never saved; the setpoint is shown 2 s in place of the measure, same colour. A long or a double push does nothing.
- Settings mode: navigation (a turn moves to the next / previous parameter, shown large; the ring has one part per
  parameter, the one reached lit; the row that is left goes back to its small size at once, and only then the row reached fades in) and edit (a push of the select button: the ring is a gauge of the value, a turn
  changes it, a push validates). NOTHING blinks in the mode, neither the row nor the ring, which alone tells the two states apart (decided by the user 2026-12-23). The ring comes and changes AT ONCE; when the mode is left, what is lit fades out and the rest goes at once
  (all of it at once when something starts). In the navigation the part that is left fades out, its first step drawn BEFORE the new part is lit (never two parts at full brightness, not even in the middle of a drawing), and the gauge moves: from 0 when an edit starts, then a glide to each new value. Left by a push of the encoder (long or
  short), a double push of the select button, 5 s without action, the start button, the steam switch. Every exit validates. The select button
  held 3 s in the NAVIGATION (`SETTINGS_RESET_HOLD_MS`) puts all the settings of the chosen profile, and only those, back to their defaults; the ring fills meanwhile, and once it
  shows, letting go does nothing (no edit). In the edit a push validates however long it is. No
  flush and no warm up in the mode. A setting the profile does not use is shown nowhere.
- A missed push is better than a false one: no encoder detection that can invent a push. A press of the encoder that starts while the
  knob is turning (300 ms after a detent, 100 ms after a move of Gb) gives no arc and no long push until its release.
- Steam switch: only a move counts; closed during an extraction, the mode starts once it is over.

Extraction
- The pump stops BEFORE the target and the stop delay is learned after every extraction that ends in the main phase, on its target or by the button: do not remove
  the learning. One that ends on the duration of its last phase (`TIMER`) has its last drops counted the same way, and teaches nothing. No exception for a flow limit: one delay per
  profile, that follows the settings in use (decided by the user 2026-12-23).
- The last phase of "Adaptive" (`"flow": -1`) holds the flow through the puck (In - Out) at the end of the hold at 9 bar, 1.0 ml/s at least and
  without an upper limit; if the 9 bar were not held (more than 0.5 bar under), 2.2 ml/s of the pump. 80 s at most.
- No water in an AUTO / profile extraction PAUSES it (valve as it was; the start button resumes); MANUAL and the warm up stop in
  error. A pump held at 0 by its own regulation is not "no water".
- An "Auto" pre-infusion that reaches its timeout goes on to the main phase; such an extraction and a paused one offer no CAL and
  do not correct the loss. The same for one stopped by hand before the main phase (in the pre-infusion or its wait).
- The target reached during the pre-infusion or its wait ends the extraction there (`TARGET`, by the rule of the main phase); it learns no
  stop delay, offers no CAL and does not correct the loss.
- The cup of the flow sensors stays at 0 until the pressure has held 1 bar, only WHILE the extraction runs: once it has ended, its result
  (screen and journal) is In - Out - loss. If 1 bar was never held, that result is an estimate: no CAL, nothing learned, not even the
  stop delay (`FlowVolume::estimated()`).
- The flush and the warm up are not part of an extraction. The volume field shows the water of a flush while it runs (`MachineSnapshot::flushTenths`), but over a result; the target is back at its end, without a hold. "Manual" and "Time" are profiles, not journalled: their curve is recorded in RAM only, for the graph on the screen.
- The result stays 30 s, no blinking, then the target and 0 s come back. MANUAL: the volume at rest is 0.
- During an extraction with the transducer the graph of its pressure is drawn in live, its width by steps (30, 45, 60, 90 s), under one row (the pressure, then the
  temperature small and dim) that replaces the name of the profile; the arc is there too. With the pump on, never a whole graph in a pass: `PressureGraph::drawPart()`.
  "Manual" and "Time" too. During a flush and a warm up the temperature row stays exactly as at rest, and no pressure is shown.
- With the result, the graph of the pressure of that extraction replaces the temperature row: without a fade, with the room of its tail,
  which grows with each sample until the last drops are counted (what is drawn does not move; a cream dot at its tip meanwhile, `GRAPH_DOT_SIZE`, none on a finished curve), over a grey area: the SETPOINT of its pressure (none where no phase regulates it). The whole ring erased and the
  graph of a result drawn are two different passes, never with the pump on. The progress arc stays around it while the last drops are counted. The row
  stays without a pressure to trust, on a probe fault ("ERR"). Entering the settings mode ends the
  whole result, graph and numbers, as the end of its 30 s (the count of the drops, the journal and CAL go on).
- CAL is set in the settings mode only, right after the volume; validating a weight goes back to the volume. A CAL withdrawn is
  never validated later.
- With the scale: the extraction stops on the weight; the tare asked at the start runs in parallel with the pump; what falls
  before the tared weight arrives is not counted (accepted).

Screen
- With a `"utility"` profile the main screen has a layout of its own (`UTILITY_*` in `Layout.h`, decided by the user 2026-12-28): NO temperature nor heater dot, its steps over its time, both in
  large digits, the tag between them. "3/5", both numbers from the phases of the profile, with the tag PUMP, or WAIT in the pause after the step; "0/5" at rest and as soon as the programme
  ends. Never a volume nor what the scale says. A past coffee over it has the layout of a coffee: the two layouts replace
  each other in the dark, never row by row. The steaming screen and its cooldown are those of every profile, with the temperature.
  A probe fault is not said there, on purpose (decided by the user 2026-12-28); "ERR" comes with anything else that is shown.
- A coffee that the duration of its last phase ended has the tag TIME over its seconds, from the stop to the end of its result and when it is recalled (`endedOnTime` of the snapshot and of `PastCoffee`); not "Manual", "Time" nor a utility.
- The numbers never change colour; the tags (PRE, WAIT, FLUSH, TIME, CAL...) use the icon orange. A tag keeps its place and is not redrawn
  when only the number changes. One exception (asked by the user 2026-12-24): while the water of the pre-infusion runs, the right edge of PRE
  is the one of the "l" of "ml"; it moves with the "ml", and is still not redrawn when only the digits change. The units move as little as possible while a value is set. A number of the settings mode changes size around its middle.
- The seconds roll, the volume does NOT. A change of parameter or mode fades out then in, uniform, no zoom, old and new never drawn
  together; while the parameters are scrolled in the settings mode there is NO fade out: the row left goes back to its small size at once, THEN the row reached fades in, never before (the part of the ring that is left keeps its fade out). Every timing of `UiConfig.h` was validated by the user on the real screen: ask before changing one.
- The progress arc is one circle for the whole coffee (decided by the user 2026-12-27): the water from the start, then with the scale the weight from the
  first drops. It stands still during the wait of the pre-infusion and never goes back nor jumps, whatever the estimate of the loss becomes. Stopped on the target it
  closes, by the time, while the last drops are counted; stopped by the button it stays where it is until then; it goes at once when that count is cut short or
  the result leaves the screen. The one of a flush, a warm up and "Time" is erased as soon as they end. A `"utility"` has a circle per phase, closed `ARC_CLOSED_MS` before its end, that unwinds a few segments a pass (`showStep()`). It goes with the cream dot at its tip (`ARC_DOT_SIZE`; the same on the hold of the encoder and at the tip of the gauge of an edit, none on the parts of the navigation). The ring must stay clear of everything (`eraseZone()` stops at its inner circle): everything stays 8 px from it, so within
  104 px of the middle (`CONTENT_RADIUS`), without exception (decided by the user 2026-12-23); the graph of the result is cut there.
- With a result, once the count of the drops is over and the arc erased, and with a past coffee, the lower half of the ring is the scale slow / normal / fast with one word (chosen by the owner 2026-12-29): one part per pass, never
  coming with the pump on, never in the pass of a whole graph; it goes with what it judges. Its rule is on TWO sides, `control/VerdictRule.h` and `verdict()` of `web/journal_viewer.html`: change both (`test_verdict` compares them).
- A window of the screen (`setAddrWindow()`) is always filled to its last pixel: after an unfinished one the board seems to lose the next (`unfinishedWindows()` in the tests).
- The drop holds the level of the tank (the water that fills it, or a number: `waterlook`), nothing without the sensor. At 0 % it blinks as for the
  no-water error and nothing that needs water starts (`MachineControl::tankEmpty()`: extraction, flush, warm up, steaming mode,
  cooldown). The level never stops what runs, and refuses nothing without a valid reading.
- The profile in use is shown by its NAME at the top of the main screen, never by a number in the drop. Nothing draws nor erases on the
  rows of the name (27 to 39): `UNDER_NAME_Y`. Two exceptions: over the graph of a past coffee, its number and ITS profile replace the
  name (`drawPastCoffeeLines()`), and over the graph in live the row of its values does (`drawLiveTop()`); the name comes back when they go
  (`ScreenController::showTop()`).
- Every text is drawn by `putText()` (no `tft.print()` / `setFont` / `setCursor`); digits are opaque fixed-width cells.
- Limits that keep the layout valid: volume <= 99, pre-infusion <= 50, wait <= 30 s, flush <= 10 s.

Steaming, cooldown, standby
- The steaming temperature is set by hand; the temperature offset applies as in the other modes; full power more than 1 °C under
  the setpoint. Leaving the mode cools the boiler (pulses, then a rinse with the valve closed), heater off; the start button stops
  it. The cooldown values are first guesses that WORK (validated by the user): do not retune them unasked.
- Standby after 30 min without action: heater off, welcome picture, the first action only wakes. Nothing is saved across a reboot.
- A probe fault is ONE faulty reading, latched until the reboot: "ERR", heater off. The coffee in progress goes to its end (a pause included), no other starts; a `"utility"`, a flush and a warm up do
  (decided by the user 2026-12-28, `SafetyRules::probeFaultRefused()`).

## Safety and limits

- The limits in force: the coffee temperature is set between `BREWING_TEMPERATURE_MIN` and `_MAX` (85 to 100 °C), the steaming one by hand
  up to `TEMPERATURE_MAX` 150, `DURATION_MAX` 120 s, the no-flow safety,
  the overpressure lock (`PRESSURE_MAX_BAR`, only a reboot clears it), `HEATER_OVERHEAT_C`, no heat with a probe not read for 1 s (`PROBE_SILENT_MS`: not a fault, it comes back with the reading), the silent dimmer, the watchdog.
- Where each safety is in the code: the list in the header of `src/core/control/SafetyRules.h`; keep it complete.
- The user does NOT want other safety limits: no cap of the steaming setpoint, no over-temperature cut-off. Do not add them.
- The pump never depends on the temperature (no "no pump under 70 degrees"). Only a probe fault refuses a new coffee.
- A relay that does not switch is a POWER SUPPLY matter (solved with a dedicated 5 V), not a firmware one: do not look for a
  firmware cause.
- No software safety replaces an independent thermal fuse.

## What not to do

- Licence: never copy GaggiMate (CC BY-NC-SA), Gaggiuino (CC BY-NC) or GPL code (root `CLAUDE.md`); they are read for ideas only.
- Generated files, never edited by hand: `src/user/display/Fonts.h`, `src/user/display/IconsData.h`, `src/core/boiler/BoilerModel.h`,
  `src/common/model/Profiles.h`, `src/version_generated.h`, `docs/flash_map.html`.
- The PID of the boiler was removed for good: no setting to go back.
- Do not add a pump "steam assist", a refill after the steam, a start that waits for the tare, the direct CAL over the result, or
  an automatic opening of the valve at rest: all tried and dropped (`docs/DECISIONS.md`).
- Never merge `master` into `r3` (it keeps the layout before the monorepo).

## The machine (what the code cannot tell)

- The PT100 is screwed on the OUTSIDE of the boiler body: the boiler answers with a delay of 10 s or more. The probe reads about
  5 °C above the water at the grouphead (`TEMPERATURE_OFFSET`); the user measures the grouphead water to adjust it.
- In = the flow of the pump; Out = the water returning through the OPV (just before it, a Digmesa that gives NO pulse when the
  flow is reversed, rated 100 °C). Cup = In - Out - loss. The water that goes back through the OPV is not heated: the heater model
  gets In - Out.
- Above about 120-130 °C the water turns to steam: another system.
- The dimmer powered without the mains answers 0 Hz until a reset: no relay before its L; the pump SSR is between its OUT and the
  pump. One bus transaction per pass.
- The transducer (0.5-4.5 V = 0-12 bar, between the pump and the boiler) is ratiometric on the 5 V of the Nano.
