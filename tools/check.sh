#!/bin/sh
# Every check of the repository (the machine and the bridge) in one run, with a SHORT report: one line per step, the details only of
# what fails. Made to be run by Claude on the PC of the machine: a few lines to read instead of whole logs. After a failure the logs
# are copied to a folder of their own, coffee_check_last_failure, which only the next failure replaces.
#   sh tools/check.sh                  machine: host tests, layers, firmware build, stack frames, tool builds, cppcheck, self-test of the journal page,
#                                      its profile editor against profile_to_header.py (needs node);
#                                      bridge: host tests and build
#   sh tools/check.sh app              the same, then the Android app is built
#   sh tools/check.sh versions         only what runs (asked to the bridge) against what this tree builds, for the R4 and the bridge
#   sh tools/check.sh deploy [parts] [force]   the checks, then every part whose running version differs from the one built here:
#                                      r4 (flashed by the bridge), bridge (OTA), app (built, then sent to the
#                                      bridge, the app offers it; also installed by adb if a phone is there). [parts] limits it, e.g. "deploy r4 bridge"
#                                      (the app is then not even built); any other word is refused.
#                                      A build with uncommitted changes (+dirty) always counts as different. "force", anywhere after
#                                      deploy, writes what is named even if the version is the same.
#                                      Machine off: the R4 is written later by the bridge (line WAIT, exit status 2 instead of 0)
#                                      A failed upload of the bridge is tried a second time; after an upload, the bridge must say it runs
#                                      the version built (waited for, BRIDGE_UPDATE_S seconds at most)
#   sh tools/check.sh deploy esp32 [force]             the ESP32 that is the machine (the port), by the Wi-Fi; only when it is named: a plain "deploy" never looks for it.
#                                      Exit status 2: put off, the machine is in use
#   sh tools/check.sh deploy esp32 usb [COM7] [force]  the same by the USB: the first time, or a board that no longer joins the network. The settings, the profiles and the
#                                      journal are not touched. "force" there: machine/tools/esp32_deploy.py
#   sh tools/check.sh deploy esp32 usb COM7 convert    the ESP32 of the bridge becomes the machine, for good: the whole chip is erased (a copy of it first, see that tool)
#   sh tools/check.sh deploy esp32 usb COM7 crash      the build that crashes on demand (env xiao_s3_crash), for the bench: built for this line only
#
# The paths of the PC come from the environment, or from tools/check.local.sh (not committed) if it exists, e.g.:
#   PIO=/c/Users/me/.platformio/penv/Scripts/pio.exe        (default: pio)
#   CHROME="/c/Program Files/Google/Chrome/Application/chrome.exe"   (default: chrome)
#   ADB=/c/Users/me/AppData/Local/Android/Sdk/platform-tools/adb.exe (default: adb)
#   JBR="C:/Program Files/Android/Android Studio/jbr"       (the Java of Android Studio, for the app)
#   EXTRA_PATH=/c/.../mingw64/bin                            (g++ and cppcheck for the host tests)
#   BRIDGE=coffee-screen.local                               (the address of the bridge on the Wi-Fi, the default)
#   ESP32=coffee-screen-esp32.local                          (the one of the ESP32 that is the machine, the default)
cd "$(dirname "$0")/.." || exit 1
ROOT=$PWD
[ -f tools/check.local.sh ] && . tools/check.local.sh
PIO=${PIO:-pio}
CHROME=${CHROME:-chrome}
ADB=${ADB:-adb}
BRIDGE=${BRIDGE:-coffee-screen.local}
ESP32=${ESP32:-coffee-screen-esp32.local}
R4_UPDATE_S=${R4_UPDATE_S:-180}   # how long deploy waits for the end of the update of the R4
BRIDGE_UPDATE_S=${BRIDGE_UPDATE_S:-60}   # how long deploy waits for the bridge to answer again after an upload, failed or not
[ -n "$EXTRA_PATH" ] && export PATH="$PATH:$EXTRA_PATH"
LOG=${TMPDIR:-/tmp}/coffee_check
mkdir -p "$LOG"
status=0
pending=0
fail() { echo "FAIL $1"; [ -n "$2" ] && grep -E "$3" "$2" | head -${4:-15}; status=1; }

