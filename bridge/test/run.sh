#!/bin/sh
# Host tests (no board, no Bluetooth needed): ./test/run.sh
#   JOBS=4 ./test/run.sh   at most 4 tests built and run at the same time (default: one per processor thread)
cd "$(dirname "$0")/.." || exit 1
# a build folder per worktree (two of them may share $TMPDIR), emptied: nothing of the last run can pass for this one
TREE=$(pwd -P | cksum); TREE=${TREE%% *}
B=${TMPDIR:-/tmp}/timemore_dot_test_$TREE
rm -rf "$B"
mkdir -p "$B" || exit 1
# with ccache (if it is installed), what did not change since the last run is not compiled again
CXX=g++
command -v ccache >/dev/null 2>&1 && CXX="ccache g++"
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}

# test_command_once runs the very functions of the firmware that send a console line to the R4, cut out of main.cpp (which needs the
# ESP32): each from its first line to the brace that closes it, and the two times they wait
tr -d '\r' <src/bridge/main.cpp | awk '
  /^static const uint32_t (ANSWER_TIMEOUT_MS|FREE_ANSWER_QUIET_MS)/ { print }
  /^static [a-z]+ (writeToR4|hasReply|hasLineStarting|commandKind|askR4|exchange|actionAllowed|handleSend|handleCommand)\(.*\{$/ { inside = 1 }
  inside { print }
  /^\}/ { inside = 0 }
' >"$B/commands_of_main.inc"

# one test: its own file and the sources it needs, each compiled apart (ccache does not keep a build that also links), then run
one_test() {   # test, include folder, other sources
  name=$1; inc=$2; shift 2
  for s in "test/$name.cpp" "$@"; do
    o=${s##*/}
    $CXX -std=c++11 -Wall -Wextra -I"$inc" -I"$B" -c "$s" -o "$B/$name-${o%.cpp}.o" || { echo "$name: BUILD FAILED"; return 1; }
  done
  g++ "$B/$name"-*.o -o "$B/$name" || { echo "$name: BUILD FAILED"; return 1; }
  "$B/$name"
}

# The tests (the list: test, include folder, sources), JOBS at a time, the output and the status of each in files of its own
names=; count=0
while read -r name inc sources; do
  names="$names $name"
  { one_test "$name" "$inc" $sources; echo $? >"$B/$name.rc"; } >"$B/$name.out" 2>&1 </dev/null &
  count=$((count + 1))
  [ $((count % JOBS)) != 0 ] || wait
done <<LIST
test_protocol       lib/TimemoreDot/src  lib/TimemoreDot/src/TimemoreDotProtocol.cpp
test_cdc            lib/UsbCdcHost/src   lib/UsbCdcHost/src/CdcDescriptor.cpp
test_dfu            lib/UsbCdcHost/src   lib/UsbCdcHost/src/DfuProtocol.cpp
test_eventlog       lib/EventLog/src     lib/EventLog/src/EventLog.cpp
test_action_request src/bridge
test_host_name      src/bridge
test_command_kind   src/bridge
test_command_once   src/bridge
test_journal_reads  src/bridge
test_loop_watch     src/bridge
test_header_wait    src/bridge
test_boot_history   src/bridge
test_roam_repeats   src/bridge
test_list_answer    src/bridge
test_sample_split   src/bridge
test_fast_curve     src/bridge
test_trace_ring     src/bridge
test_fast_files     src/bridge
LIST
wait

# the outputs, one test after the other in the order of the list
status=0
set --
for name in $names; do
  rc=; [ -f "$B/$name.rc" ] && read -r rc <"$B/$name.rc"
  # a test that crashes says nothing of it itself
  [ "$rc" = 0 ] || { status=1; echo "$name: FAIL (exit ${rc:-unknown})" >>"$B/$name.out"; }
  set -- "$@" "$B/$name.out"
done
cat "$@"
exit $status
