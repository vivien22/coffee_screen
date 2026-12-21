# machine/ (the coffee machine, Nano R4): working rules

The common rules of the repository (git, "pousse", commits, languages, the version, `tools/check.sh`) are in the `CLAUDE.md` at the
root; these are the rules of the machine. Since 2026-12-09 the repository holds the machine in `machine/` and the ESP32 bridge in
`bridge/` (it was the repository esp32_bridge, archived). Paths below are relative to `machine/` unless they start with `bridge/` or
the root.

Espresso-machine controller (Ascaso Steel Uno Pro) on an Arduino Nano R4 (RA4M1): GC9A01 round display,
CJMCU-111 encoder, MAX31865 + PT100, heater driven by a model of the boiler, pump and 3-way valve relays, two flow sensors.
`docs/DOCUMENTATION.md` describes the behaviour in full (the README is the presentation of the project). The user writes in French: reply in French.

## Build (PlatformIO, env `nano_r4`)
- Since 2026-11-24 `master` is for the Arduino Nano R4 ONLY (RA4M1, 256 KB of flash, 32 KB of RAM). The Nano R3 version is the branch
  `r3` (master of 2026-11-24, commit 1e4b2ab), no longer developed: do not port anything back to it unless asked.
- The PlatformIO project is this folder (`machine/`): `platformio.ini` is here with `src_dir = .`, run `pio` from here. `pio run`
  builds the machine (env `nano_r4`, platform renesas-ra), `pio run -t upload` flashes it. If the upload cannot find the board, a double
  push on RESET puts it in its bootloader. The USB serial loses what is printed before a monitor has opened the port.
- There is no flash budget any more (the AVR build flags, `link_flags.py` and the 30720 B limit went with the R3). Last measured (2026-11-25, with the progress arc and the fast SPI output): 102 KB of 256 KB (39.9 %),
  5.1 KB of RAM (was 6.8 KB on 2026-11-24). `./tools/check_flash.sh` builds, shows the size and fails over 24000 B of RAM (a stack overflow
  corrupts the memory without any message); the CI runs it on every push.
- What is board specific lives in `src/platform/`: `Platform.h` / `PlatformRenesas.cpp` (the external interrupts of the flow pulses, the
  watchdog `WATCHDOG_MS`). `src/platform/nano_r4/wiring_private.h` is an empty stand-in that Adafruit_GC9A01A needs. Keep the board
  specific code in that folder.
- The shared pins: pump SSR D4 (after the dimmer, which is in I2C on D1 SDA / D0 SCL), valve A3, flow In A1, flow Out A2 (A1 = channel 6, A2 = channel 7; D2 / D3 = channels 0 / 1; no interrupt on A4
  nor A5; start button A0; steam switch A6; A7 the pressure transducer, `PIN_PRESSURE`, read only with `PRESSURE_SENSOR`, see below). A GPIO gives 8 mA at most.
- A4 is reserved (`PIN_WATER_LEVEL`, nothing coded) for a possible water level sensor of the tank: HC-SR04P in one wire mode
  (chosen by the user 2026-12-08 over its I2C mode). No interrupt on A4: a short timed wait.
- A DOUBLE push of the select button leaves the settings mode, like a push of the encoder (asked by the user 2026-12-08): the first push
  starts / validates an edit at its release as usual, a second one within `DOUBLE_PUSH_MS` calls `leaveSettingsMode()`.
- Settings mode, later the same day (asked by the user 2026-12-08, after the encoder filter proved good): the whole progress ring stays lit
  while in the mode (`ScreenController::stepArc()`, the visual confirmation of the entry that was missing), and a SHORT push of the encoder
  leaves the mode (long push too). The encoder driver gets a double push window of 0 (no wait). Outside the mode a short push does nothing.
- Settings mode gestures (asked by the user 2026-12-08, REPLACES the old settings-mode gestures: "the select button = next parameter (at its
  release)" of the notes below and the entry that blinked the row): the long push of the encoder (800 ms) enters / leaves the mode as before,
  in NAVIGATION on the volume: the parameter shown large, NOT blinking, a turn moves to the next / previous parameter (wraps: one notch back
  from the volume = the temperature; list and availability as `ParameterEditor::next()`, `ParameterEditor::moved()`; a quick turn selects at
  once but only the parameter finally reached is drawn, `ParameterPanel::moveSelection()`, `ScreenController::selectionMoved()` / `settleNavigation()`, `NAVIGATION_SETTLE_MS`).
  A push of the select button (at its release) in navigation = EDIT of that parameter (row blinks, `setSettingsBlink`, a turn changes the
  value); a push in the edit validates (`UserInterface::validateParameter()`: same save / apply / CAL semantics as the old next-parameter
  validation) and goes back to navigation on the same parameter (CAL: back on the volume). `UserInterface::toggleEdit()`, `navigateSettings()`,
  `UserInput::editing()`; `ScreenController::setSettingsMode()` (Time shows its duration large in both) and `setSettingsBlink()` (edit
  only). Leaving: long push, 5 s without action (a hold counts as one), start button, steam switch, as before. No flush and no warm up in the
  mode. While the encoder is held the progress arc (the ring of the extraction) fills over `LONG_PUSH_MS`, shown after
  `ENCODER_HOLD_ARC_AFTER_MS` (150) of hold, only when nothing runs (`UserInterface::showHoldArc()`, `CJMCU111::holdProgressMs()`,
  `ScreenController::showHoldArc / clearHoldArc / dropHoldArc`). The machine no longer has `selectNextParameter()`: `test_machine` has a
  helper `nextParam()` with that old behaviour to reach a parameter. Tests: `settingsNavigation()` and `holdArc()` of `test_machine`, `test_fade`.
- Select button gestures (asked by the user 2026-12-05, REPLACES the gestures of the two notes below and every "double push = next
  parameter" elsewhere): the flush starts at the push itself; a long push OR a double push turns it into a warm up (tag WARM blinking in
  the duration field). Settings mode: entered and left by a long push of the ENCODER (no flush), the select button then = next parameter
  (at its release; REPLACED 2026-12-08, see above), no flush or warm up; also left after 5 s without action (`SETTINGS_MODE_TIMEOUT_MS`; 30 s before 2026-12-07), the start button or the
  steam switch.
- Filter of the short push of the encoder (asked by the user 2026-12-08; no change of behaviour: the short push still does nothing in the
  machine): `drivers/CJMCU111` rejects a push whose press starts less than `ENCODER_PUSH_AFTER_TURN_MS` (300) after the last counted
  detent, and cancels it when Gb moves (any edge) between the press and the release or within `ENCODER_PUSH_GB_QUIET_MS` (100) after the
  release (a push is reported 100 ms after its release). The long push is not concerned by the first rule. Counters printed and reset by
  the console letter `e` (`ENCODER pushes N | rejected after turn N | rejected gb N`, `CJMCU111::takeStatusLine()`). Tests `test_encoder`,
  `test_serial_console`, `test_machine`.
- Tare (asked by the user 2026-12-08): the machine prints the console line `TARE` (`MachineControl::askTare()`), the ESP32 bridge
  (`bridge/`) or the app tares the scale. A short push of the encoder at rest (`tareAsked()`: nothing running, no drops measured) asks
  one. At the start button with the scale there and not within `TARE_ZERO_G` of 0, `TARE` is printed and THE PUMP STARTS AT ONCE, in
  the very pass of the push (asked by the user 2026-12-21: the delay before the pump bothered them, "like haptic feedback"; nothing
  falls into the cup for a while, so the tare runs in parallel). `MachineControl::startPushed()` always starts; nothing in the control
  waits for the tare (no pending state, nothing in the snapshot; a second push simply stops the extraction). The line goes out before
  the writes of the start, with the console budget of a running pump. The zero of the weighed cup is the weight at the start and is
  taken AGAIN on the tared weight: `CupCounter::expectTare()` -> `ScaleVolume::expectTare()` / `tareArrived()` / `rezero()`, pure logic
  in `volume/`: within `TARE_WINDOW_MS` (2 s) of the start, a weight within `TARE_ARRIVED_G` (1 g) of 0 whose step from what the scale
  would read without a tare is at least `TARE_ZERO_G` and half the start weight; once per extraction, only if a tare was asked, not
  after the pump stopped. `rezero()` restarts everything that compares two weights (cup, lift / jump samples, the flow of the weight
  through `cleanSince_`, a disturbance in progress): never compare a weight from before the tare with one from after it. `begin()`
  also keeps the weights from before the start out of the flow of the weight (a cup put down just before the push). Everything reads
  the cup through `tareGrams()` (`scaleCupGrams()`: journal curve, arc, first drop), so the fall of the tare is nowhere. No tare in
  the window: the zero stays the start weight. A tare after the window: a weight that falls (disturbed, then lost). LIMIT (accepted):
  what falls into the cup before the tared weight arrives is not counted. Flush, warm up: no tare; "Manual" and "Time" start by the
  start button like the others. Tests `tare()`, `startOnTare()` (against a twin started at 0), `calibrationAtStart()` of
  `test_machine`, `test_scale_volume`; the weighed tests answer the TARE.
- A turn over the result opens the profile screen (asked by the user 2026-12-08, "Toujours le profil"; REPLACES the direct CAL of the
  note below and `CALIBRATION_TIMEOUT_MS`, both removed): CAL is set in the settings mode only, and a change of profile withdraws it
  (my choice). Ignored while the water of the stop is counted. Test `turnOverResult()` of `test_machine`.
- Direct CAL (REMOVED 2026-12-08, see above; asked by the user 2026-12-05): while the result of a successful AUTO extraction is shown, a turn selects CAL and sets it
  (no settings mode). CHANGED 2026-12-06 (asked by the user, REPLACES "only the select button / bouton façade validates it" and "dropped"):
  the select button no longer has a validation of its own. The weight is validated BY ITSELF `CALIBRATION_TIMEOUT_MS` (5 s) after the last
  turn, or by the next action, which validates first and then does its own work: start button (starts the extraction), select button
  (any push: validates, then the flush it starts), long push of the encoder (then the settings mode), steam switch. Nothing is dropped
  any more (a phone setting change still withdraws CAL: its estimate is void). Ready screen afterwards. CAL in the settings mode behaves as
  before (select button = next parameter, start button and leaving the mode validate it). `CoffeeMachine::closeDirectCalibration()`
  (`cancelCalibration()` is gone).
- Flush and cup warming (asked by the user 2026-12-05): NOT part of an extraction any more (no FLUSH_WAIT; where older notes below
  speak of the flush after the extraction or of FLUSH_WAIT, this replaces them). Short push of the select button = flush
  (`flush` setting 1..10 s, default 5), long push = warm up (`EXTRACTION_WARMING`, setting `warm` 30..100 ml, default 60, EEPROM
  byte 8, menu right after PRE, tag WARM; In - Out without loss, not journalled, no 30 s result: ready at once). A push stops either; double push = next parameter.
