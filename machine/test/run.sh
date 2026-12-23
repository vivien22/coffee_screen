#!/bin/sh
# Host tests of the logic (no Arduino needed): ./test/run.sh
#   ./test/run.sh test_encoder test_heater   only the tests named (without .cpp)
#   JOBS=4 ./test/run.sh                     at most 4 tests built at the same time (default: one per processor thread)
# The sources are copied to a build folder. Two flavours:
#   test_*.cpp      the flow sensor is replaced by test/mock/FlowSensor.h (values set by the test)
#   test_sim_*.cpp  the flow sensor is replaced by test/mock/FlowSimulator.h: the simulated water follows the pump relay
set -e
cd "$(dirname "$0")/.."
B=${TMPDIR:-/tmp}/coffee_screen_test
rm -rf "$B" && mkdir -p "$B/mock" "$B/real"
for d in mock real; do
  cp -r src "$B/$d/src"
  cp test/stubs/EEPROM.h "$B/$d/"
done
cp test/mock/FlowSensor.h "$B/mock/src/hw/drivers/FlowSensor.h"
cp test/mock/FlowSimulator.h "$B/real/src/hw/drivers/FlowSensor.h"
status=0
# two steps, each in parallel: the sources of the firmware are built into objects, then each test is built, linked and run;
# one job per processor thread, or JOBS=n ./test/run.sh (JOBS=1: one after the other)
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
names=""; seen=""; running=0
# with ccache (if it is installed), what did not change since the last run is not built again: it compares the contents of the
# source, of every header it includes and the options. The sources were copied a moment ago: their dates say nothing
CXX=g++
if command -v ccache >/dev/null 2>&1; then
  CXX="ccache g++"
  export CCACHE_SLOPPINESS=${CCACHE_SLOPPINESS:-include_file_mtime,include_file_ctime}
fi
# No test and no tool opens the classes by redefining the keywords private or protected: a test reaches the firmware through what is
# seen from outside, a public accessor, or the named test access of a class (test/README.md)
if grep -rnE '#[[:space:]]*define[[:space:]]+(private|protected)' src test tools; then
  echo "FAIL: the keywords private / protected are redefined (lines above): use a helper and a <Class>TestAccess, see test/README.md"
  exit 1
fi
# src/common/model/Profiles.h is generated from docs/profiles/*.json: it must be up to date (skipped if python3 is not usable)
if python3 -c "import sys" >/dev/null 2>&1; then
  if python3 tools/profile_to_header.py docs/profiles/current_auto.json docs/profiles/adaptive.json docs/profiles/manual.json docs/profiles/time.json docs/profiles/constant_flow.json docs/profiles/bloom.json docs/profiles/flat_6_bar.json | cmp -s - src/common/model/Profiles.h; then
    echo "profiles: Profiles.h is up to date"
  else
    echo "FAIL: src/common/model/Profiles.h is not what tools/profile_to_header.py makes from docs/profiles (run it, see its header)"
    exit 1
  fi
