#!/bin/sh
# The screen simulator (tools/display/simulator/README.md): builds the real firmware for the PC, starts it and opens its page.
#   sh tools/display/simulator.sh             then Ctrl+C here to stop it
#   PORT=8300 sh tools/display/simulator.sh   on another port
#   sh tools/display/simulator.sh a_journal.txt   with that saved journal open (its path from machine/, or a whole one)
#   sh tools/display/simulator.sh --build     only builds it
#   sh tools/display/simulator.sh --record    builds it, then makes docs/images/extraction.gif again (record_extraction.py, Python with Pillow)
#   sh tools/display/simulator.sh --check     builds it, then compares its screen with docs/images and replays two coffees (Python with Pillow; about 5 s)
#   sh tools/display/simulator.sh --check full   the same, and two checks of the simulator itself, left out by default because they say little
#                                             of the firmware: one second of the machine lasts one second, and the estimated time of a drawing
#                                             (test/test_settings_ring.cpp bounds what a pass draws). Run it after a change of the simulator:
#                                             its clock, its costs
#   sh tools/display/simulator.sh --trials [word...]   builds it, then makes the trials of trials_simulator.py (all, or those with a word in their name)
#   sh tools/display/simulator.sh --help      shows these lines
set -e
case "$1" in -h|--help) sed -n -e '1d' -e '/^#/!q' -e 's/^#  *//p' "$0"; exit 0 ;; esac
cd "$(dirname "$0")/../.."
S=tools/display/simulator
# Built in a folder per worktree (two of them may share $TMPDIR), and another one for --check, --trials and --record: a simulator that is running keeps
# its program locked (Windows). Its settings and its past coffees are apart, where they have always been
TREE=$(pwd -P | cksum); TREE=${TREE%% *}
case "$1" in --check|--trials|--record) B=${TMPDIR:-/tmp}/coffee_simulator_check_$TREE ;; *) B=${TMPDIR:-/tmp}/coffee_simulator_$TREE ;; esac
KEPT=${TMPDIR:-/tmp}/coffee_simulator
export PYTHONDONTWRITEBYTECODE=1   # (no folder of compiled Python among the sources)

# Anything it does not know is refused before the build: a simulator started by mistake would write in the settings and the past coffees it keeps
refuse() { echo "FAIL: $1 (simulator.sh --help)" >&2; exit 1; }
case "$1" in
  --trials) ;;   # (then any words)
  --check) if [ $# -gt 2 ] || { [ -n "$2" ] && [ "$2" != full ]; }; then refuse "after --check, only the word full"; fi ;;
  -*) case "$1" in --build|--record) ;; *) refuse "unknown option $1" ;; esac
      if [ $# -gt 1 ]; then refuse "nothing goes after $1"; fi ;;
  *) if [ $# -gt 1 ]; then refuse "one journal at a time"; fi
     if [ -n "$1" ] && [ ! -f "$1" ]; then refuse "no journal file $1"; fi ;;
esac

PORT=${PORT:-8240}
mkdir -p "$B" "$KEPT"

# What Windows and Linux do differently (in the program: simulator/pc.cpp)
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) PROGRAM=$B/simulator.exe; LIBRARIES="-lws2_32 -lwinmm"; BROWSER=start; PYTHON=${PYTHON:-python} ;;
  *) PROGRAM=$B/simulator; LIBRARIES=-pthread; BROWSER=xdg-open; PYTHON=${PYTHON:-python3} ;;
esac

# With ccache (if it is installed) only what changed is built again
CXX=g++
if command -v ccache >/dev/null 2>&1; then CXX="ccache g++"; fi
# (ccache does not see that the header of the version has appeared, src/Version.h: its presence is one of the options, as in test/run.sh)
if [ -f src/version_generated.h ]; then CXX="$CXX -DHOST_HAS_VERSION_GENERATED_H"; fi

# Every source of the firmware but those of the board: the stubs of the tests take their place
SOURCES=$(find src -name '*.cpp' ! -name '*Renesas.cpp' ! -path '*/xiao_s3/*' ! -name '*Xiao.cpp')
OBJECTS=""
rm -f "$B"/*.o "$B/failed"
running=0
for s in $SOURCES test/stubs/ArduinoStubs.cpp $S/*.cpp; do
  o=$B/$(basename "$s" .cpp).o
  OBJECTS="$OBJECTS ${o##*/}"   # (linked from the build folder: no path to split at a space)
  { $CXX -std=c++11 -O2 -w -I. -Itest/stubs -c "$s" -o "$o" || echo "$s" >>"$B/failed"; } &
  running=$((running + 1))
  if [ $running -ge "$(nproc 2>/dev/null || echo 4)" ]; then wait; running=0; fi
done
wait
if [ -f "$B/failed" ]; then echo "these did not build:"; cat "$B/failed"; exit 1; fi
(cd "$B" && g++ $OBJECTS -o "${PROGRAM##*/}" $LIBRARIES)
[ "$1" = --build ] && exit 0
[ "$1" = --record ] && exec "$PYTHON" $S/record_extraction.py "$PROGRAM" $S/page.html docs/images/extraction.gif
[ "$1" = --check ] && exec "$PYTHON" $S/check_simulator.py "$PROGRAM" $S/page.html docs/images docs/calibration/journal_2026-12-22.txt $2
if [ "$1" = --trials ]; then
  shift
  exec "$PYTHON" $S/trials_simulator.py "$PROGRAM" $S/page.html docs/images "$@"
fi

echo "http://127.0.0.1:$PORT (Ctrl+C to stop)"
( sleep 1; "$BROWSER" "http://127.0.0.1:$PORT" ) &
exec "$PROGRAM" "$PORT" $S/page.html "$KEPT/flash.bin" ${1:+"$1"}   # (its settings and its past coffees stay for the next time)