# A failure that does not come back the next time is only known by its logs, and the next run writes over them
keep_failure() {
  [ $status != 0 ] || return
  rm -rf "${LOG}_last_failure"; mkdir -p "${LOG}_last_failure"
  cp -p "$LOG"/*.log "$LOG"/*.out "${LOG}_last_failure" 2>/dev/null
  echo "logs of this failure: ${LOG}_last_failure"
}

# ---- versions: the one a part has just built here (its generated header), the one this tree would build (from git: a header may be
#      older than the tree) and the one it runs (the /state of the bridge)
built() { sed -n "s/.*$2 \"\(.*\)\".*/\1/p" "$1" 2>/dev/null; }
r4_built() { built machine/src/version_generated.h FIRMWARE_VERSION; }
bridge_built() { built bridge/src/bridge/version.h BRIDGE_VERSION; }
tree_version() { python3 tools/version.py "$1" | tr -d '\r'; }
state() { curl -s -m 5 "http://${1:-$BRIDGE}/state"; }
is_machine() { case "$1" in *'the machine is this board'*) return 0 ;; esac; return 1; }   # the /state of the ESP32 that is the machine: the bridge is the same board
dirty() { case "$1" in *+dirty*) return 0 ;; esac; return 1; }   # two uncommitted changes have the SAME version
field() { sed -n "s/.*\"$1\":\"\([^\"]*\)\".*/\1/p"; }

# The pathspecs of a part, as its platformio.ini gives them to tools/version.py (custom_version_paths): one list for both
# ($2: of that env, not of the first one that has some)
paths() { awk -v env="${2:+[env:$2]}" '{sub(/\r$/, "")} env != "" {if ($0 == env) env = ""; next} /^custom_version_paths/ {on=1; next} on && /^[ \t]+[^ \t]/ {print $1; next} on {exit}' "$1/platformio.ini"; }

# As tools/version.py, which only knows the default env of a part (a change of that file would change the version of every firmware)
esp32_tree_version() {
  set -f
  # shellcheck disable=SC2046
  set -- $(paths machine xiao_s3)
  set +f
  dirt=; git diff --quiet HEAD -- "$@" || dirt=+dirty
  git log -1 --format='%h %cd' --abbrev=7 --date=format:'%Y-%m-%d %H:%M' -- "$@" | sed "s/ /$dirt /"
}

# "up to date", or how many commits of that part the running firmware is behind (its hash taken from the version)
compare() {   # name, running version, built version, part folder, its env if it is not the default one
  if [ -z "$2" ]; then echo "?    $1: it does not say what runs"; return; fi
  if [ "$2" = "$3" ] && dirty "$2"; then echo "?    $1 runs $2: uncommitted changes, maybe not the present ones"; return; fi
  if [ "$2" = "$3" ]; then echo "ok   $1 runs $2: up to date"; return; fi
  hash=${2%% *}; hash=${hash%+dirty}
  if git merge-base --is-ancestor "$hash" HEAD 2>/dev/null; then   # in the history of this tree (not a hash of the old repositories)
    set -f   # the pathspecs are not globs of the shell
    # shellcheck disable=SC2046
    n=$(git rev-list --count "$hash..HEAD" -- $(paths "$4" "$5"))
    set +f
    echo "OLD  $1 runs $2, this tree builds $3 ($n commit(s) of $4 since)"
  else
    echo "OLD  $1 runs $2, this tree builds $3 (that commit is not in the history of this tree: built from the old repositories or another branch)"
  fi
}

