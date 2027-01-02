#!/bin/sh
# Host tests of the logic (no Arduino needed): ./test/run.sh
#   ./test/run.sh test_encoder test_heater   only the tests named (without .cpp)
#   JOBS=4 ./test/run.sh                     at most 4 tests built at the same time (default: one per processor thread)
#   REUSE=no ./test/run.sh                   everything is built again (by default a program that nothing changed is not: test/reuse.awk). Every test is run in any case
# The sources are copied to a build folder. Two flavours:
#   test_*.cpp      the flow sensor is replaced by test/mock/FlowSensor.h (values set by the test)
#   test_sim_*.cpp  the flow sensor is replaced by test/mock/FlowSimulator.h: the simulated water follows the pump relay
set -e
cd "$(dirname "$0")/.."
SOURCES=$PWD
for n in "$@"; do
  [ -f "test/$n.cpp" ] || { echo "FAIL: there is no test test/$n.cpp"; exit 1; }
done
# a build folder per worktree (two of them may share $TMPDIR), the same from run to run; tools/check.sh makes the same name
TREE=$(pwd -P | cksum); TREE=${TREE%% *}
B=${TMPDIR:-/tmp}/coffee_screen_test_$TREE
# one run at a time in that folder: two would build from each other's copies, and the next run would take a program made of both for a good one.
# The file holds the process of the run; one left by a run that was killed is taken over
RUN=$$; LOCK=$B.run
mkdir -p "${TMPDIR:-/tmp}"
if ! (set -C; echo $RUN >"$LOCK") 2>/dev/null; then
  other=""; read -r other <"$LOCK" || true
  if [ -n "$other" ] && kill -0 "$other" 2>/dev/null && [ -z "$(find "$LOCK" -mmin +60 2>/dev/null)" ]; then
    echo "FAIL: another run of the tests of this folder is going on (process $other): wait for its end, or remove $LOCK"
    exit 1
  fi
  echo $RUN >"$LOCK"
fi
trap 'wait; rm -f "$LOCK"' EXIT   # (wait: nothing is left behind if this script stops before its end)
# only made/ (the objects and the programs) and last/ (what they were made from) stay from the last run
export PYTHONDONTWRITEBYTECODE=1   # (no folder of compiled Python among the sources)
REUSE=${REUSE:-yes}; command -v sha256sum >/dev/null 2>&1 || REUSE=no
[ "$REUSE" = yes ] || rm -rf "$B"
mkdir -p "$B"
find "$B" -mindepth 1 -maxdepth 1 ! -name made ! -name last -exec rm -rf {} +
mkdir -p "$B/mock" "$B/real" "$B/made" "$B/last" "$B/d" "$B/log"
# without python3, what needs it says "skip" (tools/check.sh shows these lines)
PYTHON=yes; python3 -c "import sys" >/dev/null 2>&1 || PYTHON=no
# The tools of the PC for the ESP32, against false boards: the backup, and the firmware put on the board. They mostly wait (for false
# machines that say nothing): beside the rest of the run, which shows what they say at its end
tools=""
if [ $# -gt 0 ]; then :
elif [ $PYTHON = yes ]; then
  tools="flash_backup esp32_deploy fetch_trace"
  for tool in $tools; do
    { rc=0; python3 "test/${tool}_test.py" || rc=$?; echo $rc >"$B/$tool.rc"; } >"$B/$tool.out" 2>&1 </dev/null &
  done
else echo "skip flash_backup, esp32_deploy, fetch_trace: no python3"
fi
cp -r src "$B/mock/src" & mock=$!
cp -r src "$B/real/src" & real=$!
# the compiler is started in the build folder and given relative paths only, so that what is in that folder or in another worktree
# is the same compilation for ccache: the tests and the tools they include go there too (tools/mapping/flash_image.cpp includes ../../src)
cp -r src test tools "$B/"
wait $mock; wait $real   # (set -e: a copy that failed stops here)
cp test/stubs/EEPROM.h "$B/mock/"; cp test/stubs/EEPROM.h "$B/real/"
# the headers of the bridge that src/link shares with it, at the same place from the copies of src as from src itself
mkdir -p "$B/bridge/src/bridge"
for h in ../bridge/src/bridge/*.h; do
  case "$h" in */wifi_secrets.h|*/page.h|*/version.h) ;; *) cp "$h" "$B/bridge/src/bridge/";; esac