fi
for t in test/test_*.cpp; do
  n=$(basename "$t" .cpp)
  if [ $# -gt 0 ]; then case " $* " in *" $n "*) ;; *) continue;; esac; fi
  case "$n" in test_sim_*) d=real;; *) d=mock;; esac
  # no fade of the backlight at a big change of the screen (steaming, standby): the new screen is drawn at once; test_backlight has its own
  EXTRA="-DBACKLIGHT_FADE_OUT_MS=0UL -DBACKLIGHT_FADE_IN_MS=0UL"
  case "$n" in test_backlight) EXTRA="-DROLL_VOLUME_MS=0UL -DROLL_DURATION_MS=0UL -DFADE_OUT_MS=0UL -DFADE_IN_MS=0UL";; esac
  # the pressure transducer is fitted in the tests (its windows come from the stub queue of ArduinoStubs.cpp)
  EXTRA="$EXTRA -DPRESSURE_SENSOR"
  # the menu of a machine without the transducer
  case "$n" in test_profile_menu) EXTRA="-DNO_PRESSURE_SENSOR";; esac
  # the tests of the logic of the screen look at what is drawn after each update(): no rolling digits and no fades there (test_roll and test_fade have them)
  case "$n" in test_flush|test_pre|test_machine) EXTRA="$EXTRA -DROLL_VOLUME_MS=0UL -DROLL_DURATION_MS=0UL -DFADE_OUT_MS=0UL -DFADE_IN_MS=0UL";; esac
  # the volume does not roll in the machine (ROLL_VOLUME_MS is 0 in Config.h); test_roll tests the roll of its digits all the same
  case "$n" in test_roll) EXTRA="$EXTRA -DROLL_VOLUME_MS=160UL";; esac
  # the tests that follow the cup volume number by number were written for a loss of 30 ml: the default of the machine is free to change
  case "$n" in test_volume|test_pre|test_manual|test_sim_flow) EXTRA="$EXTRA -DDEFAULT_LOSS_ML=30.0f";; esac
  # the curve stops with the extraction in the tests, which read it at once; test_journal_tail has the curve that goes on
  case "$n" in test_journal_tail) EXTRA="$EXTRA -DJOURNAL_CURVE_TAIL=1";; *) EXTRA="$EXTRA -DJOURNAL_CURVE_TAIL=0";; esac
  # the three tests that draw thousands of screens are built with the optimiser: they run 4 to 5 s without it, and every other test
  # under 1 s, so that they alone decide how long the whole run lasts
  case "$n" in test_fade_random|test_fade_machine|test_compact) EXTRA="$EXTRA -O2";; esac
  # sources linked with the test (the test provides the stubs of what it does not link)
  C="$B/$d/src/core/control/ExtractionController.cpp $B/$d/src/core/pump/FlowLimit.cpp $B/$d/src/core/boiler/BoilerCooldown.cpp $B/$d/src/core/volume/StopDelay.cpp $B/$d/src/core/volume/FlowVolume.cpp $B/$d/src/core/volume/Scale.cpp $B/$d/src/core/volume/ScaleVolume.cpp $B/$d/src/core/volume/CupCounter.cpp $B/$d/src/common/model/ShotProfile.cpp $B/$d/src/core/pump/PressureControl.cpp $B/$d/src/core/pump/PressureCalibration.cpp $B/$d/src/core/pump/PumpController.cpp $B/$d/src/hw/platform/FormatFixed.cpp"
  case "$n" in
    test_remote_settings) C="$B/$d/src/hw/platform/ConsoleOut.cpp $B/$d/src/console/RemoteSettings.cpp $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/common/model/ShotProfile.cpp";;
    test_puck_resistance) C="$C $B/$d/src/user/ui/ParameterEditor.cpp";;
    test_loss_calibration) C="";;   # (header only: volume/LossCalibration.h)
    test_first_drop) C="$C $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_flow_recorder) C="$B/$d/src/core/control/FlowRecorder.cpp";;
    test_pressure_control) C="$B/$d/src/core/pump/PressureControl.cpp";;
    test_pump_controller) C="$B/$d/src/core/pump/PumpController.cpp $B/$d/src/core/pump/FlowLimit.cpp $B/$d/src/core/pump/PressureControl.cpp";;
    test_pressure_filter) C="$B/$d/src/hw/drivers/PressureFilter.cpp";;
    test_pressure_sensor) C="$B/$d/src/hw/drivers/PressureSensor.cpp $B/$d/src/hw/drivers/PressureFilter.cpp";;
    test_flush|test_pre) C="$C $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/user/display/ScreenController.cpp $B/$d/src/user/display/ProfileScreen.cpp $B/$d/src/user/display/ProgressRing.cpp $B/$d/src/user/display/PressureGraph.cpp $B/$d/src/user/ui/ParameterEditor.cpp $B/$d/src/user/ui/ParameterPanel.cpp $B/$d/src/user/display/DigitRoll.cpp $B/$d/src/user/display/BacklightFade.cpp";;
    test_profile_menu) C="$B/$d/src/common/model/ShotProfile.cpp";;
    test_profile_slots) C="$B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/common/model/ShotProfile.cpp";;
    test_anticipation) C="$C $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_flash_map) C="$B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/core/storage/Journal.cpp $B/$d/src/core/storage/BootLog.cpp $B/$d/src/hw/platform/ConsoleOut.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/common/model/ShotProfile.cpp";;
    test_flash|test_flash_image) C="$B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_journal_tail) C="$B/$d/src/core/control/ExtractionJournal.cpp $B/$d/src/core/control/FlowRecorder.cpp $B/$d/src/core/storage/Journal.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_journal|test_journal_migration) C="$B/$d/src/core/storage/Journal.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_temperature) C="$B/$d/src/hw/drivers/TemperatureSensor.cpp";;
    test_encoder) C="$B/$d/src/hw/drivers/CJMCU111.cpp";;
    test_water_level) C="$B/$d/src/hw/drivers/WaterLevel.cpp";;
    test_pump_dimmer) C="$B/$d/src/hw/drivers/PumpDimmer.cpp";;
    test_heater) C="$B/$d/src/core/boiler/HeaterController.cpp $B/$d/src/core/boiler/BoilerControl.cpp";;
    test_boiler_control|test_boiler_control_delay) C="";;   # (they include the source: one model each)
    test_display|test_welcome|test_text|test_arc) C="$B/$d/src/user/display/Display.cpp $B/$d/src/user/display/DisplayText.cpp $B/$d/src/user/display/DisplayIcons.cpp $B/$d/src/user/display/DisplayArc.cpp $B/$d/src/user/display/DisplayGraph.cpp";;
    test_roll|test_fade|test_fade_random|test_fade_machine|test_backlight|test_steam_dot|test_compact|test_arc_progress|test_settings_ring) C="$B/$d/src/user/display/Display.cpp $B/$d/src/user/display/DisplayText.cpp $B/$d/src/user/display/DisplayIcons.cpp $B/$d/src/user/display/DisplayArc.cpp $B/$d/src/user/display/DisplayGraph.cpp $B/$d/src/user/display/ScreenController.cpp $B/$d/src/user/display/ProfileScreen.cpp $B/$d/src/user/display/ProgressRing.cpp $B/$d/src/user/display/PressureGraph.cpp $B/$d/src/user/ui/ParameterEditor.cpp $B/$d/src/user/ui/ParameterPanel.cpp $B/$d/src/user/display/DigitRoll.cpp $B/$d/src/user/display/BacklightFade.cpp $B/$d/src/common/model/ShotProfile.cpp $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_fade_feed) C="$B/$d/src/user/ui/UserInterface.cpp $B/$d/src/user/ui/ScreenFeed.cpp $B/$d/src/user/ui/UserInput.cpp $B/$d/src/hw/drivers/CJMCU111.cpp $B/$d/src/hw/drivers/PushButton.cpp $B/$d/src/hw/drivers/SteamSwitch.cpp $B/$d/src/user/display/Display.cpp $B/$d/src/user/display/DisplayText.cpp $B/$d/src/user/display/DisplayIcons.cpp $B/$d/src/user/display/DisplayArc.cpp $B/$d/src/user/display/DisplayGraph.cpp $B/$d/src/user/display/ScreenController.cpp $B/$d/src/user/display/ProfileScreen.cpp $B/$d/src/user/display/ProgressRing.cpp $B/$d/src/user/display/PressureGraph.cpp $B/$d/src/user/ui/ParameterEditor.cpp $B/$d/src/user/ui/ParameterPanel.cpp $B/$d/src/user/display/DigitRoll.cpp $B/$d/src/user/display/BacklightFade.cpp $B/$d/src/common/model/ShotProfile.cpp $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/hw/platform/Perf.cpp";;
    test_machine) C="$C $B/$d/src/core/control/PastCoffees.cpp $B/$d/src/core/control/FlowRecorder.cpp $B/$d/src/core/storage/Journal.cpp $B/$d/src/common/model/Settings.cpp $B/$d/src/core/storage/SettingsStore.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/user/display/ScreenController.cpp $B/$d/src/user/display/ProfileScreen.cpp $B/$d/src/user/display/ProgressRing.cpp $B/$d/src/user/display/PressureGraph.cpp $B/$d/src/user/ui/ParameterEditor.cpp $B/$d/src/user/ui/ParameterPanel.cpp $B/$d/src/user/display/DigitRoll.cpp $B/$d/src/user/display/BacklightFade.cpp $B/$d/src/app/CoffeeMachine.cpp $B/$d/src/core/control/MachineControl.cpp $B/$d/src/user/ui/UserInterface.cpp $B/$d/src/user/ui/ScreenFeed.cpp $B/$d/src/user/ui/UserInput.cpp $B/$d/src/core/control/ShotLearning.cpp $B/$d/src/core/control/MachineModes.cpp $B/$d/src/core/storage/StorageScheduler.cpp $B/$d/src/hw/drivers/PumpDimmer.cpp $B/$d/src/hw/drivers/WaterLevel.cpp $B/$d/src/hw/drivers/PressureSensor.cpp $B/$d/src/hw/drivers/PressureFilter.cpp $B/$d/src/core/control/ExtractionJournal.cpp $B/$d/src/hw/drivers/PushButton.cpp $B/$d/src/hw/drivers/SteamSwitch.cpp $B/$d/src/core/boiler/HeaterController.cpp $B/$d/src/core/boiler/BoilerControl.cpp $B/$d/src/hw/drivers/TemperatureSensor.cpp $B/$d/src/hw/drivers/CJMCU111.cpp $B/$d/src/console/SerialConsole.cpp $B/$d/src/console/ConsoleCommands.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/core/storage/JournalFormat.cpp $B/$d/src/console/RemoteSettings.cpp $B/$d/src/core/storage/BootLog.cpp $B/$d/src/hw/platform/ConsoleOut.cpp";;
    test_serial_console) C="$B/$d/src/hw/platform/ConsoleOut.cpp $B/$d/src/core/storage/Journal.cpp $B/$d/src/core/storage/Flash.cpp $B/$d/src/core/storage/JournalFormat.cpp $B/$d/src/console/SerialConsole.cpp $B/$d/src/hw/platform/Perf.cpp $B/$d/src/common/model/ShotProfile.cpp";;
  esac
  # the objects of this test: a source is built ONCE for a flavour and a set of options, and shared by every test that has both
  # (the object sits beside its source in the build folder, the flavour and the options in its name)
  key=$d$(printf '%s' "$EXTRA" | cksum); key=${key%% *}
  O=""
  for s in test/stubs/ArduinoStubs.cpp $C; do
    case "$s" in test/stubs/*) o="$B/ArduinoStubs.$key.o";; *) o="${s%.cpp}.$key.o";; esac
    O="$O $o"
    case " $seen " in *" $o "*) continue;; esac
    seen="$seen $o"
    $CXX -std=c++11 -w $EXTRA -I"$B/$d" -Itest/stubs -c "$s" -o "$o" 2>"$o.log" &
    running=$((running + 1))
    if [ $running -ge "$JOBS" ]; then wait; running=0; fi
  done
  # kept for the second step, once every object is built
  eval "objs_$n=\$O; d_$n=\$d; extra_$n=\$EXTRA"
  names="$names $n"
done
wait

# one test = one background job (build of the test itself, link, run), its output kept in a file: the tests are shown in order at the end
running=0
for n in $names; do
  eval "O=\$objs_$n; d=\$d_$n; EXTRA=\$extra_$n"
  (
    rc=0
    missing=""
    for o in $O; do [ -f "$o" ] || { missing=$o; break; }; done
    if [ -n "$missing" ]; then
      # a source of the firmware does not build: its own errors
      echo "$n: BUILD FAILED"; head -5 "$missing.log"; rc=1
    elif $CXX -std=c++11 -w $EXTRA -I"$B/$d" -Itest/stubs -c "test/$n.cpp" -o "$B/$n.o" 2>"$B/$n.log" &&
         g++ "$B/$n.o" $O -o "$B/$n" 2>>"$B/$n.log"; then
      # the images of the old layout it writes are converted by the tool, then it reads what came out
      set --   # (the arguments of the test)
      if [ "$n" = test_journal_migration ] && python3 -c "import sys" >/dev/null 2>&1; then
        mkdir -p "$B/images" && "$B/$n" --old "$B/images"
        for old in "$B"/images/*.old "$B/images/full.new"; do
          name=$(basename "$old" .old); [ "$name" = full.new ] && name=again
          python3 tools/mapping/journal_migrate.py "$old" "$B/images/$name.new" >"$B/images/$name.txt" 2>&1 || true   # (some are to be refused)
        done
        set -- "$B/images"
      fi
      # the status of the test itself (not the one of "tail"): a failing test fails the script
      out=$("$B/$n" "$@") || rc=$?   # (set -e: a failing test must not stop the job before its status is written)
      printf "%s: %s\n" "$n" "$(printf '%s\n' "$out" | tail -3)"
      # docs/flash_map.html is generated from that test: it must be the map of this firmware
      if [ "$n" = test_flash_map ] && [ $rc -eq 0 ]; then
        "$B/$n" --page tools/mapping/flash_map_template.html | tr -d '\r' >"$B/flash_map.html"
        if tr -d '\r' <docs/flash_map.html | cmp -s - "$B/flash_map.html"; then
          echo "flash map: docs/flash_map.html is up to date"
        else
          echo "FAIL: docs/flash_map.html is not the map of this firmware: run ./tools/mapping/flash_map.sh and commit the page"
          rc=1
        fi
      fi
    else
      echo "$n: BUILD FAILED"; head -5 "$B/$n.log"; rc=1
    fi
    echo $rc >"$B/$n.rc"
  ) >"$B/$n.out" 2>&1 &
  running=$((running + 1))
  if [ $running -ge "$JOBS" ]; then wait; running=0; fi
done
wait
outs=""
for n in $names; do
  outs="$outs $B/$n.out"
  rc=1; [ -f "$B/$n.rc" ] && read rc <"$B/$n.rc"
  [ "$rc" = 0 ] || status=1
done
[ -z "$outs" ] || cat $outs
exit $status