versions() {
  s=$(state)
  # the R4 off (the machine switched off): the bridge only knows the version it saw last, "unknown" after its own restart
  if echo "$s" | grep -q '"r4":false'; then
    echo "?    R4 not connected to the bridge (machine off?): last version seen $(echo "$s" | field r4Version), this tree builds $(tree_version machine)"
  elif [ -z "$s" ]; then
    echo "?    R4, bridge: the bridge does not say what runs (not answering at $BRIDGE?)"
  elif is_machine "$s"; then
    echo "?    R4, bridge: $BRIDGE is the ESP32 that is the machine, not the bridge"
  else
    compare R4 "$(echo "$s" | field r4Version)" "$(tree_version machine)" machine
  fi
  if [ -n "$s" ] && ! is_machine "$s"; then compare bridge "$(echo "$s" | field bridgeVersion)" "$(tree_version bridge)" bridge; fi

  s=$(state "$ESP32")
  if [ -z "$s" ]; then
    echo "?    ESP32 (the machine without the R4) does not answer at $ESP32 (not in service?), this tree builds $(esp32_tree_version)"
  elif ! is_machine "$s"; then
    echo "?    ESP32: $ESP32 is not the machine (the bridge?)"
  elif case "$s" in *CRASH-TEST*) true ;; *) false ;; esac; then
    echo "OLD  ESP32 runs the CRASH TEST, not the firmware of the machine: sh tools/check.sh deploy esp32"
  else
    compare ESP32 "$(echo "$s" | field r4Version)" "$(esp32_tree_version)" machine xiao_s3
    case "$s" in *'"updating":true'*) echo "WAIT ESP32: a new firmware is received, the machine restarts with it at rest" ;; esac
  fi
}

if [ "$1" = versions ]; then versions; exit 0; fi
trap keep_failure EXIT