- Pre-infusion Off / Auto (asked by the user 2026-12-05): the setting `preinfusion` 0 = "Off", 1..50 = ml,
  `PREINFUSION_AUTO` (51) = "Auto"; the encoder goes Off, Auto, 1 ml... (notches in `ParameterEditor::adjust`). The words are drawn with `FontWord` (6 letters, size of the small digits, appended to `Fonts.h`
  from the Poppins-Bold.ttf of Google Fonts main, whose digits are identical to ours) by `drawPreinfusionSetting()`. Auto =
  `PROFILE_TARGET_RESISTANCE` in the pre-infusion phase (not a GaggiMate target), ended by `control/PuckResistance.h` (In - Out drops
  under 80 % of its peak for 0.3 s; 60 % / 0.5 s until 2026-12-09, changed because the end was often not detected; still guesses); at `pretimeout` without it the extraction is NOT lost any more (asked by the user 2026-12-06,
  REPLACES "the WHOLE extraction stops (END_TIMER)"): it goes straight on to the RUNNING phase, the wait skipped, up to the target volume
  (estimate or weight); `ExtractionController::update()`. Such an extraction (and one paused for lack of water) is `degraded()`: NOT
  `calibratable()`, so no CAL offered and no loss correction by the scale (asked by the user 2026-12-06). ONE timeout for the pre-infusion in volume and Auto (asked by the user): `pretimeout` (phone setting, 5..120 s, default = the
  profile's 30 s, replaces the phase duration; in volume the timeout goes on to the next phase; byte 5 of the phone
  area, now 7 bytes; the old 6 byte area is still read). Valid only if the OPV pressure is reached; later the pressure transducer
  will judge it. The screen counts the ml sent UP during Auto. Test `test_puck_resistance`.
- Select button on A5 to GND (asked by the user 2026-12-04): it replaces the push of the encoder, which is not used any more (double
  push = next parameter, long push = only wakes the machine; `UserInput::pollSelectButton()`). Where older notes below say "push of
  the encoder", read: the select button.
- Kept from the R3 time because they work (they can be simplified, nothing requires it): every text is drawn by `putText()` (do not
  call `tft.print()` / `setFont` / `setCursor`), the icons are stored compressed, `F()` and `pgm_read_*` (no-ops on the R4, the tests
  rely on them), the journal of 50 entries of 16 bytes (since 2026-11-24, to make room for the flow curves).

- First drop without the scale (asked by the user 2026-12-19: "code first drop ... ne code pas en dur en fonction du profil"):
  `volume/FirstDrop.h` (pure logic, `test_first_drop`), 1 bar + a learned delay; the water of that interval against its learned typical
  value corrects the count from 1 bar (`FlowVolume::pressureOffsetMl()`). Which profiles: `ShotProfile::countsFirstDrop()` (a volume
  target, the pump running in every phase), never a list of profiles. Learned by the scale (delay and typical water) and CAL (typical
  water) in `ShotLearning::learnFirstDrop()`; blank = nothing changes. Stored in the free pairs of bytes `FIRST_DROP_ADDRESSES`.
  Study and report: `tools/first_drop/`. Not tried on the machine when written.
- Temperature and heater curves (asked by the user 2026-12-14, to judge the regulation before any change of it): flag
  `CURVE_FLAG_HEAT`, two bytes a sample after the setpoint (`curveTemperatureByte()`, `HeaterController::dutyPercent()`), printed as
  `| temp ... | heat ...`. Older curves stay readable: no `journal_clear`.

## Steaming mode (two position switch on A6)
- Asked by the user 2026-11-19. Since 2026-12-04 (asked by the user) it is selected by a two position switch between A6 and GND
  (`drivers/SteamSwitch`, internal pull-up, closed = steam) and NOT by the long push of the encoder any more (which does nothing).
  Only a move counts (not the position at power-up or after the timeout). Closed during an extraction: `steamAsked_`, the mode starts
  in `MachineModes::enterSteamingWhenFree()` once it is over and settled. A6 chosen to keep A4 / A5 (`Wire`) free; its internal pull-up works: no
  external part (validated on the machine 2026-12-04). The switch was a 230 V one: it must be fully disconnected from the mains. SteamingTemp (`Settings::steamingTemperature`, EEPROM after the stop delay, blank = 135) and BrewingTemp (`temperature`).
  `MachineModes::steaming()`: `updateExtraction()` / `ScreenFeed::showExtraction()` are not called (no volume read), the start button does nothing, the pushes of the
  encoder are ignored, `saveSettings()` applies the steaming setpoint; the screen (`ScreenController::enterSteaming/leaveSteaming`,
  `Display::drawSteamTemperature` / `drawSteamIcon`: thermometer, ICON_STEAM volutes, text STEAM) shows the temperature alone in large digits, the setpoint for `STEAM_SETPOINT_SHOW_MS` after a turn.
  `TEMPERATURE_OFFSET` applies as in the other modes (the user tried without it, then asked to keep it, 2026-11-19). Not saved across a reboot.

## The journal of the last extractions (2026-11-22, asked by the user to understand a cup of 12 ml)
- Layout since 2026-12-08 (asked by the user: "as clean as possible, even if everything is rewritten"; REPLACES the 16 byte / bit field
  layout of the notes below): 19 bytes, one byte per value, 25..974 (first flash block), curves 975..7999. The one-time migration tool was
  removed once the machine was migrated.
- "Bloom" profile (slot 5, `bloom.json`) and wait of the menu up to 30 s (same day). The progress arc takes the wait of the running profile.
- Later the same day (asked by the user): EVERY profile keeps its own temperature, volume, pre-infusion, wait, limit, pump level,
  pre-infusion timeout and loss (`ProfileValues`, EEPROM 8000..8095 by slot; the fields of `Settings` are those of the chosen profile,
  `Settings::switchProfile()`); the phone sets any profile (`s @<slot> ...`). A setting a profile does not use is shown NOWHERE (screen and
  phone); "Const Flow" has no flow limit.
- `src/storage/Journal.{h,cpp}`: a ring of 50 entries of 16 bytes in the EEPROM from address 24 (25..824; 66 entries became 62 when `cal` was added and 50 on 2026-11-24 for the flow curves, as the user allowed; the
  settings are at 0..19): `JournalEntry` = reason + phase (4 bits each), target, pre-infusion, wait, duration, In and Out in tenths of ml
  (16 bits), loss in whole ml (quarters of ml before 2026-11-28: wrapped above 63.75; the journal of that day is in docs/calibration/journal_2026-11-28.txt), cup, stop delay in hundredths of s, temperature at the start and at the end, sequence number, `cal` (the cup weight entered in CAL: written afterwards by
  `MachineControl::cupWeightEntered()` through `Journal::setLastCal()`, only when the weight was changed, else 0). The
  user asked for 100 compact entries, then for all these fields back "even if there are fewer entries": do not trade them again
  without asking. If the entry layout changes, run `pio run -e journal_clear -t upload` once (tools/journal_clear.cpp erases EEPROM 24..8191, settings kept) before flashing the machine, or the old entries are misread. AUTO extractions only (`journalPending_` is not set in MANUAL), whichever phase they ended in.
  `ExtractionController::endedBy()` keeps the FIRST reason (target, user, no water, max time) with the phase;
  `MachineControl::captureJournal()` makes the entry when `endReason()` is set and `settlePending()` is over (the water after the stop is
  counted), once, and `StorageScheduler::run()` (`storage/StorageScheduler.h`) writes it when the extraction (its flush) is over (`add()` = ONE block operation: entry + next slot); the start temperature is taken in `startExtraction()`.
- Read it WITHOUT flashing: the machine answers the letter `j` on its USB serial line (115200 baud) with `JOURNAL`, one line per
  extraction (the last first) and `END` (`src/console/SerialConsole.{h,cpp}`, the entry line is made by `src/storage/JournalFormat.cpp`,
  integers only, same format as before). The letter `e` prints (and resets) the counters of the filters of the encoder push (asked 2026-12-08, see above). The letter `p` prints one line of the performance trace (`src/platform/Perf.{h,cpp}`: longest loop pass,
  longest `screen_.update()`, number and longest time of the data flash block operations, since the previous `p`) and resets it. It says nothing by itself and writes nothing.
  The USB write of the R4 waits without limit for the host (2026-12-05: reading from a phone rebooted the board). Since 2026-12-09 the
  answer to `j` goes out a little in each pass (`SerialConsole::continueJournal()`: what the USB takes, 2 ms, one curve search per pass;
  longest console pass ~29 ms, the checksum of one curve read from the data flash) so that it never stalls the pump regulation (the journal and the drawing of the screen take turns while it goes out, `oddPass_`); the longest pass with the pump of each AUTO extraction is kept in the journal entry (`slowPass`, 6 free bits, 2 ms steps) and shown as `| pass N ms` at the end of the line (not when 0); `p` also prints a `TASKS` line (longest time per task, pump on in brackets). Since the same day
  console text goes through `platform/ConsoleOut` (never more than `availableForWrite()`; the command `d` too since
  2026-12-08, and the `DEBUG_PRINT` traces are dropped when the buffer is short): do not use `Serial.print` for the console.
  The wait for a reader that stalls or reads slowly is a budget of the PASS (review R2 2026-12-21, chosen by the user: one pass answers
  every letter and line that came, so waits per answer added up): `consolePassStart(idle)` at the top of `CoffeeMachine::update()`,
  `CONSOLE_PASS_IDLE_MS` 1 s in all at rest, `CONSOLE_PASS_BUSY_MS` 100 ms in all while the pump may run; once spent, the rest of what
  the pass prints is dropped at once. `consoleStart(idle)` before each answer says which budget applies by the state at THAT moment
  (what the pass already waited counts against either): a line printed in the pass that switches the pump on is an answer of its own
  (`updateCalibration()`, the `TARE` of a start). The console does not feed the watchdog. A reader that keeps up loses nothing (`s`
  and `p` are under 1 KB); a slower one loses the end of what a pass prints: accepted by the user. Do not add a wait of its own to an
  answer. Tests `consolePassBudget()` and `calibrationLinesWait()` of `test_machine`, `test_serial_console`. `storage/BootLog` + `platformTrace()` (VBTBKR[500]) keep
  why and where it restarted. `../web/journal_viewer.html` (double-click `../web/read_journal.bat`: Chrome or Edge, Web Serial, sends `j`, closes the
  port, draws; `#test` = self test, `#demo` = example) or `tools/journal_view.py --port COM12` ask and draw. The old sketch `tools/journal_dump.cpp` is gone. Tests: `test_journal`, `test_serial_console` (the stub `Serial` of
  `test/stubs/Arduino.h` keeps `out` and gives `in`) and `journal()` of `test_machine`.
- Standby screen off (asked by the user 2026-12-08): `STANDBY_SCREEN_OFF_MINUTES` 10 after the standby began the backlight goes off
  (`ScreenController::standbyScreenOff()`), until the wake-up. A setting of the phone since the same day: `screenoff`, the 8th value
  of the remote area (10 bytes, 8100..8109: it is FULL, the boot log is at 8110).
- The console line `NEWSHOT` (asked by the user 2026-12-12): printed by `StorageScheduler::run()` once a line of the journal (or its CAL weight)
  and its curve are in the flash (`ExtractionJournal::takeChanged()`); the bridge then reads `j` to renew its copy. Test
  `journalNotified()` of `test_machine`.
