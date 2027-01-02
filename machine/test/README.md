# Tests

Where the tests stand in the firmware (the layers, the snapshot they read, the order of a pass they check):
[`../docs/ARCHITECTURE.md`](../docs/ARCHITECTURE.md).

Host tests of the logic (state machine, settings, screen controller), no Arduino needed:

    ./test/run.sh

`test/stubs` replaces the Arduino libraries, `test/mock/FlowSensor.h` replaces the flow sensor
(values set by the tests). `test_sim_*` tests use `test/mock/FlowSimulator.h` (the simulated water follows the pump relay).
`test_flow_sensor` includes the real driver; the interrupts themselves (`src/hw/platform/PinInterrupts.cpp`) are built as they are.
`test_sim_flow_clock` moves the clock inside the passes: the time of the volumes must reach the flow limit as the sensor gave it.

All the tests share `test/stubs/ArduinoStubs.cpp` (the clock `t`, the pins `pins[]`, `Serial`, `SPI`, `EEPROM`)
and `test/stubs/TestSupport.h` (`CHECK` and the count of failures): include `TestSupport.h`, `run.sh` links the
stubs.

`./test/run.sh test_machine test_heater` runs only the tests named.

Every test is run each time, but a program is built again only if something it was made from has changed: `reuse.awk` compares the contents of all
the files its compilation read, its options, the compiler and `run.sh` with those of the last run, and says what it takes from it.
`REUSE=no ./test/run.sh` builds everything. `reuse_test.sh` tries to deceive it, in a copy of `machine/` (1 min on Windows, also in the CI): to run after a change of `run.sh` or
`reuse.awk`. One run at a time for a worktree: a second one would mix its files with those of the first, and is refused.

`test_machine_r4.cpp` holds the scenarios that check a mechanism of the Nano R4 (one loop, its times, the blocks of its data flash):
they go with the R4 at the ESP32 port. What the machine must do on any board is in `test_machine.cpp`. `test_machine_delayed.cpp`
puts the control and the interface some passes apart, as two tasks will be: the usual sequences end the same, the hurried gestures that
do not are written there. `test_machine_samples.cpp` follows the samples of an extraction on the console,
`test_machine_events.cpp` the lines the machine says by itself (text, order, moment), `test_machine_boiler_trace.cpp` the trace of the boiler and its replay, `test_machine_arc.cpp` the progress arc from the
start button to the end of its circle (`test_machine_arc_bare.cpp`: the same without the pressure transducer). `test_machine_gestures.cpp` makes the gestures of the console line `g` in every state,
`test_machine_switch.cpp` opens the ON/OFF switch of the ESP32,
`test_machine_scale.cpp` follows the scale slow / normal / fast of a coffee on the ring, `test_machine_clean.cpp` runs the cleaning program, `test_machine_descale.cpp` the descaling one, `test_machine_blind.cpp` both without the pressure transducer, `test_machine_probe.cpp` makes the probe of the boiler fail, leaves it without a reading, or makes its chip lose its configuration (`test/stubs/FakeMax31865.h`), `test_machine_flush.cpp` follows the water of a flush on the screen, `test_machine_reset.cpp` holds the select button until the profile has its defaults. They start with `test/stubs/MachineRig.h`: the machine, a screen that logs what is drawn, the helpers.

`test_profile_json.cpp` reads the JSON profiles as the ESP32 will (`src/common/model/ProfileReader.h`, not used by the Nano R4): each file of
`docs/profiles` gives the profile of `Profiles.h`, both sides of the limits, the slots, and texts made to break it. `run.sh` builds it with the
address and undefined behaviour sanitizers when the compiler has them (the CI); MinGW has only the second, so each text also ends at a memory page
that cannot be read. Then `profile_json_compare.py` (needs `python3`) gives some 28000 profiles to this reader and to
`tools/profile_to_header.py`, those of `web/test_profile_editor.js` included (needs `node`): both must take the same ones and make the same
profile of them. `GAGGIMATE=<a clone of the GaggiMate repository> ./test/run.sh test_profile_json` adds the profiles of a GaggiMate. A new
rule of the converter goes into `ProfileReader.cpp` too: this comparison fails until it does.