done
cp test/mock/FlowSensor.h "$B/mock/src/hw/drivers/FlowSensor.h"
cp test/mock/FlowSimulator.h "$B/real/src/hw/drivers/FlowSensor.h"
status=0
# two steps, each in parallel: the sources of the firmware are built into objects, then each test is built, linked and run;
# one job per processor thread, or JOBS=n ./test/run.sh (JOBS=1: one after the other). Each step is a queue that xargs -P empties:
# the next job starts as soon as one ends, so a long test holds one thread only
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
names=""; keys="|"; skipped=""
# with ccache (if it is installed), what did not change since the last run is not built again: it compares the contents of the
# source, of every header it includes and the options. The sources were copied a moment ago: their dates say nothing
CXX=g++
if command -v ccache >/dev/null 2>&1; then
  CXX="ccache g++"
  export CCACHE_SLOPPINESS=${CCACHE_SLOPPINESS:-include_file_mtime,include_file_ctime}
fi
# ccache compares the headers a source has read, and does not see that another one has appeared: before one of them in the search, or one that
# __has_include looks for (version_generated.h). So the list of the headers is one of the options
headers=$(cd "$B" && find mock real src test tools bridge -type f \( -name '*.h' -o -name '*.hpp' -o -name '*.inc' \) | LC_ALL=C sort | cksum)
CXX="$CXX -DHOST_HEADERS=${headers%% *}"
[ -z "$COPIED" ] || : >"$COPIED"   # (tools/check.sh: from here a build may write that header)
# No test and no tool opens the classes by redefining the keywords private or protected: a test reaches the firmware through what is
# seen from outside, a public accessor, or the named test access of a class (test/README.md)
if grep -rnE '#[[:space:]]*define[[:space:]]+(private|protected)' src test tools; then
  echo "FAIL: the keywords private / protected are redefined (lines above): use a helper and a <Class>TestAccess, see test/README.md"
  exit 1