# the words after "deploy", read before the checks: a typo would deploy nothing, and the app is only built if it is wanted
# "force": write even what runs the same version, because what a firmware is built from can change without moving the version
# (wifi_secrets.h is ignored by git)
mode=$1
force=; parts=; usb=; port=; trial=
if [ "$mode" = deploy ]; then
  shift
  for word in "$@"; do
    case "$word" in
      force) force=1 ;;
      r4|bridge|app) parts="$parts $word" ;;
      esp32) parts="$parts $word" ;;
      usb) usb=1 ;;
      convert|crash) trial="$trial$word" ;;
      [Cc][Oo][Mm][0-9]*|/dev/*) port=$word ;;
      *) echo "FAIL deploy: unknown word '$word' (r4, bridge, app, force; esp32, usb, COM<n>, convert, crash)"; exit 1 ;;
    esac
  done
  if [ -n "$usb$port" ] && { [ -z "$usb" ] || [ "$parts" != " esp32" ]; }; then
    echo "FAIL deploy: by the USB, only the ESP32: deploy esp32 usb [COM<n>] [force]"; exit 1
  fi
  if [ -n "$trial" ] && { [ -z "$usb" ] || [ -z "$port" ] || [ "$trial" = convertcrash ] || [ "$trial" = crashconvert ]; }; then
    echo "FAIL deploy: convert, or crash, only with the port named: deploy esp32 usb COM<n> convert"; exit 1
  fi
  parts=${parts:-r4 bridge app}
fi
wants() { case " $parts " in *" $1 "*) return 0 ;; esac; return 1; }

# ==== the checks. Each step is a function that reports in one or two lines; they run as six jobs at the same time (the steps that
# would disturb each other are in the same job, one after the other) and the lines are shown at the end, in the order of the steps.
# - the host tests and cppcheck copy machine/src when they start, and the builds of the machine may rewrite its generated version
#   header: the builds wait for both copies, so that nobody reads that header while it is written;
# - the builds of the machine share one PlatformIO project: one after the other.

step_tests() {
  cd "$ROOT/machine" || exit 1
  # 1. host tests: the summary line of each failing test only
  COPIED=$LOG/tests.copied sh test/run.sh >"$LOG/tests.log" 2>&1; code=$?
  : >"$LOG/tests.copied"   # (it may have stopped before)
  if [ $code = 0 ]; then
    echo "ok   tests ($(grep -c "ALL OK\|all passed" "$LOG/tests.log") files)"
    grep "^skip " "$LOG/tests.log"   # what could not be checked on this PC
  else
    fail "tests" "$LOG/tests.log" "FAIL|BUILD FAILED|error" 30
    tree=$(pwd -P | cksum)   # the build folder of test/run.sh, named after this worktree
    for exe in $(grep -oE "^test_[a-z0-9_]+: .*FAIL" "$LOG/tests.log" | cut -d: -f1 | sort -u); do
      "${TMPDIR:-/tmp}/coffee_screen_test_${tree%% *}/made/$exe" 2>&1 | grep "FAIL line" | head -10
    done
  fi

  # 1b. the layers: who includes whom between the folders of src/ (the table of machine/tools/check_layers.sh)
  if sh tools/check_layers.sh >"$LOG/layers.log" 2>&1; then
    echo "ok   $(cat "$LOG/layers.log")"
  else
    fail "layers" "$LOG/layers.log" "" 30
  fi
}

step_builds() {
  cd "$ROOT/machine" || exit 1
  rm -f .pio/build/nano_r4/firmware.bin .pio/build/xiao_s3/firmware.bin   # (a build that fails leaves no image of before)
  while [ ! -f "$LOG/tests.copied" ] || [ ! -f "$LOG/cppcheck.copied" ]; do sleep 0.1; done
  # 2. firmware build, as the CI does it, with its RAM budget: the size, or the errors
  if PIO=$PIO sh tools/check_flash.sh >"$LOG/build.log" 2>&1; then
    echo "ok   build $(tr -s ' \r\n' ' ' <"$LOG/build.log")"
  else
    fail "build" "$LOG/build.log" "error|OVER BUDGET|not found" 20
  fi

  # 2a. the stack frame of each function, read in what that build has just written
  if sh tools/check_stack.sh >"$LOG/stack.log" 2>&1; then
    echo "ok   $(cat "$LOG/stack.log")"
  else
    fail "stack frames" "$LOG/stack.log" "" 30
  fi

  # 2b. the tools that compile the drivers or the storage of the machine (a renamed function breaks them)
  for env in flow_calibration pump_level flash_image; do
    "$PIO" run -e $env >"$LOG/$env.log" 2>&1 && echo "ok   build $env" || fail "build $env" "$LOG/$env.log" "error" 10
  done

  # 2c. the same machine for the ESP32-S3 (the port, in progress): only deploy esp32 flashes it
  "$PIO" run -e xiao_s3 >"$LOG/xiao_s3.log" 2>&1 && echo "ok   build xiao_s3" || fail "build xiao_s3" "$LOG/xiao_s3.log" "error|undefined" 10
  # In a folder without previous builds the first ones write headers and libraries, and PlatformIO then erases all of .pio/build at the next build (the list
  # of the files has changed), the image of the Nano R4 with it: built again, for what follows and for deploy. The second one can erase the other in its turn
  for env in nano_r4 xiao_s3 nano_r4; do
    [ -f .pio/build/$env/firmware.bin ] || "$PIO" run -e $env >"$LOG/$env.log" 2>&1 || fail "build $env (again)" "$LOG/$env.log" "error|undefined" 10
  done
  # the crash on demand (env xiao_s3_crash, not built here: the CI does it, and "deploy ... crash") is in no firmware of the machine; a missing image fails
  sh tools/check_images.sh .pio/build/nano_r4/firmware.bin .pio/build/xiao_s3/firmware.bin || status=1
}

step_cppcheck() {
  # a copy, with the headers of the bridge that src/link includes: what it reads does not change under it
  rm -rf "$LOG/cppcheck" && mkdir -p "$LOG/cppcheck/machine" "$LOG/cppcheck/bridge/src/bridge" &&
    cp -r "$ROOT/machine/src" "$LOG/cppcheck/machine/src" && cp "$ROOT"/bridge/src/bridge/*.h "$LOG/cppcheck/bridge/src/bridge/" &&
    rm -f "$LOG/cppcheck/bridge/src/bridge/wifi_secrets.h" && cd "$LOG/cppcheck/machine"; code=$?
  : >"$LOG/cppcheck.copied"
  [ $code = 0 ] || { echo "FAIL cppcheck: machine/src was not copied"; status=1; return; }
  # 3. cppcheck as the CI runs it, its exit status included (not installed = a failure too), but
  #    - without uninitMemberVarNoCtor, a check of recent versions that the one of the CI does not have;
  #    - on ONE thread, as the CI: with -j, cppcheck 2.22 for Windows corrupts its own memory now and then (0xC0000374, which the shell shows as status 127
  #      and no output: about 1 run in 45 with 16 threads, half of them with 32);
  #    - with what it found last time for the files that did not change, headers included (its own option: 8 s -> 0.6 s). The findings of those files
  #      are told again, and what concerns several files is still checked. The CI reads everything again. REUSE=no, as for the host tests: so does this run
  set -- --enable=warning,performance,portability --inline-suppr --error-exitcode=1 --suppress=missingInclude \
    --suppress=unusedFunction --suppress=uninitMemberVarNoCtor -DPROGMEM= -I src
  kept=$LOG/cppcheck.kept
  key="$(cppcheck --version 2>/dev/null) $*"   # another version or other options: nothing is kept
  { [ "$REUSE" != no ] && [ "$(cat "$kept/key" 2>/dev/null)" = "$key" ]; } || rm -rf "$kept"
  mkdir -p "$kept" && printf '%s\n' "$key" >"$kept/key"
  run_cppcheck() { cppcheck "$@" "--cppcheck-build-dir=$(cygpath -m "$kept" 2>/dev/null || echo "$kept")" src -q >"$LOG/cppcheck.log" 2>&1; }
  run_cppcheck "$@"; code=$?
  # An end without a word is no finding: that case only is run once more (findings are in the log, and so is the message of the shell when cppcheck is not installed)
  again=
  if [ $code != 0 ] && [ ! -s "$LOG/cppcheck.log" ] && command -v cppcheck >/dev/null 2>&1; then
    again=" (second try: the first one ended with $code and no output)"
    rm -rf "$kept"/*   # (what it was writing may be cut)
    run_cppcheck "$@"; code=$?
  fi
  if [ $code = 0 ]; then
    echo "ok   cppcheck$again"
  else
    fail "cppcheck$again" "$LOG/cppcheck.log" "error|warning|performance|portability|not found"
  fi
}

step_page() {
  cd "$ROOT/machine" || exit 1
  # 4. the self-test of the journal page in headless Chrome (its title says ALL OK)
  page="file:///$(cygpath -m "$ROOT/web/journal_viewer.html" 2>/dev/null || echo "$ROOT/web/journal_viewer.html")#test"
  title=$("$CHROME" --headless=new --disable-gpu --virtual-time-budget=5000 --dump-dom "$page" 2>/dev/null | grep -o "<title>[^<]*</title>" | head -1)
  case "$title" in
    "<title>ALL OK</title>") echo "ok   page self-test" ;;
    *) echo "FAIL page self-test: $title"
       "$CHROME" --headless=new --disable-gpu --enable-logging=stderr --v=0 --virtual-time-budget=5000 --dump-dom "$page" 2>&1 >/dev/null \
         | grep "CONSOLE" | head -5
       status=1 ;;
  esac

  # 4b. its profile editor against the JSON files of the machine and their converter
  if ! command -v node >/dev/null 2>&1; then
    echo "skip profile editor: no node"
  elif node "$ROOT/web/test_profile_editor.js" >"$LOG/profile_editor.log" 2>&1; then
    echo "ok   profile editor"
    grep "^skip " "$LOG/profile_editor.log"
  else
    fail "profile editor" "$LOG/profile_editor.log" "" 15
  fi
}

step_bridge() {
  cd "$ROOT/bridge" || exit 1
  # the bridge: host tests and build (it embeds the journal page of the machine)
  if sh test/run.sh >"$LOG/bridge_tests.log" 2>&1; then echo "ok   bridge tests"; else fail "bridge tests" "$LOG/bridge_tests.log" "FAIL|error" 10; fi
  "$PIO" run -e esp32s3_bridge >"$LOG/bridge_build.log" 2>&1 && echo "ok   bridge build" || fail "bridge build" "$LOG/bridge_build.log" "error" 10
}

step_screens() {
  cd "$ROOT/machine" || exit 1
  # 6. the screens of the simulator (the real firmware code on the PC) against the images of docs/images, and its replays of the journal.
  # On a port of its own: a simulator the user looks at keeps the usual one.
  if TRIALS_PORT=${SCREENS_PORT:-8239} sh tools/display/simulator.sh --check >"$LOG/screens.log" 2>&1; then
    echo "ok   simulator screens ($(grep -c "^ok" "$LOG/screens.log") checks)"
  else
    fail "simulator screens" "$LOG/screens.log" "FAIL|rror" 10
  fi
}

rm -f "$LOG/tests.copied" "$LOG/cppcheck.copied"
( status=0; step_tests; exit $status ) >"$LOG/step1.out" 2>&1 &
job1=$!
( status=0; step_builds; exit $status ) >"$LOG/step2.out" 2>&1 &
job2=$!
( status=0; step_cppcheck; exit $status ) >"$LOG/step3.out" 2>&1 &
job6=$!
( status=0; step_page; exit $status ) >"$LOG/step4.out" 2>&1 &
job3=$!
( status=0; step_bridge; exit $status ) >"$LOG/step5.out" 2>&1 &
job4=$!
( status=0; step_screens; exit $status ) >"$LOG/step6.out" 2>&1 &
job5=$!
for job in $job1 $job2 $job3 $job4 $job5 $job6; do wait $job || status=1; done
cat "$LOG/step1.out" "$LOG/step2.out" "$LOG/step3.out" "$LOG/step4.out" "$LOG/step6.out" "$LOG/step5.out"

cd "$ROOT" || exit 1
[ "$mode" = app ] || [ "$mode" = deploy ] || exit $status
[ $status = 0 ] || { echo "not going further: fix the failures first"; exit 1; }

# 5. the Android app (the page is copied into it by the build), before anything is written: a failure stops here
if [ "$mode" = app ] || wants app; then
  if (cd app && JAVA_HOME="$JBR" ./gradlew assembleDebug --no-daemon ${JBR:+"-Dorg.gradle.java.home=$JBR"} -q >"$LOG/app.log" 2>&1); then
    echo "ok   app built"
  else
    fail "app" "$LOG/app.log" "error|FAIL|e: " 20; exit 1
  fi
fi

[ "$mode" = deploy ] || exit 0
s=$(state)

# 6. the R4 over Wi-Fi through the bridge, if it does not run this version (the OTA password is in the bridge's wifi_secrets.h).
#    The bridge answers STARTED (the R4 is there: written now) or PENDING (the R4 is absent, the machine is off: kept by the bridge and
#    written when it comes back). PENDING is not a failure but not a full success either: a line WAIT, and the exit status 2.
version=$(r4_built)
running=$(echo "$s" | field r4Version)
why=; dirty "$version" && why=" (uncommitted changes: always written)"
[ -n "$force" ] && why=" (forced)"
if ! wants r4; then
  echo "skip R4 (not asked)"
elif is_machine "$s"; then
  echo "FAIL R4 flash: $BRIDGE is the ESP32 that is the machine, not the bridge: nothing was sent"; status=1
elif [ -z "$force" ] && [ "$running" = "$version" ] && ! dirty "$version"; then
  echo "ok   R4 already runs $version (not flashed)"
else
  OTA=$(sed -n 's/.*OTA_PASSWORD *"\(.*\)".*/\1/p' bridge/src/bridge/wifi_secrets.h)
  reply=$(curl -s -m 120 --digest -u "admin:$OTA" -F firmware=@machine/.pio/build/nano_r4/firmware.bin "http://$BRIDGE/update")
  case "$reply" in
    STARTED*)
      # The bridge makes up to 3 tries of less than a minute each. "updating" is false once it has ended, but also before the first
      # try, when the text still ends with "starting"
      late=" (not ended after $R4_UPDATE_S s)"
      end=$(($(date +%s) + R4_UPDATE_S))
      while [ "$(date +%s)" -lt $end ]; do
        sleep 2
        now=$(state)
        update=$(echo "$now" | field update)
        running=$(echo "$now" | field r4Version)
        case "$now" in *'"updating":false'*) ;; *) continue ;; esac
        case "$update" in
          *starting) continue ;;
          done*) [ "$running" = unknown ] && continue ;;   # it is asked its version a moment later
        esac
        late=; break
      done
      case "$update" in
        done*)
          if [ "$running" = "$version" ]; then echo "ok   R4 flashed, it runs $running$why"
          else echo "FAIL R4 flashed but it says it runs '$running', not '$version'"; status=1; fi ;;
        *) echo "FAIL R4 flash: ${update:-the bridge does not answer}$late"; status=1 ;;
      esac ;;
    PENDING*)
      echo "WAIT R4 absent (machine off?): $version kept by the bridge, written when the machine is switched on (see http://$BRIDGE/status)$why"
      pending=1 ;;
    *)
      echo "FAIL R4 flash: the bridge did not take the firmware ($BRIDGE): $(echo "$reply" | head -1)"; status=1 ;;
  esac