- ESP32 bridge (`bridge/` of this repository, 2026-12-08): the ESP32-S3 as USB host of the R4: scale, journal page over Wi-Fi, R4 flash
  (`POST /update`). It embeds `../web/journal_viewer.html` at every build (no copy any more since 2026-12-09): a change of the page is a
  change of the bridge too. Since 2026-12-09 (asked by the user)
  an image sent while the R4 is off waits in the bridge and is written at the next power-on; console `v` answers `VERSION <v>` and the
  image holds `COFFEE_VERSION=<v>` (`src/Version.h`, `tools/version.py` at the root): keep that format, the bridge reads it. The version
  of the R4 is the last commit that touches the firmware (`custom_version_paths` of `platformio.ini`: `machine/` without its tests,
  tools and docs), not the HEAD. `tools/check.sh deploy` (at the root) prints `WAIT` and exits 2 when the R4 is pending. The app uses it
  (`BridgeLink`) when the board is not on its USB.
- Android app (`app/` at the root of the repository, `machine/tools/android/` until 2026-12-09; asked by the user 2026-12-05, tried on their S26+): Java, usb-serial-for-android, a WebView of
  `../web/journal_viewer.html` (copied at build: a single viewer; the page talks to the app through `window.AndroidSerial`, hides the raw
  text there, smoothing checked by default everywhere). The page has the Journal / Settings tabs in the browser too (Web Serial, port closed after each command; asked 2026-12-05). Plugging the board in opens the app and connects (asked 2026-12-05, REPLACES the "no automatic connection" asked earlier that day); else a Connect button (port kept open, `MachineLink`), tabs Journal / Settings. A change of the `j` or `s` answers or of the page needs the app rebuilt:
  `./gradlew assembleDebug` in `app/` (root) with `JAVA_HOME` = `C:/Program Files/Android/Android Studio/jbr`.
  The CI builds it too on every push (job `android` of `.github/workflows/app.yml` at the root, asked by the user 2026-12-06) and keeps the debug
  APK as the artifact `coffee-journal-debug-apk` (signed with the runner's debug key: uninstall an app from the PC before installing it).
  Update over the Wi-Fi (asked 2026-12-19): the bridge keeps the APK sent by `tools/check.sh deploy app` and the app installs it
  (`AppUpdate`, compared by the MD5 of the APK; `bridge/README.md`).
- Bluetooth scale (asked by the user 2026-12-05): the app (`ScaleLink`, `TimemoreProtocol` = port of `bridge/lib/TimemoreDot`, keep
  both the same) connects to the Timemore Dot by itself and sends `w <grams>` (never answered) while the machine is connected.
  An AUTO extraction started with fresh weights stops on the weight (`volume/Scale`, `volume/ScaleVolume`, chosen by `volume/CupCounter`, Volume step 4 of
  `docs/profiles/ARCHITECTURE.md`), own learned stop delay (EEPROM 8130, after the boot log 8110..8126), fallback to the flow
  sensors if the weight stops or drops, loss calibrated by the weight (no CAL offered). Water tests of 2026-12-05 ran 6 g over:
  the anticipation cap went from 8 to 20 g. While weights arrive the screen shows the weight of the scale as it is, tenths and
  negative included (asked by the user: a scale display; `ScreenController::showWeight`), except while the target is set.
  Arc of a weighed extraction (asked 2026-12-05, `ScreenFeed::showWeighedArc`): own circle for the pre-infusion in ml and for
  the wait, none in "Auto", then weight / target, kept after the stop while the drops are measured (`ScreenFeed::arcOnDrops_`). The flow sensor mode keeps its single arc. Learning gain of the scale delay:
  phone setting `scalegain` (0.5, was STOP_DELAY_GAIN 0.3);
  `flowgain` (0.3) is the same for the flow sensors (asked by the user 2026-12-07).
  A cup LIFTED during the measure after the stop (fixed 2026-12-11, journal #180 said 7 g for 60 g): `ScaleVolume::update()` does not follow a weight
  more than `SCALE_LIFT_G` (3 g) under the highest of the last `SCALE_LIFT_SAMPLES` (16): the result stays that peak. Test `test_scale_volume`.
  The learned stop delays themselves are phone settings too (asked by the user 2026-12-07, first read only, then editable): `flowstop` / `scalestop`, hundredths of a s, `isDelaySetting()` / `setDelaySetting()` in RemoteSettings (not in `Settings`: own EEPROM place, written at once by `handleSettingsLine` of ConsoleCommands).
  `barloss` (the loss counted from 1 bar of the puck pressure, `volume/FlowVolume.h`, per profile, not listed for MANUAL, 0 to 25 ml kept in tenths) goes the same way.
- Weights ~1 s late, until the scale is switched off (2026-12-08): the HCI log showed that the official app asks MTU 247 (then the
  Dot puts several frames in a packet) and ours did not: now `requestMtu(247)` before the discovery
  (the bridge needs nothing: NimBLE asks 255 by itself). The link details shown next to the scale state were removed. VALIDATED by the user on the phone (no lag any more). Why it works (a queue of one frame per packet) is NOT proven.
  Command `0x08` is no longer sent either (not in the official protocol, the official app only reads it; it was NOT the cause: lag without it). A forced disconnection did not help:
  Android keeps the physical link ~4 s after the last client leaves (`dumpsys bluetooth_manager` shows it). The official app
  (`com.timemore.blackmirror`) can hold the link in the background: force-stop it before a test.
- Settings from the phone (asked by the user 2026-12-05: the menu's settings, temperature offset, loss, standby, steaming timeout,
  pump level in the pre-infusion): serial LINE `s` / `s <name> <value>` (`src/console/RemoteSettings.{h,cpp}`, table of names and
  limits; `console/ConsoleCommands::handleSettingsLine`): refused while anything runs, written at once. `offset`, `standby`, `steamtimeout`,
  `prepump` are stored at EEPROM 8100 (signature + checksum, `journal_clear` stops there); their `Config.h` names are only the
  defaults. `prepump` 0 = the profile's level, else it overrides the JSON for the pre-infusion. Tests: `test_remote_settings`,
  `remoteSettings()` of `test_machine`.
- Flow curves (branch journal-flow-curves, asked by the user 2026-11-24 to see the flow In / Out and the volume Out in time): `control/FlowRecorder.{h,cpp}` takes one
  sample every `CURVE_SAMPLE_MS` = 500 ms (the water through In and Out since the previous sample, tenths of ml, uint8) from the start of an AUTO extraction until
  `captureJournal()`; since 2026-12-06 (asked by the user: keep everything of every curve, as many curves as fit; losing the old curves once was accepted) the curves are a CHAIN of records of variable length in 975..7999 (`CURVE_AREA_END`), each written right after the previous one, wrapping to 975 over the oldest; header of 6 bytes = sequence, count (<= `CURVE_SAMPLES` 180), flags weighed / pressure, address of the previous record, CRC-8; then In / Out, the pressure of every sample, the weight of every sample (no truncation). The head (address of the newest record) is at EEPROM 22..23 (`CURVE_HEAD_ADDRESS`), written LAST. `walkCurves()` goes back from the head and stops at a record that is not contiguous (one wrap allowed, then nothing under the end of the newest), whose sequence is not older, or whose header is not plausible; checksum checked on the record read. 30 s = 366 B, 19 curves; with the pressure and weighed 486 B, 14. The curve stops with the extraction (`JOURNAL_CURVE_TAIL` 0 since 2026-12-17, asked by the user; 1 = it goes on up to 90 s). Old slots are ignored without `journal_clear`. `Journal::beginCurve / stepCurve / readCurve(sequence, samples, count, &weighed, &pressure) / curveCount()`: `stepCurve()` is ONE block operation of the data flash (1 to 3: the second block of the record first, the header block, then the head if it is in another block), called by `StorageScheduler::run()` one per pass and never during an extraction; `curvesFit()` keeps a smaller EEPROM safe). The sequence number links a curve to its entry. `j` prints `CURVE #n 500 ms N | in ... | out ...` lines after the entries (`SerialConsole::printCurve`: the header in a small buffer, then each number with `Serial.print`, no line buffer),
  `journal_viewer.html` draws them (flow In / Out, volume Out, hover, smoothing). A weighed extraction (bit `weighed` of the entry, since 2026-12-05, asked by the user)
  has the weight too after the In / Out samples (int8, change in tenths of g, every sample), printed as `| weight ...`, drawn instead of the volume Out; `journal_view.py` ignores them. Tests: `test_flow_recorder`, `test_journal`,
  `test_serial_console`, `journal()` of `test_machine` (the stub EEPROM is now 8 KB). After this layout change run `pio run -e journal_clear -t upload` once (it now erases 24..8191 block by block, settings kept) before flashing the machine; NOT needed for the layout of 2026-11-25 (checksum).
- `tools/journal_view.py` (Python, standard library only) parses the text of the console (file, `--port` with pyserial, or `--demo`) and writes one
  HTML page with inline SVG charts (water stacked: cup / loss / Out, target tick, end reason glyphs; duration; temperatures; table). Asked by the
  user 2026-11-22. It has no automated test: check it by eye with `--demo` and a Chrome screenshot (`chrome --headless --screenshot`).

## Writes to the data flash (2026-11-25, branch smooth-ui)
- `src/storage/Flash.{h,cpp}` is the only file of the firmware that includes `<EEPROM.h>`: READS go through it too (`flashRead()`,
  `flashGet()`, `flashLength()`), so that the ESP32 port only changes this module.
- The R4 "EEPROM" is the 8 KB data flash in blocks of 1 KB: every call that changes something erases and programs a whole block (the loop waits).
  `src/storage/Flash.{h,cpp}` `flashWrite()` writes several ranges with ONE block operation per block touched (none if nothing changed), counted
  and timed in `platform/Perf` (console command `p`). The stub EEPROM (`test/stubs/EEPROM.h`) counts `blockOps` like the board. Do not add
  `EEPROM.update/put` calls in a loop: build the bytes and give them to `flashWrite()`.
- `storage/SettingsStore` keeps the settings (`model/Settings.h`: plain data, no flash) and the learned values in the data flash. `SettingsStore::save()` / `saveStopDelay()` = one block operation. `MachineControl` (`control/`, which owns the store and the scheduler): `saveSettings()` only marks the settings in force to be written (applies the setpoint at once),
  `StorageScheduler::run()` (`storage/StorageScheduler.h`) writes them `SETTINGS_SAVE_DELAY_MS` (1.5 s) after the last change; `saveSettingsNow()` (extraction start) writes at once.
  It does ONE block operation per pass at most and NONE while `!MachineControl::flashQuiet()` (an extraction is active, except FLUSH_WAIT where the pump
  is off; the control adds it itself in `updateStorage(now, screenQuiet)`) or while the screen does not allow it, which `CoffeeMachine::updateStorage()` tells
  (`!ui_.animating() && !control_.snapshotStale()`): journal entry (captured at the end of the extraction by `captureJournal()`, made by `extractionLine()` of `control/JournalLines.h` like the overpressure line, written by `ExtractionJournal::write()`),
  stop delay, settings, then the pieces of the curve. `cupWeightEntered()` writes a pending journal entry first (the weight goes into it).

## Tests (host, no Arduino)
- `./test/run.sh` runs all tests (needs bash and g++; on Windows use WSL or Git Bash).
- `test_display` is a property test (incremental drawing must equal a fresh draw). `test_sim_*` use the flow simulator `test/mock/FlowSimulator.h`
  (copied over `FlowSensor.h` by `run.sh`); the other tests use the mock `test/mock/FlowSensor.h`.
- The tests share the Arduino stand-in `test/stubs/ArduinoStubs.cpp` (clock `t`, `pins[]`, `Serial`, `SPI`, `EEPROM`) and
  `test/stubs/TestSupport.h` (`CHECK`): a new test includes `TestSupport.h`, and `run.sh` links the stubs. Do not copy
  those definitions into a test again. `./test/run.sh test_machine test_heater` runs only the tests named.
- How a test reaches the firmware (2026-12-21; no test redefines the keywords `private` / `protected` any more, `run.sh` refuses it;
  details in `test/README.md`). The bodies of the tests call helpers (top of `test_machine.cpp`: `extractionOf(m)`, `flowOf(m)`,
  `settings(m)`, `pressStart(m)`, `look(m)`...), and a helper reads or acts, in this order of preference:
  1. from outside: the hardware of the stubs (`pins[]`, `t`, `Serial.in` / `Serial.out`, `EEPROM.mem`, `stubDimmer`, the pressure
     windows, the pixels, `stubInterrupt(pin)`, `mockFlowSensorOf(machine)`) and `snapshot()` (the state at the end of the last pass);
  2. a public `const` accessor, only if the firmware could ask the same question (never added just to make a test compile);
  3. the ONE test access of the class: `friend struct <Class>TestAccess;` in the class, the struct in `test/stubs/` (or at the top of
     the only test that uses it), one small function per thing reached with a comment saying why the interface is not enough.
- File names are case-sensitive on the CI (Linux) but not on Windows: write every `#include` and every script path with
  the exact case of the file, and rename a file with `git mv` (twice for a change of case only).
- `./tools/render_screens.sh` regenerates the PNGs of `docs/images` (README and documentation); they must stay identical after display changes
  that are not meant to change the look. It needs Pillow: on this machine `python3` is a Store stub, use
  `C:\Espressif\tools\python\python` (`pip install --user pillow`, and no `-I` flag, which hides the user site).
- Animations: `test_roll`, `test_fade`, `test_fade_random` (random pushes then settle = quiet pushes), `test_fade_machine` (a whole
  extraction and flush against a full redraw). `run.sh` builds the logic tests without animation (`-DFADE_*=0 -DROLL_*=0`) and the tests
  that follow the volume number by number (`test_volume`, `test_pre`, `test_manual`, `test_sim_flow`) with `-DDEFAULT_LOSS_ML=30.0f`.
- The icons are stored compressed (`src/display/IconsData.h`, generated, do not edit). The readable source is
  `tools/icons_raw.h`; after changing it run `./tools/compress_icons.sh` (it checks that the decoded icons equal the source).
  It also holds the welcome picture (96 x 96, shown `WELCOME_MS` = 2 s at start-up). Since 2026-12-06 (asked by the user) it is drawn from the vector
  `tools/twemoji_hot_beverage.svg` (the Twemoji cup it was made from) by `tools/welcome_from_svg.py` (Pillow + rsvg-convert; then `compress_icons.sh` and
  `render_screens.sh`), same size as the R3 one; the Android app icon is the same cup (`app/.../res/drawable/ic_launcher_foreground.xml` at the root). To change it from a PNG instead, convert one with
  `tools/png_to_icon.ps1` (Windows PowerShell, the palette maps each color to a level 0..3, see its header), paste the
  result in `icons_raw.h` and run the script. `test_welcome` checks that the decoder draws the pictures exactly.
  Since 2026-11-24 `icons_raw.h` holds 4-bit pixels (levels 0..15, 15ths of the icon color): the thermometer, drop and clock were smoothed
  from the old 4-level ones (contour rebuilt at 16 times the resolution); the steam and the welcome picture the same way on 2026-12-03
  (`png_to_icon.ps1` still writes only the levels 0, 5, 10, 15: a new picture made with it has 4 levels). The token format is described in `tools/compress_icons.cpp` and read by `drawIcon()`.
- Progress arc (AUTO extraction, branch ui-arc): follows In - Out against target + loss + the wait (`showWaterSent(net, waitSeconds)`, called by `ScreenFeed::showExtraction` (pre-infusion, wait and RUNNING only; a switch to MANUAL clears it; the flush (its time) and the warm up (its water) use it too through `showArcProgress()`, asked by the user 2026-12-05) with
  `ExtractionController::waitElapsedSeconds()`; user choices 2026-11-24: it must move from the start, not with the cup volume, and it must NOT stop during
  the wait of the pre-infusion: the wait counts as water at `ARC_WAIT_ML_PER_S`). `test_arc_progress` checks it. A ring of `ARC_SEGMENTS` along the edge, drawn by `ScreenController::stepArc()`
  (12 segments per `update()`), `drawArcSegments()` / `eraseArc()` in `DisplayArc.cpp`. The zones of the fields are erased by `eraseZone()`,
  which stops at the inner circle of the ring: the ring must stay clear of everything. Since 2026-12-05 (asked by the
  user) the ring is 8 px thick (inner edge at 112; 80 % of the brightness of the icons, `ARC_BRIGHTNESS_PERCENT`) and EVERYTHING else but the welcome
  picture is reduced to 88 % (fonts, icons, every position of `Layout.h`): the content stays within 100 of the middle, 12 px of room (it was 2).
  The fonts were regenerated with `generate_fonts.py` from a Poppins-Bold.ttf that gives the same glyphs as the previous `Fonts.h`. `test_arc` checks the geometry.
  End (asked by the user 2026-12-05): the arc is erased as soon as an extraction, flush or warm up ends, reached or interrupted
  (`ScreenController::clearArc()`): the result is shown without it, also after a flush over it.
- A flush that becomes a warm up (asked by the user 2026-12-05): the water of the flush is counted without being shown and is part of the
  warm up volume (`carriedMl_`), its time is part of the duration, and the arc goes on from where the flush had it (`carriedArc_`, no restart, no jump back).

## Pressure transducer (started 2026-12-06 on the branch `pressure`, merged into master 2026-12-07)
- A7, 0.5-4.5 V = 0-12 bar, between the pump and the boiler, same 5 V as the Nano (ratiometric: no reading of the 5 V). A timer interrupt
  (`platform/PressureAdcRenesas.cpp`, FspTimer, 1 kHz, analogRead 14 bits) makes windows of 20 ms (a mains period) in a queue;
  `drivers/PressureSensor` converts, checks (fault out of 0.2..4.8 V) and filters them (`drivers/PressureFilter`, two-state Kalman,
  own code after the idea of GaggiMate: do NOT copy GaggiMate (CC BY-NC-SA) or Gaggiuino (CC BY-NC) code). Console letter `b`.
  Tests `test_pressure_filter`, `test_pressure_sensor` (stub queue `stubPressureWindows` in ArduinoStubs.cpp).
- `PRESSURE_SENSOR` (Config.h) is OFF until the transducer arrives (not received on 2026-12-06): nothing read, no safety (a floating
  A7 could fake an overpressure). Advised: 100 kOhm from A7 to GND.
- Overpressure (done 2026-12-06, asked by the user): 3 windows >= `PRESSURE_MAX_BAR` 12 bar (11 until 2026-12-11, asked by the user), or 3 windows over the range (> 4.8 V,
  `PressureSensor::saturated()`) while `pumpLevel() > 0` -> `MachineControl::checkPressure()` stops
  the cooldown and calls `ExtractionController::pressureFault()`: state EXTRACTION_ERROR_NO_WATER (the drop blinks) with
  `PumpController::lock()`, `clearError()` ignored, cooldown pump refused: only a reboot. Journal reason END_OVERPRESSURE (7, the bits of a
  blank slot: `Journal::read()` now treats only an all-0xFF slot as blank, which also fixed END_DIMMER entries that were taken for
  blank ones); outside an AUTO extraction a line of its own with the phase (FLUSH, WARM, MANUAL, IDLE). Test `overpressure()` of
  test_machine.
- "Time" screen (asked 2026-12-07): the volume stays LARGE as with the other profiles, the duration is large only while set in the
  settings mode (`ScreenController::timeBeingSet()`); outside that mode a turn never changes it (not even over the result).
- Later still on 2026-12-08 (asked by the user): a short push of the encoder on the profile screen validates the choice (back to the usual
  screen, no settings mode); the number under the dot rolls sideways from the previous one, following the turn (`showProfilePosition()`,
  `drawRolledDigits()`, `PROFILE_ROLL_MS`); the ring of the settings mode blinks with the very cycle of the edited row
  (`SETTINGS_BLINK_*`, in step with it in the edit; it first breathed on its own at 1.6 s, replaced the same day) (`breatheRing()`), drawn at a
  brightness by `drawArcRing()` from a copy of its pixels (about 5 KB of RAM: 19.2 KB used of the 24000 B budget).
- Profile screen scrolling (asked by the user 2026-12-08 as a TRY, REPLACES the name fade at a turn and the quick scrolling below): while
  turning only the numbers and dots move, the name STAYS (asked: do not erase it) and gives way to the new one `PROFILE_NAME_DELAY_MS` (100; 400 at first, shortened drastically at the user's request 2026-12-08) after the last turn
  (`ScreenController::stepProfileName()`).
- Number of the profile (asked by the user 2026-12-08): its place in the menu from 1 (first slot + 1; changed the same day with the
  alphabetical menu: the user wants 1, 2, 3, 4), inside the drop of the main screen (`drawDrop(visible, number)`) and
  under the chosen dot of the profile screen. Quick scrolling (same day): notches within `PROFILE_QUICK_TURN_MS` replace the name at once
  (`profileSnap_`, no fade), every notch counts, `drawProfileName()` erases only around the new name, a dot is one SPI block.
- Menu of the profiles (asked by the user 2026-12-08: "elegant", nothing removed by hand; REPLACES "the menu order = the order of the
  files"): alphabetical by short name (sorted by `tools/profile_to_header.py`), and only the profiles the machine can run:
  `ShotProfile::requiredSensors()` is deduced from the phases (pressure pump / limit / target -> `PRESSURE_SENSOR`, constant flow ->
  `FLOW_OUT_SENSOR`), compared to the sensors of `Config.h` in `ShotProfile.cpp`. The scale never counts (plugged on the fly, said by the
  user). A new sensor = one `ProfileSensor` bit. `profileNameOfSlot()` names a profile that left the menu (journal). Test
  `test_profile_menu` (built without the transducer; the other tests have it, so their menu is Ascaso, Const Flow, Adaptive, Manual, Time).
- Profile slots (2026-12-08): the flash holds the `"slot"` of the JSON (`ShotProfile::slot`, `profileIndexOfSlot()`), never the index:
  byte 9, the stop delays (8140 by slot), the journal. NEVER change or reuse a slot; a new profile takes the next one (<= 7) and is added
  to `test_profile_slots`.
- "Constant Flow" profile (asked by the user 2026-12-08, `docs/profiles/constant_flow.json`, slot 4, first coffees 2026-12-08): as
  "Ascaso" (`"menu": true` -> `ShotProfile::menu`, `makeMenuProfile()`, `ExtractionController::start(..., source)`), then a pump
  `PROFILE_PUMP_CONSTANT_FLOW` (JSON "constant-flow", not GaggiMate): 100 % for `CONSTANT_FLOW_SETTLE_MS`, In - Out averaged over
  `CONSTANT_FLOW_MEASURE_MS`, then the pump jumps to `CONSTANT_FLOW_START_LEVEL` 85 % (asked 2026-12-08 after journal #148 / #149; gain
  unchanged, to raise for this profile only if the flow still rises more than ~15 %) and that flow is a ceiling held by `FlowLimit` on
  In - Out (`PumpController::stepConstantFlow()`); min 0.5 ml/s, the menu LIMIT caps it. Test `test_constant_flow`.
- "Manual" and "Time" profiles (asked by the user 2026-12-07; `manual.json`, `time.json`): `profileStyle()`, run by
  `ExtractionController::startManual()` (state MANUAL, not journalled); "Time" ends on its duration (`Settings::timeSeconds`, 1..120 s,
  EEPROM 8184) with the arc, and its duration is set in place of the volume (`ParameterEditor::timed()`).
- Coded on 2026-12-06 (decided by the user that day, nothing tried on the machine: no transducer yet; details in "Profiles with a
  pressure" of docs/DOCUMENTATION.md):
  - Profiles: `docs/profiles/adaptive.json` ("Adaptive") built in beside current_auto ("Ascaso"); `PROFILE_LIST` in Profiles.h (manual.json is
    `"utility": true`). Turning the encoder at rest selects the profile on the PROFILE SCREEN (asked 2026-12-06, variant B: "PROFILE" +
    short name + dots; first turn = backlight fade `PROFILE_FADE_OUT_MS` 80 / `PROFILE_FADE_IN_MS` 150, next turns fade the name only, back to
    the usual screen 2.5 s (5 s until 2026-12-07) after the last turn or on any button; names "Ascaso" and "Adaptive", '/' = code ':' of FontName; `ParameterPanel::selectProfile` / `ScreenController::profileTurn`,
    EEPROM byte 9); the volume is set in the settings mode. Since 2026-12-07 (asked) the FIRST turn only opens the screen on the profile in use. Only the menu volume overrides the JSON; phase temperatures ignored.
  - Pumps `pressure` / `flow` with limits, transitions, adaptive: `PumpController::step()`, `pump/PressureControl`
    (FF + PID, drive mapped to PUMP_START_LEVEL..100, level to the dimmer at most every PUMP_LEVEL_HOLD_MS). Gains are GUESSES from a
    simulation (test_pressure_control). Without a valid pressure: pressure targets never reached, pressure pump at 100 %.
  - One learned stop delay per profile (EEPROM 8140, 8 slots; AUTO keeps byte 14 and the flow limit rule).
  - Screen: compact top during anything that runs when the transducer is present (`ScreenController::showPressure`, FontMini, icons
    ICON_GAUGE / ICON_THERMOMETER_SMALL), pressure under STEAM. test_compact (incremental = fresh drawing).
  - Journal: `wait` is 4 bits, + `profile` (3 bits) + `pressure` bit; pressure samples (tenths of bar) after In / Out in the curve
    record, before the weight, every sample (chain of records, 2026-12-06). Console `| pressure` / `| profile <name>`; journal_viewer.html draws it.
  - Calibration from the console, line `c zero|opv|filter [level]|stop` (`pump/PressureCalibration`, test_pressure_calibration,
    `pressureCalibration()` of test_machine): zero kept at EEPROM 8180; OPV stops at 11.5 bar (10.5 until 2026-12-11, asked by the user). `c sweep` and `c step` removed 2026-12-14 (asked by the user).
  - Settings mode (asked 2026-12-06, also for master's behaviour): the entry keeps the volume selected and the row being set blinks
    (`ScreenController::setSettingsBlink`; since 2026-12-07, asked by the user, 50 % shown with fades: 0.45 s shown, 0.15 s out, 0.45 s hidden, 0.15 s in; a turn shows it at once); before, the entry selected the next
    parameter to show the mode.
  - Open points: flow pumps measure In (not In - Out); the scale stop
    delay is shared by all profiles; PUMP_START_LEVEL 45 is a guess.

## Git rules
- The git rules ("pousse", no force-push, commit lines) are in the `CLAUDE.md` at the root.
- Branches: `master` (working, Nano R4 only), `r3` (the Nano R3 version, frozen on 2026-11-24) and `pid-tuning` (tuning firmware without the UI, serial console, own tests, and the
  measured tuning results in `tuning/`). The other branches were merged into master and deleted. `r3` and `pid-tuning` keep the layout
  before the monorepo (the machine at the root, no `machine/`): never merge `master` into them.

## Display
- Anti-aliased fonts (Poppins Bold, user choice 2026-11-24; 4 bits per pixel = 16 levels since 2026-12-03, 4 before: steps on slanted edges) in `src/display/Fonts.h`, GENERATED by
  `python3 tools/generate_fonts.py Poppins-Bold.ttf` (needs Pillow; the TTF is not in the repository, the URL is in the script header).
  Do not edit `Fonts.h` by hand. The structure is Adafruit GFX (`GFXfont` / `GFXglyph`) but `DisplayText.cpp` reads the masks itself.
  The sizes are those of the old pixel fonts, reduced to 88 % on 2026-12-05. After a change of a font run `render_screens.sh`.
- SPI speed (2026-11-25): on this core Adafruit_SPITFT sends every pixel as two `SPI.transfer(uint8_t)`. `Screen` (Screen.h) has `pushPixels()` / `pushColor()` (big-endian bytes in a 256-byte buffer, `SPI.transfer(buffer, count)` by chunks, refilled each time because the transfer overwrites it) and overrides `fillRect()` (so `fillScreen()` too); every pixel sent by the display files goes through them on the board. The host tests keep the library calls (`ARDUINO_STUB`). The byte order was NOT yet confirmed on the board (wrong colors would show at once).
- Digits are drawn as opaque glyph blocks with fixed-width cells so a number changes without a blank moment.
- Transitions (`ScreenController`: `Fade`, `stepFades`, `stepRolls`; timings in `Config.h`): the seconds roll (`ROLL_DURATION_MS`), the
  volume does NOT roll (user, 2026-11-24, after trying the tens only). A change of parameter or mode fades out (`FADE_OUT_MS` 60 ms) then
  fades in (`FADE_IN_MS` 550 ms, from `FADE_IN_START_PERCENT` 20 %), uniform for every row, the drop and its letter, no zoom, old and
  new never drawn together. All validated by the user on the real screen; ask before changing a timing.
  A phase tag that appears or disappears (PRE, WAIT, FLUSH: `showExtractionValues()`) and the return to ready (`showReady()`, also when only the number changes) fade the row the same way
  (`fadeRow()`, from the look the row has to the look the state gives; the blinking of the FLUSH tag waits during its fade; the frames of a fade in follow the number as it is now). `tools/render_screens.cpp` settles the fades before saving
  (the `set-*` pictures of docs/images showed the screen before the fade and were corrected on 2026-11-25).
  Big changes of the screen (steaming mode in / out, standby in / out; branch smooth-ui, 2026-11-25, not yet seen on the board): the backlight (D9, PWM through `analogWrite` ONLY, never `digitalWrite`
  again; `setBacklight(level)` squares the level) fades out (`BACKLIGHT_FADE_OUT_MS` 150), `ScreenController::update()` draws the new screen in the dark once `BacklightFade::step()` says the backlight is off (`drawNewScreen()`:
  clear + redraw, or the standby picture; always the screen of the state at that moment, so a second change during the fade only changes what is drawn), then fades in (`BACKLIGHT_FADE_IN_MS` 250).
  While it is going dark `update()` draws nothing and `canDraw()` blocks the direct drawings. `animating()` is true meanwhile. Test: `test_backlight`; the other tests are built with both at 0. Frames are drawn at most every
  30 ms from `update()` (no `delay()`). The tests of the logic of the screen are built without animation (see `test/run.sh`).
- Start-up sequence: `ScreenController::begin()` draws the welcome picture in the dark and fades the backlight in (`beginWelcome()`, `BACKLIGHT_FADE_IN_MS`, a fixed number of `delay()` steps: it runs in `setup()`; `test_backlight` checks it), the probe and the flow sensors start while it is
  shown, `finishWelcome()` waits for the rest of `WELCOME_MS`, clears the picture and draws the icons in the dark, then
  `update()` draws the values and `show()` lights the screen. Measured on the board: 311 ms of black screen between the
  picture and the real screen, 193 ms of which are the first values (the drawing of the digit blocks is the slow part).
- Limits that keep the layout valid: volume <= 99, pre-infusion <= 50. Wait <= 30 s (9 before 2026-12-08) and flush <= 10 s: from 10 on, the
  tagged duration is drawn in small digits.

## Code conventions (asked by the user)
- The constants (step 6 of `../logs/architecture_plan.md`, 2026-12-20): `src/config/Pins.h` (wiring), `src/config/Tuning.h` (limits, defaults,
  thresholds, calibrations, safeties, regulations), `src/config/UiConfig.h` (gestures, screen durations, animations). Include `Config.h`,
  which includes the three; where notes here say "Config.h", the value is in one of them.
- Identifiers and comments in English. Comments are generous and say why; the code is airy (blank lines between
  steps) and easy for a human to read before it is short. The word is "grouphead".
- Naming: a source file in `src/` has the name of its class in CamelCase (`CoffeeMachine.cpp`), data members end with
  `_` (`pumpPin_`), tests, tools and scripts are snake_case. `coffee_screen.ino` keeps its name (the Arduino IDE wants
  the name of the folder). The folders are the layers: `config`, `model`, `platform`, `drivers`, `pump`, `boiler`, `volume`, `storage`, `control`, `display`, `ui`, `console`, `app`
  (`model` holds the data every layer shares: `ShotProfile`, `ExtractionState`, `Settings` (the values only: `storage/SettingsStore` keeps them in the data flash), the snapshot; who may include whom is the table of
  `tools/check_layers.sh`, run by `tools/check.sh` and the CI).
- The control and the application (2026-12-21): `control/MachineControl` (`control_`) owns every module that measures, decides or drives
  (`flow_`, `temperature_`, `heater_`, `cup_`, `extraction_`, `pressure_`, `dimmer_`, `learning_`, `modes_`, `calibration_`, `journal_`,
  `store_`, `storage_`), the settings in force (`settings_`) and the snapshot. Its public members are the only way in: the requests of
  the user (`model/MachineRequests.h`) and of the console (`model/ConsoleRequests.h`), both inherited publicly; `snapshot()`,
  `settings()`, `journal()`, read only; `replaceSettings()`; and the steps of a pass (`beginOutputs()`, `loadSettings()`,
  `beginSensors()`; `scaleWeight()`, `scaleBatteryArrived()`, `updatePressure()`,
  `updateWater()`, `pumpOn()`, `updateDimmer()`, `checkDimmerFault()`, `checkSteamTimeout()`, `snapshotStale()` /
  `updateStorage(now, screenQuiet)`, `updateProbe()`, `updateStandby()`, `updateHeater()`, `takeSnapshot()`, `enterSteamingWhenFree()`,
  `notePumpPass()`). It includes nothing of `ui/`, `display/`, `console/`, `app/` and never calls the interface: an event the interface
  must see once is a count in the snapshot (`scaleBatteryLines`, compared in `UserInterface::followMachine()`).
  `app/CoffeeMachine` owns `control_`, `console_`, `ui_`, `commands_` and nothing else but `oddPass_` and `pumpWasOn_`: `begin()` and
  `update()` are the ORDER of the steps of the three, with the mechanisms of the R4 (`oddPass_`, `PerfScope`, `TaskScope`,
  `platformTrace`, when the screen allows a block of the data flash), and it answers `ConsoleHost` (what needs the control AND the
  interface). It decides nothing about the pump, the valve, the heater or the settings: a new decision goes to `MachineControl`, a new
  step of the pass is called from `CoffeeMachine::update()` at its place in the order. Keep the order of a pass, of the readings of
  `millis()` and of the block operations when touching either (`test_machine` checks them; its helpers `controlOf(m)`,
  `extractionOf(m)`, `flowOf(m)`... are the only place that knows where a module is).
- Draft and settings in force (2026-12-21):
  `MachineControl::settings_` = the settings IN FORCE, read by the control, the boiler, the modes, the learning, the journal and the storage;
  `UserInterface::editor_` = the DRAFT the user edits, read by the screen and `ParameterPanel` only (the console reads `settings_` since step 15). Only
  `settingsValidated()` (a request of the interface, `validateDraft()`) copies the draft to `settings_`, all but the LOSSES (the one in force
  and those of `stored[]`): they are the control's, corrected by the weighings, and the draft follows them through the snapshot
  (`settingsLossMl`, `followMachine()`). `CoffeeMachine::applyRemoteSettings()` replaces both (`MachineControl::replaceSettings()`: in force and
  written; then `UserInterface::settingsReplaced()`: the draft). Every exit of the settings mode validates, a start that is
  refused too. `StorageScheduler` refers to `settings_` (no copy). Test `draftAndInForce()`.
- `ui/UserInterface` (step 13c, 2026-12-21; `ui_`): the user's side. It owns `input_`, `editor_`, `screen_`, `panel_`, `feed_`: what each
  gesture does (`userEvent()`, `handlePush()`, `handleStartButton()`), the settings mode, the hold arc, section 4. It reads ONLY the
  snapshot (in section 1: the one of the pass before; two gestures of one pass are judged on the same one) and the draft, no module of
  the control, and never looks at the snapshot to know what a request it has just sent did. It asks through `model/MachineRequests.h`
  (the future queue), which `MachineControl` implements and decides with its REAL state: `startPushed()`, `selectPushed(warm)`, `tareAsked()`,
  `steamSwitched()`, `settingsValidated()`, `cupWeightEntered()`, `activity()`, `wake()`. Order before a start or a flush
  (`keepWhatIsSet()`): the weight of CAL, the settings, THEN the push. A CAL withdrawn (offer gone in the snapshot, another profile,
  `settingsReplaced()`) goes through `UserInterface::withdrawCalibration()` / `ParameterPanel::withdrawCalibration()`: its edit ends and the
  volume is selected, never validated later; the weight is sent only while CAL is offered (`calibrationSelected()`), and
  `MachineControl::cupWeightEntered()` ignores it without `calOffered_` or while water runs (tests
  `calWithdrawnThenValidated()`, `calWithdrawnValidatedAtNextStart()`, `weightWithoutOffer()`). Starts, stops, flush, warm up, tare, calibration,
  safeties, loss and journal are the control's. The start button during the measure of the drops leaves the settings mode WITHOUT going back
  to the volume: on purpose. Tests
  `requestOrder()` (the interface alone, over a `RequestLog`) and `gesturesOnSnapshot()` of `test_machine`; its helpers take the snapshot again
  before a gesture made between two passes (`look()`).
- The draft: `UserInterface::editor_` (`ui/ParameterEditor`). `ScreenController` only reads it, through `display/DraftView.h` (the narrow read-only view `ParameterEditor` implements: `settings()`, `active()`, `calibrationValue()`; `display/` includes nothing of `ui/`), given to `begin()`, and keeps what it draws
  (`shown_`, the parameter drawn large). A change the screen animates goes through `ui/ParameterPanel` (`panel_`): the editor
  first, then the screen told (`showSelection()`, `selectionMoved()`, `prepareAdjust()` / `parameterAdjusted()`, `profileTurn()` /
  `profileChosen()`, `settingsReplaced()`). Never change the settings from `display/`, which reads the draft (`draft_->settings()`). The
  tests of the screen alone use `test/stubs/ScreenRig.h` (the screen with an editor and a panel, as the machine has them).
- The answers to the serial commands are in `console/ConsoleCommands` (2026-12-20). `ConsoleCommands::Modules` has 5 references: the
  console, the settings in force (read only), the snapshot, `ConsoleRequests &control` and `ConsoleHost &host`; it holds no module of the
  control, no driver, and does not read the draft. The refusals
  ("ERR busy", no water, standby, calibrating) are judged on the snapshot (taken at the end of the pass before; the console is the first step of
  a pass). What it asks of the control is `model/ConsoleRequests.h`, which `MachineControl` implements: `flashQuiet()`, the learned values
  and `setLearnedValue()` (it writes the journal entry that waits first, `MachineControl::writeJournalEntry()`), `startCalibration()`,
  `stopCalibration()` and `openValve()` (checked again on the REAL state, accepted / refused: a command
  of the same pass may have changed it; the texts of `o` are in `ConsoleCommands::handleValveLine()`), `pressureBar()` / `pressureZero()` /
  `setPressureZero()` (c zero), and the status lines of the drivers the control owns (`pressureStatus()` for `b`, `probeDiagnosis()` /
  `probeOutOfRangeLine()` for `p`, `dimmerStatus()` for `d`; `e` reads the static counters of the encoder driver). A change of the
  settings is asked of the application, `ConsoleHost` (in `console/ConsoleCommands.h`, implemented by `CoffeeMachine`), because it needs
  both sides: `settingsForChange()` (the draft is validated by `UserInterface::validateDraft()` BEFORE the value is
  built from the settings in force) and `applyRemoteSettings()` (`MachineControl::replaceSettings()` writes the journal entry that waits,
  then the settings; then the draft is replaced). The list `s` shows the settings in force, not the value being set (the only deviation). Test `consoleOnSnapshot()`.
  The extraction and a calibration never own the pump together (review R2, 2026-12-21): a `c` or `o 1` read in the very pass of a
  start is refused by the control on its real state. Test `calibrationAtStart()`.
- `model/MachineSnapshot.h` (step 3a of the same plan, 2026-12-20): plain values of what is SHOWN (temperature, heater, pressure,
  extraction, arc progress, scale, modes) and of what the gestures are judged with (step 13c: `calibrating`, `calOffered`,
  `calEstimateMl`, `settingsLossMl`, `lastActivityAt`; the settings mode left it, it is the interface's own state), and the events to be seen once (`scaleBatteryLines`, a count, with `scaleBatteryAt`), taken once per pass by `MachineControl::takeSnapshot()` at the end of section 3 of `CoffeeMachine::update()`
  and read through `snapshot()`. One instance (`snapshot_`); the settings are not in it. Test `snapshot()` of `test_machine` compares
  it to the modules in every kind of pass. A value the screen needs goes into it, once.
- `ui/ScreenFeed` (step 3b, 2026-12-20; `feed_`): section 4 of `update()`, the screen fed by the snapshot, the draft and the settings mode (`input_`) alone
  (`showExtraction()`, then `showStatus()`); it keeps what only the screen needs between passes (the result kept 30 s, the arc of the
  drops, the battery and the target shown a moment, the phase last seen) and the interface tells it the events the snapshot cannot say
  (`targetTurned()`, `dropResult()`) and the one it sees there (`scaleBatteryArrived()`, when the count `scaleBatteryLines` of the snapshot changes). The start of an extraction / flush / warm up is seen in the snapshot
  (`showStart()`, step 13b, 2026-12-21; test `startsSeen()`): `startExtraction()`, `startFlush()`, `startWarm()` do not call the screen.
  Still direct calls of the screen: the gestures of section 1 (hold arc, profile screen, settings). Step 10 (2026-12-21): the machine decides nothing with `feed_` any more (`busy()` reads `snapshot_.active`, the last state
  published; `resultShown()` is for the tests), and the drop of the no-water error and the final volume after the settle come from the
  snapshot too (`settlePending` going to false). The data flash is not written in that very pass (`justSettled` in `MachineControl::snapshotStale()`, asked by `CoffeeMachine::updateStorage()`): the volume is
  drawn first. When the steaming mode starts in section 4 the snapshot is taken again (by `CoffeeMachine::updateScreen()`): the interface sees it (`followMachine()`), validates
  the draft and leaves the settings mode in that very pass.
- `ui/UserInput` (step 4a, 2026-12-20; `input_`): the gestures. It owns the encoder, the two buttons, the steam switch, the state of
  the select push (hold, double push window) and the settings mode (`settingsMode()`, `editing()`, the timeout); it decides what a
  gesture means and gives a `UserEvent` to `UserInterface::userEvent()` (interface `UserInputHost`, which also answers standby, profile
  screen, something running, a flush running), at once and in the order of the pass. Every event but the hold of the encoder is an
  activity. What an event does is in `UserInterface`, which enters and leaves the settings mode through `input_` (its conditions and the
  volume selected are not matters of the gestures).
- `control/ShotLearning` (step 4b, 2026-12-20; `learning_`): the values learned from the extractions OUTSIDE the settings: the stop
  delays (flow sensors per profile, scale), barloss and the first drop, with the profile of the last extraction (`profile()`), their
  "to be written" flags and the CAL offered once (`calibrationDue()`). `prepare(profile)` before a start (writes what the last
  extraction left, gives this profile's values), `update()` after the extraction in each pass, `learnFromCal()` / `learnFromWeight()`
  when counted from 1 bar; `StorageScheduler::run()` asks `writePending()` and lets `writeNext()` do one block operation, at the same place in
  its order as before. The loss of the settings (`Settings::loss`), the journal and the screen stay in the machine
  (`cupWeightEntered()`, `calibrateByWeight()`). The console reads and sets the learned values through `ConsoleRequests`, which the
  machine hands on to it.
- `MachineModes` does not know the screen (step 12, 2026-12-21): it only changes its state, carried by the snapshot (`steaming`, `cooldown`,
  `standby`, `screenOff`); `ParameterPanel::followModes()` tells the editor and the screen what changed (called by `UserInterface::followMachine()`), first thing in section 4 and
  again when the steaming mode starts there. No block of the data flash is written in the pass where a mode changes (`modeChanged` in
  `MachineControl::snapshotStale()`: the fade is not in `animating()` yet). Test `modesFollowed()` of `test_machine`.
- `control/MachineModes` (step 4c, 2026-12-20; `modes_`): the steaming mode (`steamSwitched()`, `enterSteamingWhenFree()`,
  `checkSteamTimeout()`), the cooldown of the boiler (`updateCooldown()`, `stopCooldown()`, its `BoilerCooldown`), the standby
  (`updateStandby()`, `wakeUp()`) and the time of the last action (`noteActivity()`, `lastActivityAt()`, which the settings mode times
  out from too). It gives the heater `heating()` and `inflowMlPerSec()`. What it needs of the machine goes through `MachineModesHost`
  (`saveSettings()`, which reads `steaming()` for the setpoint). `CoffeeMachine::update()` reads
  as a row of steps: `updateConsole()`, `updateInputs()`, `updateControl()`, `updateDimmer()`, `updateStorage()`, `updateBoiler()`, `control_.takeSnapshot()`,
  `updateScreen()`, each calling the steps of `control_` and `ui_`; the mechanisms of the R4 (`oddPass_`, `TaskScope`, `PerfScope`, `platformTrace`) stay.
- `ExtractionController::update()` (step 16 of `../logs/architecture_plan.md`, 2026-12-21; no change of behaviour, checked against the old code
  on 3000 random runs) is a row of steps in a fixed order: `pauseExpired()`, the pump regulation, `waterMissing()`, `phaseOver()`,
  `puckTimedOut()`, `nextPhaseOrEnd()`, `updateCountdowns()`, `targetVolumeReached()` (the warm up and the target volume), the volume
  period, `tooLong()`. A step that may end the extraction returns true and `update()` returns. `flags` is read again after each change of
  phase; `puck_.tick()` is called on every pass of "Auto", even when the phase is already over; the volume target is compared on every pass.
  Keep that order and those three points when adding a step.
- `storage/StorageScheduler` (step 5, 2026-12-20; `storage_`): the writes to the data flash that can wait, in their order; it
  refers to the settings in force, which wait there to be written. It sees the journal and the learned values through `JournalWrites` and `LearnedWrites` (`storage/`
  includes nothing of `control/`); `MachineControl` owns it and runs it in `updateStorage(now, screenQuiet)`, quiet = `flashQuiet()` and what the application says of the screen
  (`!ui_.animating() && !control_.snapshotStale()`).
- Still a prototype: no EEPROM versioning or migration. When the layout changes, change `SETTINGS_MAGIC`: the
  settings take their defaults once.
- One change per commit when several are asked. A risky refactor is tried on a branch, its flash size measured, and
  the branch deleted if it does not fit or is not wanted. Stay on `master` unless told otherwise.

## Behaviour decided by the user (`docs/DOCUMENTATION.md` has the full description; ask before changing)
- During an extraction a long push does nothing and neither does a double push.
- A missed push is better than a false one: no encoder detection that can invent a push.
- Colors: the numbers never change color; the tags (PRE, WAIT, FLUSH, CAL) use the icon
  orange. (2026-12-07, asked by the user: the A / M letter in the drop is gone, the profile choice replaces it;
  `DISPLAY_ICONS` is gone too, an option of the R3 flash.) A tag keeps its place and is not redrawn when only the number changes; the units move as little as possible
  while a value is set (flicker).
- The result of an extraction stays 30 s (10 s before 2026-11-24, asked by the user), counted from the END of the flush, no blinking (asked by the user 2026-11-19), then the target volume and
  0 s come back. Same in AUTO and MANUAL; a change of mode resets it.
- MANUAL: the volume at rest is 0 (it is not a target).
- CAL comes right after the volume in the double push cycle; validating a weight goes back to the volume.
- No water in an AUTO / profile extraction (asked by the user 2026-12-06, "do not waste the coffee"; REPLACES the stop with
  END_NO_WATER for those): `ExtractionController::pause()` in PREINFUSION / RUNNING: the pump off, the VALVE AS IT WAS, state and phase
  kept (`paused()`, still `isActive()`, `hasNoWaterError()` true: the drop blinks, everything else refused as during an extraction), no
  journal line, the curve not recorded. The start button calls `resume()`: same phase, the pump again (regulation restarted), the times
  (`startedAt_`, `phaseStartedAt_`, the curve via `ExtractionJournal::skipCurve()`) shifted by the pause, so neither the duration nor
  `DURATION_MAX` count it; the next push ends it as usual. A pause nobody ends stops in ERROR_NO_WATER after `NO_WATER_PAUSE_MAX_MS`
  (5 min, review 2026-12-08: a paused extraction counts as activity, the standby never came). MANUAL and the warm up still stop in
  ERROR_NO_WATER. test_noflow, noWater() of test_machine. A regulated pump at level 0 by its own regulation (pressure over the
  setpoint / limit, choked puck) is not counted as no water (`waterMissing()`, review R2 2026-12-21): the 5 s restart when it runs
  again; `DURATION_MAX` still ends a shot that stays choked. test_regulated_pump_off.
- A push of the start button while the water after the stop is counted (`settlePending()`: STOP_SETTLE_MS 2 s, SCALE_SETTLE_MS 5 s
  weighed) starts NOTHING (review 2026-12-08): the journal line of the last extraction, its CAL and its learned delay come first.
- The writes at the start of an extraction (`saveSettingsNow()`, `ExtractionJournal::prepare()`: a pending line, the rest of the
  curve) are done BEFORE the pump starts (decided by the user; measured in the worst realistic case, `writesBeforeThePump()` of
  `test_machine`: 5 block operations, about 250 ms; 7 at most by the code); `ExtractionJournal::start()` writes nothing. The `s` list writes nothing (a learned delay
  that waits is listed from RAM). `BootLog` keeps the start in RAM, `StorageScheduler::run()` writes it `BOOT_LOG_WRITE_DELAY_MS` (30 s) later:
  the block 7 is not erased at each start of a brown-out loop. `SettingsStore::save()` = ONE `flashWrite()` of 3 ranges.
- Boiler on / off (asked by the user 2026-12-08, to leave the machine powered during the development): remote setting `boiler`
  (`Settings::boiler`, 1 = heats; first of the MACHINE list), stored apart at `BOILER_ADDRESS` 8186 (`BOILER_OFF` 0xB0 = off, blank =
  on; written with the remote area by `saveRemote()`, one block operation). Off: `MachineModes::heating()` is false (as in
  standby), kept through a restart; nothing on the screen of the machine. The page (`../web/journal_viewer.html`, also the app and the
  bridge) switches it with the button of the home page only, not listed in the Settings tab (asked 2026-12-19; so no switch for a browser on a serial port). Tests: `boilerOff()` of test_machine, test_remote_settings.
- Errors: no water (MANUAL, warm up, cooldown) makes the drop blink every 600 ms until a push of the start button (the only way to clear it); a probe fault (ONE faulty reading, latched until the
  reboot, asked by the user 2026-12-05; it was 3 in a row before) shows a white, larger "ERR" in place of the temperature (heater off).
- Relay problems (2026-11-21) are SOLVED and were a POWER SUPPLY issue, not a firmware bug: the screen + backlight on the 5 V of the Nano
  (USB) left the SSR inputs at 3.4 V (turn-on threshold about 3-3.5 V); with a dedicated 5 V supply for the screen, the sensors and the
  MAX31865 everything works (details in `docs/DOCUMENTATION.md`, Hardware). Do not look for a firmware cause for a relay that does not
  switch on. Two firmware ideas were tried and rejected: a "no pump under 70 degrees" safety (the user did not ask for it) and releasing
  the heater relay 500 ms at the pump start (made it worse). The pump never depends on the temperature (test `coldBoiler`).
- The start / stop button (A0 to GND, `PIN_START_BUTTON`; the `START_BUTTON` option was removed 2026-12-07): nothing running = keep (save)
  what was being set, select the volume again, start the extraction of the profile; something running = end it; no-water error = clear it;
  standby = wake only. A push held longer does nothing more: the long push that turned an AUTO extraction into MANUAL was removed
  2026-12-07 (asked by the user), manual extractions are the "Manual" and "Time" profiles. Where older notes below say otherwise, this one
  wins.
- The pump stops BEFORE the target volume: the volume is checked on every pass with the pulses not yet converted, and
  `volume + stopDelay x flow >= target` stops it (the water of the stop, 2-3 ml at 5 ml/s, fills the rest). `stopDelay` (seconds)
  is learned after every extraction that ends in the main phase (STOP_SETTLE_MS later: water that came / flow at the stop,
  gain 0.3), saved in the EEPROM after the loss (`SettingsStore::loadStopDelay`), and the final volume of the extraction (and
  its CAL) is brought up to date after the settle. Asked by the user (precision on the volume): do not remove the learning.
- Limits: `TEMPERATURE_MAX` is 150 because the user sets the steaming temperature (140-145 °C) by hand, and
  `DURATION_MAX` is 120 s. The user does NOT want other safety limits on `master` (no cap of the setpoint, no
  over-temperature cut-off): do not add them. A pull-down resistor on each relay input is advised in `docs/DOCUMENTATION.md` (hardware).
- Standby after 30 min without action: heater off, the welcome picture replaces the screen (this branch; nothing is
  drawn over it until the wake-up), the first action only wakes the
  machine, nothing is saved across a reboot.

## The machine (what the code cannot tell)
- Pump dimmer (2026-11-29): RobotDyn DimmerLink in I2C (0x50) through the HARDWARE I2C (SCI2, 100 kHz) on D1 = SDA (yellow) / D0 = SCL (blue),
  `src/platform/DimmerBus*` (since 2026-12-03, asked by the user; open drain forced after `Wire` begin, external 10 k pull-ups
  NEEDED; the pump runs on it, stated by the user 2026-12-19), VCC 5 V. In UART it hung when asked something
  while the pump ran (S test: 12 s; N test without frames: 60 s held); in the earlier software I2C it held 60 s at 1 and at 20 reads/s. Powered up without
  the mains on its L / N it answers 0 Hz until a reset (register 0x01 = 1): no relay before its L, the pump SSR is between OUT and the
  pump. `drivers/PumpDimmer`: ONE bus transaction per pass, reads twice (a read answers the register asked before), level written then
  read back, frequency / level checked every second, SILENT after 3 s and 3 failures = pump stopped, extraction error END_DIMMER. The
  letter `d` of the serial console prints its state. Levels: set per phase in `docs/profiles/*.json` (the only place; run `tools/profile_to_header.py` after a change),
  100 % otherwise, the flow limit in RUNNING. Tool `tools/dimmer_i2c_d0d1.cpp` (I, S, F, R). Docs: "The pump dimmer" in
  docs/DOCUMENTATION.md; test `test/test_pump_dimmer.cpp` (the stub module of ArduinoStubs.cpp).
- Ascaso Steel Uno Pro. The PT100 is screwed on the OUTSIDE of the boiler body (thermal paste), not in the water:
  the boiler answers with a delay of 10 s or more, which matters for the regulation of the boiler, and pre-infusion
  changes the disturbance. The probe reads about 5 °C above the water at the grouphead (`TEMPERATURE_OFFSET`); the
  user measures the grouphead water himself to adjust it.
- Flow sensors: In = the flow of the pump; Out = water returning through the OPV
  valve (an uncontrolled overpressure valve). Cup volume = In - Out - loss: about 24 ml stay in the puck and 5-6 ml
  leave at the backflush when the valve opens (`DEFAULT_LOSS_ML`, 50 ml since 2026-11-24: with a 40 ml pre-infusion the journal showed 37 to 53 ml and the loss was capped at
  60; `LOSS_MAX_ML` is now 200 and `CALIBRATION_GAIN` 0.75). Pre-infusion is controlled by volume.
- The heater feedforward uses the flow In - Out (`ExtractionController::inflowMlPerSec()`, since 2026-11-24, asked by the user after an
  overshoot of the temperature on a long extraction): the water that goes back through the OPV is not heated. On the journal entry
  #5 of the R4, 67 ml of 172 ml went back, 39 %, so In alone gave about 430 W too much for 46 s. This assumes that the OPV sends the
  water back BEFORE the boiler; NOT confirmed by a temperature log yet (to do: record the probe temperature and the heater power
  on a long extraction). If the overshoot stays, the other cause is the heat stored in the boiler body (the probe is outside).
- Out flow sensor (2026-11-19): it was wired in series with the In one, calibrated against it (10 sequences of 100 ml, the
  sixth left out: `FLOW_K_FACTOR_OUT` 74.18, report and raw data in `docs/DOCUMENTATION.md` and `docs/calibration/`) and is READ
  (pin A2; the options `FLOW_OUT_SENSOR`, with an estimated Out volume, and `FLOW_SIMULATOR` were removed on 2026-11-21 at the user's request; `FLOW_OUT_SENSOR` came back on 2026-11-26, the sensor having melted, see below). The pump and the valve relays were then wired too (the pump and the valve are always driven: there is no option to leave them off). On 2026-11-19 the pins were changed so that the same wiring works on the Nano R3 and R4 (the R4 flow inputs need an external interrupt): pump D4, valve A3, flow In A1, flow Out A2 (see Config.h; the user went through a few combinations that day, this is the last one).
- Above about 120-130 °C the water turns to steam: another system (why `pid-tuning` cuts the heater at 110 °C). No
  software safety replaces an independent thermal fuse. Typical water inlet 22-24 °C (32 °C in summer).

## Regulation of the boiler (2026-12-14)
- The PID was REMOVED (asked by the user: no setting to go back; the way back is to flash d5ac209). `boiler/BoilerControl` = `FirmwareControl` of
  `tools/mpc/control.py`, gains in `boiler/BoilerModel.h`: GENERATED by `tools/mpc/export_firmware.py` with the traces of `test/reference`,
  never edit them by hand. After a new identification: `plants.py`, then the script, then the host tests.
- The observer gets the time the relay was really on and never stops while the probe is valid (standby, boiler off, cooldown): do not
  skip `heater_.update()` in a new state, pass `heatAllowed` false. A state where water goes through the boiler must give its flow.
- `control/WaterEnd.h`: no more heat for the water 6 s before its end (approved by the user). Not for the flush. The warm up is cut 3 s before its end
  (`WARM_END_S`, asked by the user 2026-12-14; REPLACES "nor the warm up").
- The error of the observer goes to the heat taken by the water while it runs, not to the unknown power d, and is learned at 0.4 times the speed from
  10 ml until 90 s after the water (asked by the user 2026-12-14, against the overshoot after a blank shot and a warm up). In a cooldown d takes it as before:
  a new state with water must say whether it is one (`cooldown` of `heater_.update()`). `FirmwareControl(share=False)` = the firmware 4fe860d.
- `HEATER_OVERHEAT_C` (10 C over the setpoint: relay off, no message) and the full power rule of the steaming mode were approved by the user.
- Identified with the hood OPEN and near 90 C only. Tried on the machine since 2026-12-14 (records #205 to #214 in `tools/mpc`: heat-up, blank shots, first coffee); other setpoints and the steaming mode are not recorded.

## `pid-tuning` branch
- Goal: tune Kp, Ki, Kd and the feedforward gain from serial telemetry (CSV, 115200 baud) plotted on the PC
  (`tools/plot_log.py`), without display, encoder, EEPROM settings or extraction phases. Nothing heats until
  `set <temperature>` is sent. Setpoint is the probe's (no offset), limited to 105 °C, heater cut above 110 °C.
- Run no heating or extraction test unless the user is present. Not rebased on `master` for now (the user cancelled it):
  do it only if asked.

## Tried and dropped
- Merging `drawVolume` and `drawDuration`: tried on a branch, deleted (did not fit: 30792 B at that time).
- Measuring the inlet water temperature at power-up (cold boiler = ambient): abandoned by the user.
- `-fno-jump-tables`, `-ffunction-sections`, `-Wl,--gc-sections`: no gain (see Build).
- The phase table (one table row per phase) was tried on a branch, saved about 400 B and was merged into `master`
  on 2026-11-17; the user found it harder to read at first.

## Steaming mode: heater, cooldown, timeout (2026-11-26; the refill became a cooldown on 2026-12-04)
- Measured on the boiler: frothing drops the temperature 12-20 C and the 1100 W heater is the limit; the pump during the steam makes
  it worse (cold water). So no pump "steam assist"; instead full power more than `STEAM_FULL_POWER_BELOW` (1 C) under the setpoint
  (the ~5 C overshoot after it was accepted by the user).
- `src/boiler/BoilerCooldown.{h,cpp}` (pure logic, `test_boiler_cooldown`; asked by the user 2026-12-04, it REPLACED `BoilerRefill`, which
  refilled with the valve closed until the OPV sent the water back): leaving the mode (switch opened) opens the valve and pulses the pump
  (`ExtractionController::setCooldownPump(valveOpen, pumpOn)`: water through the boiler and out of the grouphead, like the flush) until
  the probe is at most `COOLDOWN_DONE_MARGIN` over the brewing setpoint. Pulses (the first one `COOLDOWN_FIRST_PULSE_MS` = 10 s, asked by the user, then `COOLDOWN_PULSE_MS` / `_REST_MS`) because the PT100 is
  outside the boiler and lags: measured on the `pid-tuning` data (`tuning/data/*.csv`, 14 runs of 100 ml, valve open, heater ON): 7.5 s of dead time, then it falls on for 8-11 s after the pump stops (+4.4 C per 100 ml); so the end is judged on the probe minus `COOLDOWN_LAG_DEG_PER_ML` x the ml of the last `COOLDOWN_LAG_MS` (0.07: a guess, heater off here). The thermal mass of the boiler is NOT known (energy balance 0.35-1 kJ/K, a fit 2.7-3.7 kJ/K: both poor): the volume needed for 135 -> 98 C could be 50 to 300 ml. A trace line a second (`Cooldown probe ...`) is printed to tune it on the machine. Last step (asked by the user 2026-12-04): once the probe is right, `COOLDOWN_RINSE_MS` = 20 s (10 before 2026-12-05, asked by the user) with the pump on and the valve CLOSED (`valveOpen()` false: water out through the OPV and the Out sensor, to cool that circuit), then the cooldown is over; it needs no probe and also follows a short steaming. Limits: `COOLDOWN_MAX_ML` 300, `_MAX_MS` 140 s, no probe, no water (checked in EVERY pulse: then `ExtractionController::setNoWaterError()`, the
  drop blinks as after an extraction). Screen (asked by the user 2026-12-04): the steaming screen stays with COOLDOWN in place of STEAM
  (`ScreenController::leaveSteaming(true)` / `endCooldown()`, `cooldown_`, `steamScreen()`; `drawSteamTag()`); encoder turns and double push
  ignored meanwhile. The letters O, D, N were added to FontTag from the Poppins-Bold.ttf of the cloud machine (a later version: a full
  regeneration changes a few other glyphs, so the 3 glyphs were spliced in and the others kept; `generate_fonts.py` lists them). The heater is OFF for the
  whole cooldown (asked by the user 2026-12-05: `heatAllowed` false in `HeaterController::update()`; the model goes on with the water that goes through). The start button stops it; no flash write meanwhile. The values are FIRST
  GUESSES that WORK on the machine (validated by the user 2026-12-04): do not retune them unasked. `STEAM_TIMEOUT_MINUTES` (5 since 2026-12-04, asked by the user; 10 before) leaves
  the mode THROUGH the cooldown too (asked by the user 2026-12-04).
- The local branch `steam-flow-test` (serial `s<n>` / `x`) is a measurement tool only: never merge or push it.
- 2026-11-26: the Out sensor melted (steam back through the OPV return). `FLOW_OUT_SENSOR` is commented out: A2 not read, and Out is
  ESTIMATED (`volume/OutEstimate.h`, 2026-11-28): 1.10 x (5.48 - flow In), 5.15 before 2026-12-02, in RUNNING without limit and MANUAL, 3 s after the phase
  starts; fitted on journal extraction #2 only (the user asked to use only that one). The host tests build with -DFLOW_OUT_SENSOR
  (their made up flows), `test_out_estimate` without it. Planned: a Digmesa Nano Brass Ø1.2 (no divider, ~31 pulses/ml) at the boiler inlet, behind a check
  valve, measuring In − Out directly: the firmware will then use it as the net flow.
- 2026-12-02: the Digmesa Nano Brass Ø1.2 was tested on the board (pulses counted on A2): it works. It does NOT measure the flow
  in the reverse direction (told by the user): it gives NO pulse, so no interrupt, when the flow is reversed. Water going
  backwards is not seen and cannot be subtracted by the firmware.
- 2026-12-02, both sensors weighed (`tools/flow_calibration.cpp`, env `flow_calibration`): `FLOW_K_FACTOR_IN` 11.81 (was 12.56),
  `FLOW_K_FACTOR_OUT` 69.75 (same ratio as before), Digmesa 30.68 pulses/ml. Volumes recorded before that date (journal,
  CSV, figures in this file) are in the old ml (x 1.064 for the new ones). The loss has to be learned again (CAL).
- 2026-12-02, later: the user put the Digmesa on A2 just before the OPV valve as the Out sensor: `FLOW_OUT_SENSOR` is ON again,
  `FLOW_K_FACTOR_OUT` 30.68, the Out estimate is not used (this replaces the plan of a sensor at the boiler inlet). Rated 100 C:
  steam through the OPV return melted the previous Out sensor.

## Flow limit of the main extraction
- `src/pump/PumpController.{h,cpp}` (2026-12-14): HOW the pump is driven; `ExtractionController` (member `pump_`) decides WHAT: phases,
  setpoints and transitions, who may use the pump. It owns the SSR, the valve and their order, the overpressure lock, the regulation
  (grid of steps, flow / pressure / constant flow); it knows nothing of `ShotProfile` nor `ExtractionState`. Test `test_pump_controller`.
- `src/pump/FlowLimit.{h,cpp}`: during RUNNING only (not the pre-infusion, not MANUAL), the level of the pump dimmer. Since
  2026-11-29 (the dimmer replaced the 20 ms slots of the SSR): the flow In is MEASURED over each window of 1 s, and the level is
  corrected by `FLOW_LIMIT_GAIN` % per ml/s of difference with the limit (an integral correction), from `FLOW_LIMIT_START_LEVEL` 60 %,
  kept between `FLOW_LIMIT_MIN_LEVEL` 42 % (measured 2026-12-08, `docs/calibration/pump_level_2026-12-08.txt`) and 100 % (a ceiling: a flow under the limit lets it climb to 100 %). No pressure sensor.
  The three values are first guesses, to tune on the machine (the level where the pump starts to pump is not measured yet).
- Setting `flowLimit` (tenths of ml/s, 0 = off, 0.5 to 8.0), EEPROM 20-21 (no new magic: blank = off). Menu: AUTO only, after PRE,
  tag "LIMIT", value "2:5 ml/s" in the volume field, steps of 0.1 ml/s. Always built (the option FLOW_LIMIT of the test branch was
  removed on 2026-11-24, the user asked).
- The "/" of "ml/s" is the glyph '6' of `FontUnit` (generated by `tools/generate_fonts.py`).
- Host tests: `test/test_flow_limit.cpp` (simulated pump with a dead level, its strength changes during the run) and
  `test/test_flow_limit_learning.cpp`. The default is 0 (no limit), `DEFAULT_FLOW_LIMIT_TENTHS`.
- **REMINDER (pense-bete, the user may change this later):** while a flow limit applies, the stop delay (STOP_DELAY_*) is NOT learned
  (`ExtractionController::finish()`). Reasons: the flow read at the stop is noisy with a lowered pump, and the water that
  comes after a stop is probably partly a fixed volume, so a delay in seconds does not carry over from the limited flow to the full
  flow. Options for later: a second learned delay for the limited mode (another EEPROM value), or a stop by a fixed volume.