fi
# src/common/model/Profiles.h is generated from docs/profiles/*.json: it must be up to date. The files are given in the order it has
# them (its comments), then those it does not have yet
if [ $PYTHON = yes ]; then
  profiles=$(tr -d '\r' <src/common/model/Profiles.h | sed -n 's|^// \(docs/profiles/.*\.json\)$|\1|p' | tr '\n' ' ')
  for f in docs/profiles/*.json; do
    case " $profiles " in *" $f "*) ;; *) profiles="$profiles $f";; esac
  done
  if python3 tools/profile_to_header.py $profiles | cmp -s - src/common/model/Profiles.h; then
    echo "profiles: Profiles.h is up to date"
  else
    echo "FAIL: src/common/model/Profiles.h is not what tools/profile_to_header.py makes from docs/profiles (run it, see its header)"
    exit 1
  fi
else
  echo "skip profiles: no python3, Profiles.h is not compared with docs/profiles"
fi
# The list of the tests, filled by the loop below: one line for each, its fields split by tabs (no path nor option is read as shell code)
exec 3>"$B/tests.list"
for t in test/test_*.cpp; do
  n=${t##*/}; n=${n%.cpp}   # (no process of its own: one is slow to start on Windows)
  if [ $# -gt 0 ]; then case " $* " in *" $n "*) ;; *) continue;; esac; fi
  if [ "$n" = test_journal_migration ] && [ $PYTHON = no ]; then
    echo "skip $n: no python3, no image is converted"
    skipped=$n
    continue
  fi
  case "$n" in test_sim_*) d=real;; *) d=mock;; esac
  # no fade of the backlight at a big change of the screen (steaming, standby): the new screen is drawn at once; test_backlight has its own
  EXTRA="-DBACKLIGHT_FADE_OUT_MS=0UL -DBACKLIGHT_FADE_IN_MS=0UL"
  # (and so has test_fade_feed: with "Clean" chosen, a past coffee comes and goes through the dark)
  case "$n" in test_fade_feed) EXTRA="";; test_backlight) EXTRA="-DROLL_VOLUME_MS=0UL -DROLL_DURATION_MS=0UL -DFADE_OUT_MS=0UL -DFADE_IN_MS=0UL";; esac
  # the pressure transducer is fitted in the tests (its windows come from the stub queue of ArduinoStubs.cpp)
  EXTRA="$EXTRA -DPRESSURE_SENSOR"
  # the menu of a machine without the transducer, and the arc of its coffees
  case "$n" in test_profile_menu|test_machine_arc_bare) EXTRA="-DNO_PRESSURE_SENSOR";; esac
  # the tests of the logic of the screen look at what is drawn after each update(): no rolling digits and no fades there (test_roll and test_fade have them)
  case "$n" in test_flush|test_pre|test_machine*) EXTRA="$EXTRA -DROLL_VOLUME_MS=0UL -DROLL_DURATION_MS=0UL -DFADE_OUT_MS=0UL -DFADE_IN_MS=0UL";; esac
  # the volume does not roll in the machine (ROLL_VOLUME_MS is 0 in Config.h); test_roll tests the roll of its digits all the same
  case "$n" in test_roll) EXTRA="$EXTRA -DROLL_VOLUME_MS=160UL";; esac
  # the tests that follow the cup volume number by number were written for a loss of 30 ml: the default of the machine is free to change
  case "$n" in test_volume|test_pre|test_manual|test_sim_flow) EXTRA="$EXTRA -DDEFAULT_LOSS_ML=30.0f";; esac
  # the journal of the ESP32, a file per curve (src/core/storage/Journal.h); without the option it is the one of the Nano R4
  case "$n" in test_xiao_flash|test_xiao_curves|test_xiao_profiles|test_machine_profiles|test_machine_curves|test_machine_scale_files|test_link_upload) EXTRA="$EXTRA -DJOURNAL_IN_FILES";; esac
  # the SPI bus of the ESP32, with its lock (src/hw/platform/SpiBus.h); the test gives the mutex
  case "$n" in test_xiao_spi) EXTRA="$EXTRA -DSPI_BUS_SHARED -O2";; esac
  # the tests that draw thousands of screens are built with the optimiser: they run 1 to 16 s without it (and
  # share its objects). Not the test_machine*, 2 s at most: their forty sources would take five times longer to build
  case "$n" in test_fade_random|test_fade_machine|test_compact|test_settings_ring|test_text|test_fade_feed|test_fade|test_screen_walk|test_display|test_journal|test_steam_dot|test_arc_progress|test_scale_ring) EXTRA="$EXTRA -O2";; esac
  # a hostile text is read there: with the sanitizers of the compiler. The one of the PC of the machine (MinGW) has not the library of the
  # address sanitizer: there the undefined behaviour stops the test, and its texts end at a page that cannot be read
  case "$n" in test_profile_json)
    if echo 'int main() { return 0; }' | g++ -fsanitize=address,undefined -x c++ - -o "$B/sanitizers" 2>/dev/null; then
      EXTRA="$EXTRA -fsanitize=address,undefined -fno-sanitize-recover=all"
      echo "test_profile_json: built with the address and undefined behaviour sanitizers"
    else
      EXTRA="$EXTRA -fsanitize=undefined -fsanitize-undefined-trap-on-error"
      echo "test_profile_json: built with the undefined behaviour sanitizer only, this compiler has not the address one"
    fi;;
  esac
  # the sources of the screen, linked by several tests: the drawing, then what decides what it shows
  U="$d/src/user"
  DISPLAY_SRC="$U/display/Display.cpp $U/display/DisplayText.cpp $U/display/DisplayIcons.cpp $U/display/DisplayArc.cpp $U/display/DisplayGraph.cpp"
  SCREEN_SRC="$U/display/ScreenController.cpp $U/display/ProfileScreen.cpp $U/display/ProgressRing.cpp $U/display/PressureGraph.cpp"
  SCREEN_SRC="$SCREEN_SRC $U/ui/ParameterEditor.cpp $U/ui/ParameterPanel.cpp $U/display/DigitRoll.cpp $U/display/BacklightFade.cpp"
  # sources linked with the test (the test provides the stubs of what it does not link)
  C="$d/src/core/control/ExtractionController.cpp $d/src/core/pump/FlowLimit.cpp $d/src/core/boiler/BoilerCooldown.cpp $d/src/core/volume/StopDelay.cpp $d/src/core/volume/FlowVolume.cpp $d/src/core/volume/Scale.cpp $d/src/core/volume/ScaleVolume.cpp $d/src/core/volume/CupCounter.cpp $d/src/common/model/ShotProfile.cpp $d/src/core/pump/PressureControl.cpp $d/src/core/pump/PressureCalibration.cpp $d/src/core/pump/PumpController.cpp $d/src/hw/platform/FormatFixed.cpp"
  XIAO_JOURNAL="$d/src/core/storage/JournalXiao.cpp $d/src/core/storage/CurveFile.cpp $d/src/core/storage/CurvePool.cpp"
  MACHINE_FLASH="$d/src/core/storage/Journal.cpp $d/src/core/storage/Flash.cpp"
  case "$n" in test_machine_profiles|test_machine_curves|test_machine_scale_files) MACHINE_FLASH=$XIAO_JOURNAL;; esac   # (they include FlashXiao.cpp)
  case "$n" in
    test_remote_settings) C="$d/src/hw/platform/ConsoleOut.cpp $d/src/console/RemoteSettings.cpp $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp $d/src/common/model/ShotProfile.cpp";;
    test_puck_resistance) C="$C $d/src/user/ui/ParameterEditor.cpp $d/src/common/model/Settings.cpp";;
    test_safety_rules) C="";;   # (header only: control/SafetyRules.h)
    test_blocked_way) C="";;   # (header only: control/BlockedWay.h)
    test_verdict) C="";;   # (header only: control/VerdictRule.h)
    test_loss_calibration) C="";;   # (header only: volume/LossCalibration.h)
    test_first_drop|test_menu_values) C="$C $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_flow_recorder) C="$d/src/core/control/FlowRecorder.cpp";;
    test_pressure_control) C="$d/src/core/pump/PressureControl.cpp";;
    test_pump_controller) C="$d/src/core/pump/PumpController.cpp $d/src/core/pump/FlowLimit.cpp $d/src/core/pump/PressureControl.cpp";;
    test_pressure_filter) C="$d/src/hw/drivers/PressureFilter.cpp";;
    test_pressure_sensor) C="$d/src/hw/drivers/PressureSensor.cpp $d/src/hw/drivers/PressureFilter.cpp";;
    test_flush|test_pre) C="$C $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp $SCREEN_SRC";;
    test_profile_json) C="$d/src/common/model/JsonText.cpp $d/src/common/model/ProfileReader.cpp";;   # (for the ESP32 only)
    test_profile_menu) C="$d/src/common/model/ShotProfile.cpp";;
    test_profile_slots) C="$d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp $d/src/common/model/ShotProfile.cpp";;
    test_anticipation) C="$C $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_flash_map) C="$d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/core/storage/Journal.cpp $d/src/core/storage/BootLog.cpp $d/src/hw/platform/ConsoleOut.cpp $d/src/hw/platform/Perf.cpp $d/src/common/model/ShotProfile.cpp";;
    test_flash|test_flash_image) C="$d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_journal|test_journal_migration) C="$d/src/core/storage/Journal.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_temperature) C="$d/src/hw/drivers/TemperatureSensor.cpp";;
    test_flow_sensor) C="$d/src/hw/platform/PinInterrupts.cpp $d/src/core/pump/FlowLimit.cpp";;   # (it includes the driver itself, not its mock)
    test_encoder) C="$d/src/hw/drivers/CJMCU111.cpp $d/src/hw/platform/PinInterrupts.cpp";;
    test_water_level) C="$d/src/hw/drivers/WaterLevel.cpp";;
    test_xiao_platform|test_xiao_pulses|test_xiao_encoder|test_xiao_distance) C="";;   # (the decisions of the ESP32-S3: headers only, or the source included)
    test_xiao_pressure) C="$d/src/hw/drivers/PressureSensor.cpp $d/src/hw/drivers/PressureFilter.cpp";;   # (the windows of the XIAO, then the driver they go to)
    test_xiao_bus|test_xiao_expander) C="";;   # (headers only)
    test_xiao_spi) C="$DISPLAY_SRC $d/src/hw/drivers/TemperatureSensor.cpp";;
    test_link_console) C="$d/src/hw/platform/ConsoleOut.cpp";;
    test_link_*) C="";;   # (src/link, for the ESP32: headers only)
    test_xiao_flash|test_xiao_curves) C="$XIAO_JOURNAL $d/src/core/control/FlowRecorder.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/StorageScheduler.cpp $d/src/core/storage/BootLog.cpp $d/src/common/model/Settings.cpp $d/src/common/model/ShotProfile.cpp $d/src/hw/platform/ConsoleOut.cpp $d/src/hw/platform/FormatFixed.cpp $d/src/hw/platform/Perf.cpp";;   # (it includes FlashXiao.cpp, which takes the place of Flash.cpp)
    test_xiao_profiles) C="$XIAO_JOURNAL $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/StorageScheduler.cpp $d/src/core/storage/BootLog.cpp $d/src/common/model/Settings.cpp $d/src/common/model/ShotProfile.cpp $d/src/hw/platform/ConsoleOut.cpp $d/src/hw/platform/FormatFixed.cpp $d/src/hw/platform/Perf.cpp $d/src/core/storage/JournalFormat.cpp $d/src/core/storage/ProfileFilesXiao.cpp $d/src/common/model/ProfileReader.cpp $d/src/common/model/JsonText.cpp";;
    test_pump_dimmer) C="$d/src/hw/drivers/PumpDimmer.cpp";;
    test_heater) C="$d/src/core/boiler/HeaterController.cpp $d/src/core/boiler/BoilerControl.cpp";;
    test_boiler_control|test_boiler_control_delay) C="";;   # (they include the source: one model each)
    test_display|test_welcome|test_text|test_arc) C="$DISPLAY_SRC";;
    test_roll|test_fade|test_fade_random|test_fade_machine|test_backlight|test_steam_dot|test_compact|test_arc_progress|test_settings_ring|test_scale_ring) C="$DISPLAY_SRC $SCREEN_SRC $d/src/common/model/ShotProfile.cpp $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_fade_feed|test_screen_walk) C="$d/src/user/ui/UserInterface.cpp $d/src/user/ui/ScreenFeed.cpp $d/src/user/ui/UserInput.cpp $d/src/hw/drivers/CJMCU111.cpp $d/src/hw/platform/PinInterrupts.cpp $d/src/hw/drivers/PushButton.cpp $d/src/hw/drivers/SteamSwitch.cpp $DISPLAY_SRC $SCREEN_SRC $d/src/common/model/ShotProfile.cpp $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $d/src/core/storage/Flash.cpp $d/src/hw/platform/Perf.cpp";;
    test_machine*) C="$C $d/src/hw/platform/MemoryUse.cpp $d/src/core/control/PastCoffees.cpp $d/src/core/control/FlowRecorder.cpp $d/src/core/control/LiveSamples.cpp $MACHINE_FLASH $d/src/common/model/Settings.cpp $d/src/core/storage/SettingsStore.cpp $SCREEN_SRC $d/src/app/CoffeeMachine.cpp $d/src/core/control/MachineControl.cpp $d/src/user/ui/UserInterface.cpp $d/src/user/ui/ScreenFeed.cpp $d/src/user/ui/UserInput.cpp $d/src/core/control/ShotLearning.cpp $d/src/core/control/MachineModes.cpp $d/src/core/storage/StorageScheduler.cpp $d/src/hw/drivers/PumpDimmer.cpp $d/src/hw/drivers/WaterLevel.cpp $d/src/hw/drivers/PressureSensor.cpp $d/src/hw/drivers/PressureFilter.cpp $d/src/core/control/ExtractionJournal.cpp $d/src/hw/drivers/PushButton.cpp $d/src/hw/drivers/SteamSwitch.cpp $d/src/core/boiler/HeaterController.cpp $d/src/core/boiler/BoilerControl.cpp $d/src/hw/drivers/TemperatureSensor.cpp $d/src/hw/drivers/CJMCU111.cpp $d/src/hw/platform/PinInterrupts.cpp $d/src/console/SerialConsole.cpp $d/src/console/ConsoleCommands.cpp $d/src/console/ConsoleEvents.cpp $d/src/hw/platform/Perf.cpp $d/src/core/storage/JournalFormat.cpp $d/src/core/storage/JournalText.cpp $d/src/console/RemoteSettings.cpp $d/src/core/storage/BootLog.cpp $d/src/hw/platform/ConsoleOut.cpp";;
  esac
  # the profiles kept in files (the ESP32), with the whole machine
  case "$n" in test_machine_profiles) C="$C $d/src/core/storage/ProfileFilesXiao.cpp $d/src/common/model/ProfileReader.cpp $d/src/common/model/JsonText.cpp";; esac
  case "$n" in
    test_memory_use) C="$d/src/hw/platform/MemoryUse.cpp";;
    test_serial_console) C="$d/src/hw/platform/MemoryUse.cpp $d/src/hw/platform/ConsoleOut.cpp $d/src/core/storage/Journal.cpp $d/src/core/storage/Flash.cpp $d/src/core/storage/JournalFormat.cpp $d/src/core/storage/JournalText.cpp $d/src/console/SerialConsole.cpp $d/src/hw/platform/Perf.cpp $d/src/common/model/ShotProfile.cpp";;
  esac
  # (the options are in the names of the objects as a number; the same for two tests that have the same ones)
  case "$keys" in
    *"|$d $EXTRA :"*) key=${keys#*"|$d $EXTRA :"}; key=${key%%"|"*};;
    *) key=$d$(printf '%s' "$EXTRA" | cksum); key=${key%% *}; keys="$keys$d $EXTRA :$key|";;
  esac
  printf '%s\t%s\t%s\t%s\t%s\n' "$n" "$d" "$EXTRA" "$key" "test/stubs/ArduinoStubs.cpp $C" >&3
  names="$names $n"