fi

# 7. the bridge itself (OTA), if it does not run this version: its code or the journal page changed
upload_bridge() { (cd bridge && "$PIO" run -e esp32s3_bridge_ota -t upload --upload-port "$BRIDGE" >"$LOG/bridge.log" 2>&1); }

# waits until the bridge says it runs that version (any answer will do if none is given), BRIDGE_UPDATE_S at most: just after an
# upload the old firmware may still answer, then nothing while it restarts. The last answer is left in $now
wait_bridge() {
  end=$(($(date +%s) + BRIDGE_UPDATE_S))
  while :; do
    now=$(state)
    if [ -n "$now" ]; then
      if [ -z "$1" ] || [ "$(echo "$now" | field bridgeVersion)" = "$1" ]; then return 0; fi
    fi
    [ "$(date +%s)" -lt $end ] || return 1
    sleep 2
  done
}

version=$(bridge_built)
running=$(echo "$s" | field bridgeVersion)
why=; dirty "$version" && why=" (uncommitted changes: always written)"
[ -n "$force" ] && why=" (forced)"
if ! wants bridge; then
  echo "skip bridge (not asked)"
elif [ -z "$force" ] && [ "$running" = "$version" ] && ! dirty "$version"; then
  echo "ok   bridge already runs $version (not updated)"