`test_xiao_*.cpp` test what is of the ESP32-S3 only, without its hardware. `test_xiao_flash.cpp` is the storage: the journal and the settings over a false
NVS and LittleFS (`stubs/FakeFlash.h`) that refuse a write or lose the power at any of their operations. `test_xiao_curves.cpp` is the curves, a file each: the same passes given to
the recorder of the R4 and to the one of the ESP32 must give the same points; then it hands real files to `web/test_curve_file.js`, the reader of the journal page (needs `node`). `test_machine_curves.cpp` is the
whole machine with them, also when the web server is using the files (`FileLock.h`). `test_xiao_profiles.cpp` is the profiles kept in files over
the same flash: damaged files, a change cut at every operation, the slots and the names of the journal, the way from the web server. `test_machine_profiles.cpp` is when the
machine takes a change (never under a coffee, a setting or a result), and what the screen and the settings show after it. `test_xiao_spi.cpp` is the SPI bus of the screen and of the probe:
the real drawing code and the real `TemperatureSensor` over a false mutex, with a clock in microseconds. It is the only one built with `SPI_BUS_SHARED`: in the others the lock is empty, as on the Nano R4.

`test_link_routes.cpp` reads `WebXiao.cpp` as text: each route has its rule (reads, action, password). The other `test_link_*.cpp` test the pure logic of `src/link` (the scale and the network held by the ESP32), and `test_machine_link.cpp` the whole machine with a
false `MachineLink`. `src/link` includes headers of the bridge: `run.sh` copies them beside. The Bluetooth, the Wi-Fi and the web server themselves (the `*Xiao.cpp`)
are not tested on the PC, only built.

## How a test reaches the firmware

No test redefines the keywords `private` or `protected` (`run.sh` refuses it): what a test may touch is explicit, small and named.
For each thing a test reads or does, in this order of preference:

1. **From outside.** The hardware is global in the stubs: `pins[]`, the clock `t`, `Serial.in` / `Serial.out`, `EEPROM.mem`,
   `stubDimmer`, the pressure windows (`stubPressureWindows`), the pixels of the stub screen (`frameBuffer`), the interrupt of a pin
   (`stubInterrupt(pin)`, the routine `attachInterrupt()` was given), the mock flow sensor of a machine (`mockFlowSensorOf(machine)`,
   `test/mock/FlowSensor.h`). The machine publishes `snapshot()`: the state at the END of the last pass (a test that needs the state
   right after a request it made must not read a stale one). "The pump is on" is a pin, a console command is `Serial.in`.
2. **A public `const` accessor** of the class, when the firmware could ask the same question (`HeaterController::setpoint()`). None is
   added only to make a test compile.
3. **The test access of the class**, when the test needs the inside (the state of a filter, a rare branch forced, a private step called
   alone): the class declares `friend struct <Class>TestAccess;` (a forward declaration: nothing in the firmware) and the struct is
   defined in `test/stubs/` (`MachineTestAccess.h` for the machine and its modules, `ScreenControllerTestAccess.h`,
   `HeaterControllerTestAccess.h`, `BoilerControlTestAccess.h`) or at the top of the only test that uses it (`CJMCU111TestAccess` in
   `test_encoder.cpp`). One small function per thing reached, with a comment that says why the public interface is not enough.

The bodies of the tests never name a `...TestAccess`: they call helpers (those of the whole machine are in `test/stubs/MachineRig.h`: `extractionOf(m)`,
`flowOf(m)`, `settings(m)`, `pressStart(m)`, `look(m)`...; under each struct in `test/stubs/`), and the helper decides how. When a
value becomes visible from outside, only its helper changes.

The gestures of `test_machine.cpp` (`pressStart(m)`, `pushSelect(m, ...)`, `turnActive(m, ...)`...) call what the gesture does,
through the test access of the interface, and not the pins: a real gesture is a sequence of levels over several passes (debounce,
double push window), and most scenarios count their passes and their milliseconds. The tests of the gestures themselves drive the
pins (`pushButton(m)`, `selectFor(m, ...)`, `encTurn(m, ...)`).