done
exec 3>&-
# a name that no test of the loop has (a path to another file of test/) must not pass for a success
if [ -z "$names$skipped" ]; then echo "FAIL: no test was run (names of tests, without folder: test_encoder)"; exit 1; fi
export B CXX PYTHON RUN LOCK
# What is built again, and what is taken from the last run because nothing it was made from has changed (test/reuse.awk says how it
# is known): the jobs of the two steps, a line each. Without a state of the last run, everything
cd "$B"
state=""; [ "$REUSE" = no ] || [ ! -f last/state ] || { mv last/state state.last; state=state.last; }   # (a run that is interrupted leaves none)
[ -n "$state" ] || rm -rf made/* last/*
toolchain="$CXX|$(stat -L -c '%n %s %Y' "$(command -v g++)" 2>/dev/null)|$CPATH|$CPLUS_INCLUDE_PATH|$LIBRARY_PATH" || state=""
listing() { find made -type f -printf '%f\t%s %T@\n' 2>/dev/null; }   # (GNU find: with another one, nothing is reused)
listing >made.list || state=""
{ printf 'I\t%s\n' "$toolchain"; find mock real src test tools bridge -type f | awk '{ print "N\t" $0 }'; } >tree.list
: >objects.todo; : >tests.todo; : >kept; : >obsolete; : >hashes
if [ -n "$state" ]; then
  tr '\n' '\0' <last/deps | xargs -0 sha256sum >hashes 2>/dev/null || true   # (a file that is gone has no line)
  set -- which=deps last/deps which=hashes_before last/hashes which=state state.last
else set --
fi
awk -v mode=plan -v first="test_profile_json test_journal_migration test_machine test_machine_clean" -f test/reuse.awk "$@" which=hashes hashes which=made made.list which=tree tree.list which=tests tests.list
[ ! -s obsolete ] || tr '\n' '\0' <obsolete | xargs -0 rm -f
# an object that does not build is missing, and each test that needs it says so (-x: never a job with a part of its arguments)
complete=yes
if [ -s objects.todo ]; then
  tr '\t\n' '\0\0' <objects.todo | xargs -0 -x -n 4 -P "$JOBS" sh -c 'n=${4##*/}
      read -r run <"$LOCK" && [ "$run" = "$RUN" ] || exit 255   # (its run was killed and another one has the folder: the queue stops)
      $CXX -std=c++11 -w $2 -I"$1" -Itest/stubs -MD -MF "d/$n.d" -c "$3" -o "$4" 2>"log/$n.log" || rm -f "$4"' object || { status=1; complete=no; }