elif ! wait_bridge; then   # the board must say what it is: the ESP32 that is the machine is the same one
  echo "FAIL bridge OTA: no answer from $BRIDGE: nothing was sent"; status=1
elif is_machine "$now"; then
  echo "FAIL bridge OTA: $BRIDGE is the ESP32 that is the machine, not the bridge: nothing was sent"; status=1
else
  # the upload often stops at 97 %: one second try, once the bridge answers again, and the line says so
  again=
  upload_bridge; sent=$?
  if [ $sent != 0 ]; then
    cp "$LOG/bridge.log" "$LOG/bridge_first_try.log"   # the second try writes bridge.log anew
    if wait_bridge; then
      again=" (second try: the first upload failed, see $LOG/bridge_first_try.log)"
      upload_bridge; sent=$?
    fi
  fi
  if [ $sent != 0 ] && [ -n "$again" ]; then
    fail "bridge OTA: two uploads failed$again" "$LOG/bridge.log" "Error|error" 5
  elif [ $sent != 0 ]; then
    fail "bridge OTA: the upload failed and the bridge no longer answers, not tried again" "$LOG/bridge.log" "Error|error" 5
  else
    version=$(bridge_built)   # the upload has built it anew
    if wait_bridge "$version"; then
      # the same version before and after (forced, +dirty): the answer may be the one of the old firmware
      proof=; [ "$running" = "$version" ] && proof=" (it ran that version before: this does not prove that the new image runs)"
      echo "ok   bridge updated ($running -> $version)$why$proof$again"
    else
      says="it does not answer"
      [ -n "$now" ] && says="it says it runs '$(echo "$now" | field bridgeVersion)', not '$version'"
      echo "FAIL bridge OTA: uploaded, but after $BRIDGE_UPDATE_S s $says$again"; status=1
    fi
  fi
fi

# 8. the app: kept by the bridge (the app offers it over the Wi-Fi), and installed at once on a phone on adb
apk=app/app/build/outputs/apk/debug/app-debug.apk
if ! wants app; then
  echo "skip app (not asked)"
else
  md5=$(md5sum "$apk" | cut -c1-32)
  for i in 1 2 3 4 5 6 7 8 9 10; do s=$(state); [ -n "$s" ] && break; sleep 3; done   # the bridge may be restarting
  if [ -z "$force" ] && [ "$(echo "$s" | field appMd5)" = "$md5" ]; then
    echo "ok   bridge already keeps this app"
  else
    OTA=$(sed -n 's/.*OTA_PASSWORD *"\(.*\)".*/\1/p' bridge/src/bridge/wifi_secrets.h)
    # --digest: asked first with an empty body, the file travels once (--anyauth sends it twice). The HTTP status is the last line
    reply=$(curl -s -m 300 --digest -u "admin:$OTA" -F "apk=@$apk" -w '\n%{http_code}' "http://$BRIDGE/app")
    case "$reply" in
      "OK $md5"*200) echo "ok   app sent to the bridge (the phone app offers the update)${force:+ (forced)}" ;;
      *401) echo "FAIL app to the bridge: the password of wifi_secrets.h is refused"; status=1 ;;
      *) echo "FAIL app to the bridge: $(echo "$reply" | grep . | head -1) (000: no answer)"; status=1 ;;
    esac
  fi
  if "$ADB" devices | grep -q "device$"; then
    if "$ADB" install -r "$apk" 2>&1 | grep -q Success; then
      echo "ok   app installed by adb"
    else
      echo "FAIL app install"; status=1
    fi
  fi
fi

# 9. the ESP32 that is the machine (machine/tools/esp32_deploy.py: its line, and its status 0, 1 or 2). By the USB with the python of PlatformIO, which has pyserial
if wants esp32; then
  if [ -n "$usb" ]; then
    python=$(command -v "$(dirname "$PIO")/python") || python=python3
    if [ "$trial" = crash ] && ! (cd machine && "$PIO" run -e xiao_s3_crash >"$LOG/xiao_s3_crash.log" 2>&1); then
      fail "build xiao_s3_crash: nothing was written" "$LOG/xiao_s3_crash.log" "error|undefined" 10; exit 1
    fi
    # shellcheck disable=SC2086
    "$python" machine/tools/esp32_deploy.py usb $port $trial ${force:+force}
  else
    # shellcheck disable=SC2086
    python3 machine/tools/esp32_deploy.py wifi "$ESP32" ${force:+force}
  fi
  case $? in 0) ;; 2) pending=1 ;; *) status=1 ;; esac
fi

# 2: everything went well but the R4 is not written yet (PENDING above), or the ESP32 is in use
[ $status = 0 ] && [ $pending = 1 ] && exit 2
exit $status