fi
cd "$SOURCES"

# one test = one job of the queue (build of the test itself, link, run), its output kept in a file: the tests are shown in order at
# the end. The job is a script of its own, for xargs to start
cat >"$B/one.sh" <<'EOS'
set -e
read -r run <"$LOCK" && [ "$run" = "$RUN" ] || exit 255   # (as for the objects)
n=$1; d=$2; EXTRA=$3; O=$4; ready=$5
# the first errors of a build, with the paths of the sources instead of those of their copies
errors() {
  head -5 "$1" | sed -e 's#mock/src/hw/drivers/FlowSensor\.h#test/mock/FlowSensor.h#g' \
    -e 's#real/src/hw/drivers/FlowSensor\.h#test/mock/FlowSimulator.h#g' -e 's#mock/src/#src/#g' -e 's#real/src/#src/#g'
}
{
  rc=0
  missing=""
  [ "$ready" = ready ] || for o in $O; do [ -f "$B/$o" ] || { missing=$o; break; }; done
  if [ -n "$missing" ]; then
    # a source of the firmware does not build: its own errors
    echo "$n: BUILD FAILED"; errors "$B/log/${missing##*/}.log"; rc=1
  elif [ "$ready" = ready ] ||
       (cd "$B" && $CXX -std=c++11 -w $EXTRA -I"$d" -Itest/stubs -MD -MF "d/$n.d" -c "test/$n.cpp" -o "$n.o" 2>"log/$n.log" &&
        { g++ $EXTRA "$n.o" $O -o "made/$n" 2>>"log/$n.log" || { rm -f "made/$n" "made/$n.exe"; false; }; }); then   # (EXTRA: the libraries of the sanitizers)
    # the images of the old layout it writes are converted by the tool, then it reads what came out
    set --   # (the arguments of the test)
    if [ "$n" = test_journal_migration ]; then
      mkdir -p "$B/images" && "$B/made/$n" --old "$B/images"
      for old in "$B"/images/*.old "$B/images/full.new"; do
        name=$(basename "$old" .old); [ "$name" = full.new ] && name=again
        python3 tools/mapping/journal_migrate.py "$old" "$B/images/$name.new" >"$B/images/$name.txt" 2>&1 || true   # (some are to be refused)
      done
      set -- "$B/images"
    fi
    # the status of the test itself (not the one of "tail"): a failing test fails the script
    [ "$n" = test_xiao_curves ] && rm -rf "$B/curves" && mkdir -p "$B/curves" && set -- "$B/curves"   # (it writes real files there, for the page: below)
    [ "$n" = test_verdict ] && set -- "$B/verdicts.txt"   # (coffees made at random, for the rule of the page: below)
    out=$("$B/made/$n" "$@") || rc=$?   # (set -e: a failing test must not stop the job before its status is written)
    printf "%s: %s\n" "$n" "$(printf '%s\n' "$out" | tail -3)"
    # the profile reader of the ESP32 and the converter of the R4 take and refuse the same profiles
    if [ "$n" = test_profile_json ] && [ $rc -eq 0 ]; then
      if [ $PYTHON = yes ]; then
        python3 test/profile_json_compare.py "$B/made/$n" "$B/profile_cases" 2>&1 || rc=1
      else
        echo "skip profile comparison: no python3, the reader of the ESP32 is not compared with profile_to_header.py"
      fi
    fi
    # the journal page reads the files of the curves as the ESP32 writes them
    if [ "$n" = test_xiao_curves ] && [ $rc -eq 0 ]; then
      if command -v node >/dev/null 2>&1; then
        node ../web/test_curve_file.js "$B/curves" 2>&1 || rc=1
      else
        echo "skip curve files: no node, the journal page is not tried on the files of the curves"
      fi
    fi
    # the page and the machine say the same of the same coffees
    if [ "$n" = test_verdict ] && [ $rc -eq 0 ]; then
      if command -v node >/dev/null 2>&1; then
        node ../web/test_verdict.js "$B/verdicts.txt" 2>&1 || rc=1
      else
        echo "skip verdict: no node, the rule of the journal page is not compared with the one of the machine"
      fi
    fi
    # docs/flash_map.html is generated from that test: it must be the map of this firmware
    if [ "$n" = test_flash_map ] && [ $rc -eq 0 ]; then
      "$B/made/$n" --page tools/mapping/flash_map_template.html | tr -d '\r' >"$B/flash_map.html"
      if tr -d '\r' <docs/flash_map.html | cmp -s - "$B/flash_map.html"; then
        echo "flash map: docs/flash_map.html is up to date"
      else
        echo "FAIL: docs/flash_map.html is not the map of this firmware: run ./tools/mapping/flash_map.sh and commit the page"
        rc=1
      fi
    fi
  else
    echo "$n: BUILD FAILED"; errors "$B/log/$n.log"; rc=1
  fi
  echo $rc >"$B/$n.rc"
} >"$B/$n.out" 2>&1
EOS
# (a job that ends badly, not a failing test, has written no status: it is counted below, and the others are still shown)
if [ -n "$names" ]; then
  tr '\t\n' '\0\0' <"$B/tests.todo" | xargs -0 -x -n 5 -P "$JOBS" sh "$B/one.sh" || { status=1; complete=no; }
fi
# what the next run may reuse, written last and only if every job came to its end (a program that says FAIL is a good program)
if [ $complete = yes ] && [ "$REUSE" = yes ]; then
  cd "$B"
  : >state.new; : >deps.new; : >unhashed
  listing >made.list &&
    awk -v mode=keep -f test/reuse.awk which=deps "$([ -n "$state" ] && echo last/deps || echo /dev/null)" which=hashes hashes which=made made.list \
      which=tree tree.list which=state kept which=objects objects.todo which=programs tests.todo &&
    { tr '\n' '\0' <unhashed | xargs -0 sha256sum >>hashes 2>/dev/null || true; } &&
    mv deps.new last/deps && mv hashes last/hashes && mv state.new last/state || rm -f last/state
  cd "$SOURCES"
fi
wait   # (the tools)
for tool in $tools; do
  rc=1; [ -f "$B/$tool.rc" ] && read rc <"$B/$tool.rc"
  if [ "$rc" = 0 ]; then printf '%s: ' "$tool"; else printf 'FAIL %s: ' "$tool"; status=1; fi
  cat "$B/$tool.out"
done
set --   # (the outputs, shown by one cat: a process per test takes a second in all on Windows)
for n in $names; do
  [ -f "$B/$n.out" ] || echo "$n: BUILD FAILED (its job did not run)" >"$B/$n.out"
  set -- "$@" "$B/$n.out"
  rc=1; [ -f "$B/$n.rc" ] && read rc <"$B/$n.rc"
  [ "$rc" = 0 ] && continue
  status=1
  # a test that crashes prints no line that says it failed
  grep -q FAIL "$B/$n.out" || echo "$n: FAIL (exit $rc)" >>"$B/$n.out"
done
[ $# = 0 ] || cat "$@"
exit $status
